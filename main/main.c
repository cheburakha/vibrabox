#include "helper.h"
#include "settings.h"

#include "mqtt.h"
#include "apptime.h"
#include "MPU9255.h"
#include "arduinoFFT.h"
#include "microsd.h"


typedef struct {
	FILE* measures_file;
	char filepath[255];
} MPU_FILE_STRUCT;

// Whole device's common object
typedef struct {
	char SN[41];		// device's unique serial number
	
	// FreeRTOS tasks and queue management
	QueueHandle_t qh;
	BaseType_t xReturnedSensorTask;
	BaseType_t xReturnedFFTTask;
	TaskHandle_t xSensorTask;
	TaskHandle_t xFFTTask;

	// Connection handlers
	EventGroupHandle_t wifi_event_group;	// Wi-Fi stack handling

	// MicroSD presence
	bool microsd_installed;
	char sd_sensors_dir[255];

	// Attached sensors
	MPU_DEVICE_STRUCT MPUs[3];
	MPU_FILE_STRUCT files[3];
} VIBRABOX_STRUCT;

// Measures handler structure plus timestamps
typedef struct {
	// FreeRTOS ticks since whole device started, one tick is 1ms (configured in make SDK)
	long double stamp_start;	// 10 bytes
	long double stamp_end;		// 10 bytes
	float accelerobuf[2][1000];	// 2 * 1000 * 4 bytes
} MEASURE_STRUCT;	// ~ 8020+ bytes

// Struct meant to be written into SD
typedef struct {
	long double stamp_start;	// 10 bytes
	long double stamp_end;		// 10 bytes
	float readyFFT[1024];		// 4096 bytes
} SD_DATABLOCK_MPU_STRUCT;

// Formed message which string is meant to be sent via MQTT
typedef struct {
	// Raw acceleration data and timestamps that being received from sensor's task
	MEASURE_STRUCT mpu_measures;// ~ 8020+ bytes

	// Input vector that receive computed results from FFT
	float vReal[1024];			// 1024 * 4 bytes
	float vImag[1024];			// 1024 * 4 bytes

	float vRealMean;			// 4 bytes

	// String that contains full mqtt room path for current sensor
	char room_path[250];		// 250 * 1 bytes

	// String that is being passed to mqtt sender
	char msg_string[5000];		// 5000 * 1 bytes

} MESSAGE_STRUCT;	// ~ 21466+ bytes


// FFT frequency setting and buffer variables
#define MEASUREMENT_FREQ 	1000
#define SAMPLES_COUNT 		1024	// This value MUST ALWAYS be a power of 2

// Spawn device's global object
static VIBRABOX_STRUCT BOX;


// static void shift_FFT() {
	// Shift array to right at 1024
	// if(inner_amount >= 1024) {
	// 	for(int iter = 0; iter < inner_amount; iter++) {
	// 		if(iter <= 640) FFT_buffer[iter + 1024] = FFT_buffer[iter];
	// 	}
	// }
	// // Append new values
	// for(int iter = 0; iter < 1024; iter++) {
	// 	FFT_buffer[iter] = message->mpu_measures.acc_buf_x[iter];
	// }
	// if(inner_amount <= 640) inner_amount += 1024;
// }

// static void form_diagonal() {
// 	Vector length as dimensional diagonal for three orthogonal axis
// 	vReal[iter] = sqrt(
// 		(acc_buffer[iter].x * acc_buffer[iter].x) +
// 		(acc_buffer[iter].y * acc_buffer[iter].y) +
// 		(acc_buffer[iter].z * acc_buffer[iter].z)
// 	);
// }


