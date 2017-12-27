#include "helper.h"
#include "settings.h"

#include "mqtt.h"
#include "apptime.h"
#include "MPU9255.h"
#include "arduinoFFT.h"
#include "microsd.h"
#include "espcurl.h"

// Whole device's common object
typedef struct {
	char SN[41];		// device's unique serial number

	// FreeRTOS tasks and queue management
	QueueHandle_t qh;
	BaseType_t xReturnedSensorTask;
	BaseType_t xReturnedFFTTask;
	TaskHandle_t xSensorTask;
	TaskHandle_t xFFTTask;

	// Connection handlers - WiFi and MQTT variables
	EventGroupHandle_t wifi_event_group;	// Wi-Fi stack handling
	mqtt_client *client;
	bool mqtt_connected;

	// MicroSD presence
	bool microsd_installed;
	char sd_sensors_dir[255];

	// Attached sensors devices
	MPU_STRUCT MPUs[3];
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
	// String that is being passed to mqtt sender
	char msg_string[5000];		// 5000 * 1 bytes
} MESSAGE_STRUCT;	// ~ 21466+ bytes


// FFT frequency setting and buffer variables
#define MEASUREMENT_FREQ 	1000
#define SAMPLES_COUNT 		1024	// This value MUST ALWAYS be a power of 2

// Spawn device's global object
VIBRABOX_STRUCT BOX;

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

// Print some info about curl environment
//---------------------
static void curl_info()
{
	curl_version_info_data *data = curl_version_info(CURLVERSION_NOW);

    printf("\r\n=========\r\n");
    printf("cURL INFO\r\n");
    printf("=========\r\n\n");

    printf("Curl version info\r\n");
    printf("  version: %s - %d\r\n", data->version, data->version_num);
    printf("Host: %s\r\n", data->host);
    if (data->features & CURL_VERSION_IPV6) {
        printf("- IP V6 supported\r\n");
    } else {
        printf("- IP V6 NOT supported\r\n");
    }
    if (data->features & CURL_VERSION_SSL) {
        printf("- SSL supported\r\n");
    } else {
        printf("- SSL NOT supported\r\n");
    }
    if (data->features & CURL_VERSION_LIBZ) {
        printf("- LIBZ supported\r\n");
    } else {
        printf("- LIBZ NOT supported\r\n");
    }
    if (data->features & CURL_VERSION_NTLM) {
        printf("- NTLM supported\r\n");
    } else {
        printf("- NTLM NOT supported\r\n");
    }
    if (data->features & CURL_VERSION_DEBUG) {
        printf("- DEBUG supported\r\n");
    } else {
        printf("- DEBUG NOT supported\r\n");
    }
    if (data->features & CURL_VERSION_UNIX_SOCKETS) {
        printf("- UNIX sockets supported\r\n");
    } else {
        printf("- UNIX sockets NOT supported\r\n");
    }
    printf("Protocols:\r\n");
    int i=0;
    while(data->protocols[i] != NULL) {
        printf("- %s\r\n", data->protocols[i]);
        i++;
    }
}

//---------------------------------------------------------
static void print_response(char *hd, char * bdy, int res) {
	bool print_verbose = true;
	if (res) {
		printf("     ERROR: %d [%s]\r\n", res, bdy);
	}
	else {
		if(print_verbose) {
			printf("\r\n____________ Response HEADER: ____________\r\n%s\r\n^^^^^^^^^^^^ Response HEADER: ^^^^^^^^^^^^\r\n", hd);
			printf("\r\n____________ Response BODY: ____________\r\n%s\r\n^^^^^^^^^^^^ Response BODY: ^^^^^^^^^^^^\r\n", bdy);
		}
		else printf("     OK.");
	}
}

static void testPOST() {
    char *hdrbuf = calloc(1024, 1);
    assert(hdrbuf);
    char *bodybuf = calloc(4096, 1);
    assert(bodybuf);

    printf("HTTP POST with 3 params\r\n");

	if (formpost) curl_formfree(formpost);
	formpost=NULL;
	lastptr=NULL;

    // Add parameters
    curl_formadd(&formpost, &lastptr, CURLFORM_COPYNAME, "param1", CURLFORM_COPYCONTENTS, "1234", CURLFORM_END);
    curl_formadd(&formpost, &lastptr, CURLFORM_COPYNAME, "param2", CURLFORM_COPYCONTENTS, "esp32", CURLFORM_END);
    curl_formadd(&formpost, &lastptr, CURLFORM_COPYNAME, "param3", CURLFORM_COPYCONTENTS, "Test from ESP32", CURLFORM_END);

	static char Post_testURL[] = "http://10.66.80.150:80";

    int res = Curl_POST(Post_testURL, hdrbuf, bodybuf, 1024, 4096);
	print_response(hdrbuf, bodybuf, res);

	free(bodybuf);
    free(hdrbuf);
}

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
static void write_datablock(MESSAGE_STRUCT* message) {
	if(!BOX.microsd_installed) return;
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

	if( sd_is_card_mounted() ) {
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

}

// Forms a json item string from array's items
int packArrayIntoField(char* outstring, int buflen, float* array, int arrcount) {
	// value is bytes written
	int written = snprintf(outstring, buflen, "[");
	for(int iter = 0; iter <= arrcount - 1; iter++) {
		written += snprintf(
			outstring + written,// pointer where start to append
			buflen - written,	// length that remains available
			"%.2f,",			// append value and divider beside the last item
			array[iter]
		);
	}
	written += snprintf(outstring + written, buflen - written, "%.2f]", array[arrcount]);
    return written;
}

// Form a lovely pair of key and it's value together into a string
int addPair(char* outstring, int buflen, char* key, char* value) {
	return snprintf(outstring, buflen, "%s:%s,", key, value);
}

// Append system info, magnitudes from FFT and timestamps into a single JSON message
static void make_datablock(MESSAGE_STRUCT* message) {
	message->msg_string[0] = 0;	// clear message string

	int len = snprintf(message->msg_string, sizeof(message->msg_string), "{");
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"type\":\"mpu9255_0_acc_fft\",");
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"freq\":1024,");
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"tstart\":%.3Lf,", message->mpu_measures.stamp_start);
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"tend\":%.3Lf,", message->mpu_measures.stamp_end);
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"mean_fft\":%.2f,", message->vRealMean);

	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"data\":");
	len += packArrayIntoField(
		message->msg_string + len,
		sizeof(message->msg_string) - len,
		message->vReal,			// pointer to array
		SAMPLES_COUNT / 2 		// pick a half of FFT output
	);
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "}");
}