static void form_FFT(MESSAGE_STRUCT* message, int mpu_number) {
	// Fill the real array by measurements from accelerations
	for (int iter = 0; iter < MEASUREMENT_FREQ; iter++) {
		// HACK - take only x dimension on that development stage
		message->vReal[iter] = message->mpu_measures.accelerobuf[mpu_number][iter];
		message->vImag[iter] = 0.0; // Imaginary part must be zeroed in case of looping to avoid wrong calculations and overflows
	}
	// HACK: fill the rest 24 values equaled to last measured
	for(int iter = MEASUREMENT_FREQ; iter < SAMPLES_COUNT; iter++) {
		message->vReal[iter] = message->mpu_measures.accelerobuf[mpu_number][MEASUREMENT_FREQ-1];
		message->vImag[iter] = 0.0;
	}
	// printf("Weighed data:\n");
	arduinoFFT_Windowing(message->vReal, SAMPLES_COUNT, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */
	// printf("Computed Real values:\n");
	arduinoFFT_Compute(message->vReal, message->vImag, SAMPLES_COUNT, FFT_FORWARD); /* Compute FFT */
	// printf("Computed magnitudes:\n");
	arduinoFFT_ComplexToMagnitude(message->vReal, message->vImag, SAMPLES_COUNT); /* Compute magnitudes */
	// HACK
	message->vReal[0] = message->vReal[SAMPLES_COUNT];
	// Form an appropriate output
	for(int iter = 0; iter < SAMPLES_COUNT; iter++) {
		// Form an absolute magnitudes
		message->vReal[iter] = ABS(message->vReal[iter]);
	}
}

// Calculate average vReal result
static void form_mean_FFT(MESSAGE_STRUCT* message) {
	float mean = message->vReal[0];
	for (int iter = 1; iter < SAMPLES_COUNT; iter++) {
		mean = (mean + message->vReal[iter]) / 2.0;
	}
	message->vRealMean = mean;
}

// Init SD and if success - then make files dancing
static void start_SD_casablanca(MESSAGE_STRUCT* message) {
		// char dated_filename[40];
		// snprintf(dated_filename, sizeof(dated_filename), "%s/%s.txt", directory, getDateByMask());
		// // SD directory and file detection
		// // Create subroot based on device's serial number
		// snprintf(SD_PATH, sizeof(SD_PATH), "%s", BOX.SN);
		// sd_directory_create(SD_PATH);
		// // Create folder for sensors into device's subroot
		// snprintf(SD_PATH, sizeof(SD_PATH), "%s/sensors", BOX.SN);
		// sd_directory_create(SD_PATH);		
		// // Create folder for current sensor
		// snprintf(SD_PATH, sizeof(SD_PATH), "%s/sensors/%s", BOX.SN, CONNECTED_SENSORS[0]);
		// sd_directory_create(SD_PATH);
		// SD card write cycle
	// 	if( sd_file_create(dated_filename) ) {
	// 		// Open file for appending into it after remaining contents
	// 		FILE* created_file = sd_file_open(dated_filename, "a");// append mode
	// 		// Place timestamp part
	// 		char timestamp_str[16];
	// 		snprintf(timestamp_str, sizeof(timestamp_str), "%LF\r\n", whatCurrentMilliTimeIs());
	// 		sd_file_append(created_file, timestamp_str);
	// 		// Place FFT magnitudes part
	// 		char measure_str[12];
	// 		snprintf(measure_str, sizeof(measure_str), "%lf", message->vReal[0]);
	// 		sd_file_append(created_file, measure_str);
	// 		sd_file_append(created_file, "\r\n");
	// 		sd_file_close(created_file);
	// 	}
	// 	sd_directory_create("binary_sensors");
	// 	dated_filename[0] = 0;	// clear string
	// 	snprintf(dated_filename, sizeof(dated_filename), "%s/%s.bin", "binary_sensors", getDateByMask());
	// 	// SD card write cycle
	// 	if( sd_file_create(dated_filename) ) {
	// 		FILE* created_file = sd_file_open(dated_filename, "wb");// write binary mode
	// 		sd_file_close(created_file);
	// 		sd_rewrite_binary_example(dated_filename);
	// 	}

	// if( sd_is_card_mounted() ) {}

	// Write binary to SD card

	// Form block of binary data
	SD_DATABLOCK_MPU_STRUCT datablock;
	datablock.stamp_start = message->mpu_measures.stamp_start;
	datablock.stamp_end = message->mpu_measures.stamp_end;
	memcpy(datablock.readyFFT, message->vReal, sizeof(message->vReal));



	// if( sd_file_exists(dated_filename) ) {
	// 	printf("File exists!\n");
	// 	sd_file_delete(dated_filename);
	// }


}

// Generate according to serial number MQTT room path for messages delivering
static void message_form_path(MESSAGE_STRUCT* message, int mpu_number) {
	message->room_path[0] = 0;
	snprintf(message->room_path, sizeof(message->room_path), "%s%s/sensors/%s", MQTT_ROOM_PREFIX, BOX.SN, BOX.MPUs[mpu_number].name);
}

// Append system info, magnitudes from FFT and timestamps into a single JSON message
static void message_form(MESSAGE_STRUCT* message) {
	int count_to_out = SAMPLES_COUNT / 2 - 1; // pick a half of FFT output
	message->msg_string[0] = 0;	// clear message string
	// Append info
	// Start and end timestamps and mean FFT value
	int len = snprintf(
		message->msg_string,
		sizeof(message->msg_string),
		"{\"info\":{\"measure_freq\":1024,\"time_from_inms\":%.3LF,\"time_till_inms\":%.3LF,\"mean_fft\":%.2f},\"fft\":[",
		message->mpu_measures.stamp_start,
		message->mpu_measures.stamp_end,
		message->vRealMean
	);
	// Append magnitudes
	for(int iter = 0; iter <= count_to_out; iter++) {
		len += snprintf(
			message->msg_string + len,
			sizeof(message->msg_string) - len,
			iter != count_to_out ? "%.2f," : "%.2f]}",	// append divider beside the last value
			message->vReal[iter]
		);
	}
}

// Task that should grab measuring data from sensors
void kiloTask(void *pvParam) {
	MEASURE_STRUCT mpu_data;
	while(true) {
		// Measure acceleration for 1000 samples (~1 second)
		printf("Creating message..\n");

		// Gain timestamps and measure data
		mpu_data.stamp_start = whatCurrentMilliTimeIs();
		mpu_read_data( BOX.MPUs, mpu_data.accelerobuf[0], mpu_data.accelerobuf[1]);	// form 1kHz x 1sec of triple-axis acceleration data
		mpu_data.stamp_end = whatCurrentMilliTimeIs();

		if(!xQueueSend(BOX.qh, &mpu_data, 1000)) {
			printf("Failed to insert into queue for 1000 seconds!\n");
		}
	}
	BOX.xSensorTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via MQTT
void fftTask(void* pvParam) {
	// Receive MQTT sending object
	mqtt_client *client = (mqtt_client *)pvParam;

	MESSAGE_STRUCT ongoing_message;

	while(true) {
		if(!xQueueReceive(BOX.qh, &ongoing_message.mpu_measures, 5000)) {
			puts("Failed to receive item within 5000 ms");
		}
		else {
			printf("[SYSTEM] Free memory: %d bytes\n", esp_get_free_heap_size());


			if(BOX.MPUs[0].ready) {
				form_FFT(&ongoing_message, 0);
				form_mean_FFT(&ongoing_message);
				
				if(BOX.microsd_installed) start_SD_casablanca(&ongoing_message);

				message_form(&ongoing_message);
				printf("Message for 'MPU0' is ready, time_end is: %LF\n", ongoing_message.mpu_measures.stamp_end);
			
				// Create the corresponding MQTT room for device 
				message_form_path(&ongoing_message, 0);

				printf("MQTT publishing to room '%s'...\n", ongoing_message.room_path);
				mqtt_publish(client, ongoing_message.room_path, ongoing_message.msg_string, strlen(ongoing_message.msg_string), 0, 0);
			}

			if(BOX.MPUs[1].ready) {
				form_FFT(&ongoing_message, 1);
				form_mean_FFT(&ongoing_message);

				if(BOX.microsd_installed) start_SD_casablanca(&ongoing_message);

				message_form(&ongoing_message);
				printf("Message for 'MPU1' is ready, time_end is: %LF\n", ongoing_message.mpu_measures.stamp_end);

				// Create the corresponding MQTT room for device 
				message_form_path(&ongoing_message, 1);

				printf("MQTT publishing to room '%s'...\n", ongoing_message.room_path);
				mqtt_publish(client, ongoing_message.room_path, ongoing_message.msg_string, strlen(ongoing_message.msg_string), 0, 0);
			}

		}
	}
	BOX.xFFTTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}



// MQTT CALLBACKS
void connected_cb(void *self, void *params) {
	mqtt_client *client = (mqtt_client *) self;

	// mqtt_subscribe(client, MQTT_ROOM_PREFIX, 0);

	printf("Connected to MQTT broker - starting tasks\n");
	// Sensor task starts and should not be re-created if disconnects
	if(BOX.xSensorTask == NULL) {
		BOX.xReturnedSensorTask = xTaskCreatePinnedToCore(kiloTask, "kiloTask", 16 * 1024, NULL, 7, &BOX.xSensorTask, 1);	// 2nd core
		// BOX.xReturnedSensorTask = xTaskCreate(kiloTask, "kiloTask", 16 * 1024, NULL, 7, &BOX.xSensorTask );
	}
	if(BOX.xFFTTask == NULL) {
		BOX.xReturnedFFTTask = xTaskCreate(fftTask, "fftTask", 32 * 1024, client, 5, &BOX.xFFTTask );
		printf("[APP] Resuming FTT/send task ...\n");
	} else {
		vTaskResume(BOX.xFFTTask);
		printf("[APP] Resuming FTT/send task ...\n");
	}
}
void disconnect_cb(void *self, void *params) {
	printf("Disconnecting..\n");
	if(BOX.xFFTTask != NULL) {
		vTaskSuspend(BOX.xFFTTask);
		printf("[APP] Pausing FFT/send task ...\n");
	}
}
// void subscribe_cb(void *self, void *params) {
// 	printf("[APP] Subscribe ok!\n");
// }
// void reconnect_cb(void *self, void *params) {}
// void publish_cb(void *self, void *params) {}
// void data_cb(void *self, void *params) {
	// mqtt_client *client = (mqtt_client *)self;
	// mqtt_event_data_t *event_data = (mqtt_event_data_t *)params;
	// if(event_data->data_offset == 0) {
	//	 char *topic = malloc(event_data->topic_length + 1);
	//	 memcpy(topic, event_data->topic, event_data->topic_length);
	//	 topic[event_data->topic_length] = 0;
	//	 printf("[APP] Publish topic: %s\n", topic);
	//	 free(topic);
	// }
	// char *data = malloc(event_data->data_length + 1);
	// memcpy(data, event_data->data, event_data->data_length);
	// data[event_data->data_length] = 0;
	// printf(
	// 	"[APP] Publish data[%d/%d bytes]\n",
	// 	event_data->data_length + event_data->data_offset,
	// 	event_data->data_total_length
	// );
	// data);
	// free(data);
// }

// MQTT settings structure
mqtt_settings mqtt_client_settings = {
	.host = HOST_IP,
	.port = MQTT_PORT,
	.client_id = "mqtt_client_id",
	.username = "esp32login",
	.password = "esp32pass",
	.clean_session = 0,
	.keepalive = 60,
	.auto_reconnect = true,
	.lwt_topic = "/lwt",
	.lwt_msg = "offline",
	.lwt_qos = 0,
	.lwt_retain = 0,
	.connected_cb = connected_cb,
	.disconnect_cb = disconnect_cb,
	// .subscribe_cb = subscribe_cb,
	// .reconnect_cb = reconnect_cb,
	// .publish_cb = publish_cb,
	// .data_cb = data_cb
};

// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void *ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(BOX.wifi_event_group, CONNECTED_BIT);

			initTimeSystem(BOX.wifi_event_group); // start RTC with SNTP sync - will be performed after Wi-Fi connection

			// Connect to MQTT server with serial number of current device
			mqtt_start(&mqtt_client_settings);
			break;

		case SYSTEM_EVENT_STA_DISCONNECTED:
			printf("DISCONNECTED FROM WI-FI\n");

			/* This is a workaround as ESP32 WiFi libs don't currently
			   auto-reassociate. */
			esp_wifi_connect();
			
			// Disconnect form MQTT server
			mqtt_stop();

			xEventGroupClearBits(BOX.wifi_event_group, CONNECTED_BIT);
			break;
		default:
			break;
	}
	return ESP_OK;
}

// Obtain device's unique ID (from internal SPI flash or generate new one)
// That unique ID is meaningful for MQTT network and SD writing purposes
void retrieveDeviceSN() {
	// Total SN length assumed to be 20
	char obtained_SN[41]; // 41th is '\0'
	obtained_SN[0] = 0;	// clear string
	size_t SN_length = sizeof(obtained_SN);

	nvs_handle flash_handler;
	esp_err_t err = nvs_open("storage", NVS_READWRITE, &flash_handler);

	if (err == ESP_OK) {
		printf("[SYSTEM] Reading serial number from NVS ...\n");
		bool sn_remains_in_flash = false;

		// Try to get serial number from device's internal flash
		err = nvs_get_str(flash_handler, "serial_number", obtained_SN, &SN_length);
		switch (err) {
			case ESP_OK:
				printf("[SYSTEM] Done reading, serial number is: '%s'\n", obtained_SN);
				sn_remains_in_flash = true;
				break;
			case ESP_ERR_NVS_NOT_FOUND:
				printf("[SYSTEM] There is no serial number in flash yet!\n");
				break;
			case ESP_ERR_NVS_INVALID_LENGTH:
				printf("[SYSTEM] Length is not sufficient!\n");
				break;
			default :
				printf("[SYSTEM] Error (%d) for serial number reading!\n", err);
		}

		// Generate new serial number if not present
		if(!sn_remains_in_flash) {
			strcat(obtained_SN, "esp-");					// 4-symbol prefix
			strcat(obtained_SN, pseudo_guid_generator());	// 36-symbol pseudo GUID
			
			// Write generated serial to flash
			err = nvs_set_str(flash_handler, "serial_number", obtained_SN);
			printf("[SYSTEM] Writing updates in NVS: %s\n", (err != ESP_OK) ? "failed!" : "done");

			// Commit written value - after setting any values, nvs_commit()
			// must be called to ensure changes are written to flash storage.
			err = nvs_commit(flash_handler);
			printf("[SYSTEM] Committing updates in NVS: %s\n", (err != ESP_OK) ? "failed!" : "done");
		}
		
		// Close the storage handler
		nvs_close(flash_handler);
	} else {
		printf("[SYSTEM] Error (%d) opening NVS handle!\n", err);
	}

	// Set the final string to global variable
	BOX.SN[0] = 0;	// clear string
	strcat(BOX.SN, obtained_SN);
}