// Send JSON datablock via MQTT
static void send_datablock(MESSAGE_STRUCT* message, mqtt_client* client, char* room_path) {
	if(BOX.mqtt_connected) {
		printf("MQTT publishing to room '%s'...\n", room_path);
		mqtt_publish(client, room_path, message->msg_string, strlen(message->msg_string), 0, 0);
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
		mpu_read_data(BOX.MPUs, mpu_data.accelerobuf[0], mpu_data.accelerobuf[1]);	// form 1kHz x 1sec of triple-axis acceleration data
		mpu_data.stamp_end = whatCurrentMilliTimeIs();

		if(!xQueueSend(BOX.qh, &mpu_data, 1000)) {
			printf("Failed to insert into queue for 1000 seconds!\n");
		}
	}
    // Finish task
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
			puts("Failed to receive sensor data within 5000 ms");
		}
		else {
			printf("[SYSTEM] Free memory: %d bytes\n", esp_get_free_heap_size());

            // Handle data from veious sensors
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter].device.ready) {
					form_FFT(&ongoing_message, iter);
					form_mean_FFT(&ongoing_message);

					make_datablock(&ongoing_message);
					write_datablock(&ongoing_message);
					send_datablock(&ongoing_message, client, BOX.MPUs[iter].room_path);
				}
			}
		}
	}
    // Finish task
	BOX.xFFTTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via MQTT
void curlTask(void* pvParam) {
	curl_info();
	testPOST();

	vTaskDelete(NULL);	// task closes itself
}

// MQTT CALLBACKS
void connected_cb(void *self, void *params) {
	mqtt_client *client = (mqtt_client *) self;
	BOX.mqtt_connected = true;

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
	BOX.mqtt_connected = true;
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

            // tskNO_AFFINITY is for selecting any suitable core arbitrary by FreeRTOS
			xTaskCreatePinnedToCore(&curlTask, "curlTask", 10*1024, NULL, 5, NULL, tskNO_AFFINITY);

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
	char obtained_SN[41]; 	// 41th is '\0'
	obtained_SN[0] = 0;		// clear string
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
			snprintf(obtained_SN, sizeof(obtained_SN), "esp-%s", pseudo_guid_generator());	// 4-symbol prefix + 36-symbol pseudo GUID + '\0'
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
	snprintf(BOX.SN, sizeof(BOX.SN), "%s", obtained_SN);
}

// Generate according to serial number MQTT room path for messages delivering
static void form_paths(VIBRABOX_STRUCT* box) {
	for(int iter = 0; iter < COUNT(box->MPUs); iter++) {
        // Make MQTT paths
		snprintf(box->MPUs[iter].room_path, sizeof(box->MPUs[iter].room_path), "%s%s/sensors/%s_acc_fft", MQTT_ROOM_PREFIX, box->SN, box->MPUs[iter].device.name);
	}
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
	BOX.xFFTTask 	= NULL;
	// Create queue with 1 almost always free place for buffering (while CPU is being overheaded)
	BOX.qh = xQueueCreate(2, sizeof(MEASURE_STRUCT));

	// Pass unique ID to MQTT settings
	mqtt_client_settings.client_id[0] = 0;
	strcpy(mqtt_client_settings.client_id, BOX.SN);

	// Start SPI buses and sensors accordingly
	// Start VSPI bus - MOSI is 21, MISO is 22, SCLK is 18
	spi_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);
	// Init first sensor, CS pin is 19
	BOX.MPUs[0].device = mpu_init(VSPI_HOST, GPIO_NUM_19);

	// USE HSPI ONLY IF SD IS NOT BEING USED!
	// Start HSPI bus - MOSI is 17, MISO is 5, SCLK is 16
	// spi_init(HSPI_HOST, GPIO_NUM_17, GPIO_NUM_5, GPIO_NUM_16);
	// Init second sensor, CS pin is 23
	BOX.MPUs[1].device = mpu_init(VSPI_HOST, GPIO_NUM_23);

	// MICROSD LIB USES HSPI
	BOX.microsd_installed = sd_init();
	if( BOX.microsd_installed ) {
		printf("[SYSTEM] SD card is installed\n");
		// Final file path _INSIDE SDCARD LIB_ will be as exampled: "/sdcard/sensor1/20171212.txt"
		// There it will be as sensor1/20171212.txt
	} else {
		printf("[SYSTEM] SD card not found!\n");
	}

	form_paths(&BOX);

	printf("[SYSTEM] Free memory: %d bytes\n", esp_get_free_heap_size());
}

static void rebootSystem() {
	printf("Attempting to reboot a system!\n");
	if(BOX.microsd_installed) sd_uninit(); // Uninit the SD card
	deviceRestart();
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