static void initSystem() {
	// Non-Volatile Storage partition initialization
	// Call it before TCP/IP stack init - TCP testing needs NVS for some purposes
	esp_err_t err = nvs_flash_init();
	if (err == ESP_ERR_NVS_NO_FREE_PAGES) {
		// NVS partition was truncated and needs to be erased
		// Retry nvs_flash_init
		printf("[SYSTEM] NVS resetting!\n");
		ESP_ERROR_CHECK(nvs_flash_erase());
		err = nvs_flash_init();
	}
	ESP_ERROR_CHECK( err );

	// Set device serial number
	retrieveDeviceSN();
	printf("[SYSTEM] Device serial number is: %s\n", BOX.SN);

	// Init FreeRTOS variables
	BOX.xSensorTask = NULL;
	BOX.xFFTTask = NULL;
	// Create queue with 1 almost always free place for buffering (while CPU is being overheaded)
	BOX.qh = xQueueCreate(2, sizeof(MEASURE_STRUCT));

	// Pass unique ID to MQTT settings
	mqtt_client_settings.client_id[0] = 0;
	strcpy(mqtt_client_settings.client_id, BOX.SN);

	// Start SPI buses and sensors accordingly
	// Start VSPI bus - MOSI is 21, MISO is 22, SCLK is 18
	spi_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);
	// Init first sensor, CS pin is 19
	BOX.MPUs[0] = mpu_init(VSPI_HOST, GPIO_NUM_19);
	
	// USE HSPI ONLY IF SD IS NOT BEING USED!
	// Start HSPI bus - MOSI is 17, MISO is 5, SCLK is 16
	// spi_init(HSPI_HOST, GPIO_NUM_17, GPIO_NUM_5, GPIO_NUM_16);
	// Init second sensor, CS pin is 23
	BOX.MPUs[1] = mpu_init(VSPI_HOST, GPIO_NUM_23);

	// MICROSD LIB USES HSPI
	BOX.microsd_installed = sd_init();
	if( BOX.microsd_installed ) {
		printf("[SYSTEM] SD card is installed\n");
		// Final file path _INSIDE SDCARD LIB_ will be as exampled: "/sdcard/sensor1/20171212.txt"
		// There it will be as sensor1/20171212.txt

		// Uninit the SD card
		sd_uninit();
	} else {
		printf("[SYSTEM] SD card not found!\n");
	}
	
	printf("[SYSTEM] Free memory: %d bytes\n", esp_get_free_heap_size());
}

// Create TCP stack and attemp to start wi-fi and connect to AP
static void initNetwork() {
	tcpip_adapter_init();

	BOX.wifi_event_group = xEventGroupCreate();
	ESP_ERROR_CHECK(esp_event_loop_init(wifi_event_handler, NULL));
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
	wifi_config_t wifi_config = {
		.sta = {
			.ssid = CONFIG_WIFI_SSID,
			.password = CONFIG_WIFI_PASSWORD,
		},
	};
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	printf("start the WIFI SSID:[%s] password:[%s]\n", CONFIG_WIFI_SSID, CONFIG_WIFI_PASSWORD);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Main APP enter point
void app_main() {
	// vTaskDelay(4000/portTICK_PERIOD_MS);
	printf("[APP] Startup..\n");

	// Init flash, get device ID, check stats, init SD card
	initSystem();

	// Start network stack
	initNetwork();
}
