#include "helper.h"
#include "settings.h"

#include "mqtt.h"
#include "apptime.h"
#include "MPU6050.h"
#include "arduinoFFT.h"
#include "microsd.h"
// #include "ADC_sensor.h"

// Device unique ID
static char DEVICESN[41];
static char MQTT_ROOM[120];

// Variables for Wi-Fi stack handling
static EventGroupHandle_t wifi_event_group;
static const int CONNECTED_BIT = BIT0;

// FreeRTOS tasks management
BaseType_t xReturned;
TaskHandle_t xSendClientTask = NULL;

// FreeRTOS ticks since whole device started, one tick is 1ms (configured in make SDK)
long double  stamp_start = 0,
			 stamp_end = 0;

// String output variable
char send_msg[3500];

// Acceleration sensor measuring
static int16_t acceleration_raw[3];
static float ax_buffer[250],
			 ay_buffer[250],
			 az_buffer[250];

// FFT frequency setting and buffer variables
#define MEASUREMENT_FREQ 			250
const unsigned int fftFrequency   = 250;
#define SAMPLES_COUNT 				256	// This value MUST ALWAYS be a power of 2
// Input vector that receive computed results from FFT
static double   vReal[256],
				vImag[256];
static int frequencies[256];

// void PrintVectorByFrequency(double *vData, uint16_t bufferSize) {
// 	for (uint16_t i = 0; i < bufferSize; i++) {
// 		double abscissa = ((i * 1.0 * fftFrequency) / SAMPLES_COUNT);
// 		printf("%.6lf ", abscissa);
// 		printf("%.4lf, ", vData[i]);
// 	}
// }

// Calculate average vReal result
double do_mean_FFT() {
	double mean_vReal = vReal[0];
	for (uint16_t i = 1; i < SAMPLES_COUNT; i++) {
		mean_vReal = (mean_vReal + vReal[i]) / 2.0;
	}
	return mean_vReal;
}

void do_FFT() {
	// int inner_amount = 0;
	// int inner_iter;
	// // Shift array to right at 1024
	// if(inner_amount >= 1024) {
	// 	for(inner_iter = 0; inner_iter < inner_amount; inner_iter++) {
	// 		if(inner_iter <= 640) FFT_buffer[inner_iter + 1024] = FFT_buffer[inner_iter];
	// 	}
	// }
	// // Append new values
	// for(inner_iter = 0; inner_iter < 1024; inner_iter++) {
	// 	FFT_buffer[inner_iter] = ax_buffer[inner_iter];
	// }
	// if(inner_amount <= 640) inner_amount += 1024;

	// Fill the real array by measurements from accelerations
	for (uint16_t i = 0; i < MEASUREMENT_FREQ; i++) {
		// Vector length as dimensional diagonal for three orthogonal axis
		// vReal[i] = sqrt(
		// 	(ax_buffer[i] * ax_buffer[i]) +
		// 	(ay_buffer[i] * ay_buffer[i]) +
		// 	(az_buffer[i] * az_buffer[i])
		// );

		// HACK - take only x dimension on that development stage
		vReal[i] = ax_buffer[i];
		vImag[i] = 0.0; // Imaginary part must be zeroed in case of looping to avoid wrong calculations and overflows
	}

	// HACK: fill the rest 6 values equaled to last measured
	for(int i = MEASUREMENT_FREQ; i < SAMPLES_COUNT; i++) {
		vReal[i] = ax_buffer[MEASUREMENT_FREQ-1];
		vImag[i] = 0.0;
	}

	// printf("Weighed data:\n");
	arduinoFFT_Windowing(vReal, SAMPLES_COUNT, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */

	// printf("Computed Real values:\n");
	arduinoFFT_Compute(vReal, vImag, SAMPLES_COUNT, FFT_FORWARD); /* Compute FFT */

	// printf("Computed magnitudes:\n");
	arduinoFFT_ComplexToMagnitude(vReal, vImag, SAMPLES_COUNT); /* Compute magnitudes */

	// HACK: bad measurements hack because of equal neighbors measurements
	vReal[0] = vReal[1];

	// Form an appropriate output
	for(int iterator = 0; iterator < SAMPLES_COUNT; iterator++) {
		// Form an absolute magnitudes
		vReal[iterator] = ABS(vReal[iterator]);
		
		// Form a corresponding frequencies
		frequencies[iterator] = ((iterator * fftFrequency * 2) / SAMPLES_COUNT);
	}
}

// Measure acceleration for 250 samples (~1 second)
void do_sensor_measurements() {
	printf("Creating message..\n");
	for(int iterator = 0; iterator < MEASUREMENT_FREQ; iterator++) {

		// Gain acceleration
		readAccelData(acceleration_raw);
		// ax_buffer[iterator] = (float) (acceleration_raw[0] * (2.0/32768.0)); // original value in milligs
		ax_buffer[iterator] = acceleration_raw[0];
		ay_buffer[iterator] = acceleration_raw[1];
		az_buffer[iterator] = acceleration_raw[2];

		// Gain timestamps
		if(iterator == 0) {
			stamp_start = whatCurrentMilliTimeIs();
		} else if(iterator == MEASUREMENT_FREQ-1) {
			stamp_end = whatCurrentMilliTimeIs();
		}

		vTaskDelay( (1000/MEASUREMENT_FREQ)-1 / portTICK_RATE_MS ); // await ~250 times per second
	}
}

// Append system info, magnitudes from FFT and timestamps into a single JSON message
void do_form_message() {
	unsigned int count_to_out = SAMPLES_COUNT/2; // pick a half of FFT output
	const char divider_string[] = ",";

	send_msg[0] = 0;		// clear message string
	strcat(send_msg, "{");	// opening JSON symbol


	// Append info
	strcat(send_msg, "\"info\":");
	char string_timestamp_buffer[16];
	strcat(send_msg, "{");	// opening JSON symbol
	// Frequency
	strcat(send_msg, "\"measure_freq\":250");
	strcat(send_msg, ","); 	// next JSON field
	// Timestamps
	// Start
	strcat(send_msg, "\"time_from_inms\":");
	string_timestamp_buffer[0] = 0; // clear buffer string
	snprintf(string_timestamp_buffer, sizeof(string_timestamp_buffer), "%LF", stamp_start);
	strcat(send_msg, string_timestamp_buffer);
	strcat(send_msg, ","); 	// next JSON field
	// End
	strcat(send_msg, "\"time_till_inms\":");
	string_timestamp_buffer[0] = 0; // clear buffer string
	snprintf(string_timestamp_buffer, sizeof(string_timestamp_buffer), "%LF", stamp_end);
	strcat(send_msg, string_timestamp_buffer);
	strcat(send_msg, ","); 	// next JSON field
	// Mean FFT
	strcat(send_msg, "\"mean_fft\":");
	string_timestamp_buffer[0] = 0; // clear buffer string
	snprintf(string_timestamp_buffer, sizeof(string_timestamp_buffer), "%lf", do_mean_FFT());
	strcat(send_msg, string_timestamp_buffer);
	strcat(send_msg, "}");	// closing JSON symbol
	// Append info -- ending


	strcat(send_msg, ","); 	// next JSON field


	// Append magnitudes
	strcat(send_msg, "\"fft\":");
	strcat(send_msg, "[");
	for(int iterator = 0; iterator < count_to_out; iterator++) {
		char string_buffer[12];
		// form a measurestring from an array element
		snprintf(string_buffer, 10, "%f", vReal[iterator]);
		strcat(send_msg, string_buffer);
		// .. and append divider beside the last one
		if(iterator != count_to_out-1) strcat(send_msg, divider_string);
	}
	strcat(send_msg, "]");
	// Append magnitudes -- ending


	strcat(send_msg, ","); 	// next JSON field


	// Append freq_stamps
	strcat(send_msg, "\"freqs\":");
	strcat(send_msg, "[");
	for(int iterator = 0; iterator < count_to_out; iterator++) {
		char string_buffer[8];
		// form a frequencystring from an array element
		snprintf(string_buffer, 6, "%d", frequencies[iterator]);
		strcat(send_msg, string_buffer);
		// .. and append divider beside the last one
		if(iterator != count_to_out-1) strcat(send_msg, divider_string);
	}
	strcat(send_msg, "]");
	// Append timestamps -- ending


	strcat(send_msg, "}");	// closing JSON symbol
}

static void mqtt_cycle_task(void *pvParam) {
	printf("Cycle MQTT task started, doing the inits ...\n");
	vTaskDelay(1000 / portTICK_RATE_MS);

	// Init RTC with SNTP sync - will be performed after Wi-Fi connection
	initTimeSystem(wifi_event_group);
	sensorStart();

	// Receive MQTT sending object
	mqtt_client *client = (mqtt_client *)pvParam;

	while(true) {
		printf("[APP] Free memory: %d bytes\n", esp_get_free_heap_size());
		do_sensor_measurements();
		do_FFT();
		do_form_message();

		printf("MQTT publishing to room '%s'...\n", MQTT_ROOM);

		mqtt_publish(client, MQTT_ROOM, send_msg, strlen(send_msg), 0, 0);
	}
	vTaskDelete(NULL); 	// task closes itself
}


static void tcp_cycle_task(void *pvParam) {
	struct sockaddr_in tcpServerAddr;
	tcpServerAddr.sin_addr.s_addr = inet_addr(HOST_IP);
	tcpServerAddr.sin_family = AF_INET;
	tcpServerAddr.sin_port = htons(TCPServerPort);
	int s;

	// Receiving variables
	// int r;
	// char recv_buf[64];

	// Do connect and start sending while connecting - otherwise attemp connecting again
	while(true) {
		// Connecting
		while(true) {
			xEventGroupWaitBits(wifi_event_group,CONNECTED_BIT,false,true,portMAX_DELAY);

			s = socket(AF_INET, SOCK_STREAM, 0);
			if(s < 0) {
				printf("... Failed to allocate socket!\n");
				vTaskDelay(1000 / portTICK_RATE_MS);
				continue;
			} else {
				printf("... socket allocated\n");
			}
			if(connect(s, (struct sockaddr *)&tcpServerAddr, sizeof(tcpServerAddr)) != 0) {
				printf("... socket connect failed errno=%d \n", errno);
				close(s);
				vTaskDelay(4000 / portTICK_RATE_MS);
				continue;
			} else {
				printf("... connected\n");
				break;
			}
		}
		
		// Connected
		while(true) {
			// adc_test();
			// do_sensor_measurements();
			// do_FFT();

			// Send ready message
			if( write(s , send_msg , strlen(send_msg)) < 0) {
				printf("... Send failed, awaiting ...\n");
				vTaskDelay(4000 / portTICK_RATE_MS);
				break;	// stop sending - reconnect
			} else {
				printf("... message send success!\n");
			}
			// Response awaiting from the server
			// do {
			//	 bzero(recv_buf, sizeof(recv_buf));
			//	 r = read(s, recv_buf, sizeof(recv_buf)-1);
			//	 for(int i = 0; i < r; i++) {
			//		 putchar(recv_buf[i]);
			//	 }
			// } while(r > 0);
			// printf("... done reading from socket. Last read return=%d errno=%d\r\n", r, errno);
		}
		// Close connection
		close(s);
	}
	vTaskDelete(NULL);
}

// MQTT CALLBACKS
void connected_cb(void *self, void *params) {
	mqtt_client *client = (mqtt_client *) self;

	// mqtt_subscribe(client, MQTT_ROOM, 0);
	printf("Connected to MQTT broker!\n");
	if(xSendClientTask == NULL) {
		// xReturned = xTaskCreate(mqtt_cycle_task, "mqtt_cycle_task", 4096, NULL, 5, &xSendClientTask);
		xReturned = xTaskCreatePinnedToCore(mqtt_cycle_task, "mqtt_cycle_task", 8 * 1024, client, 5, &xSendClientTask, 1);
		printf("Creating main cycle task..\n");
	} else {
		vTaskResume(xSendClientTask);
		printf("Resuming a cycle task..\n");
	}
}
void disconnect_cb(void *self, void *params) {
	printf("Disconnecting..\n");
	if(xSendClientTask != NULL) {
		vTaskSuspend(xSendClientTask);
		printf("Pausing a cycle task..\n");
	}
}
void subscribe_cb(void *self, void *params) {
	// printf("[APP] Subscribe ok, test publish msg\n");
	// mqtt_client *client = (mqtt_client *)self;
	// mqtt_publish(client, MQTT_ROOM, "abcde", 5, 0, 0);
}
void reconnect_cb(void *self, void *params) {}
void publish_cb(void *self, void *params) {}
void data_cb(void *self, void *params) {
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
}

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
	// .reconnect_cb = reconnect_cb,
	// .subscribe_cb = subscribe_cb,
	// .publish_cb = publish_cb,
	.data_cb = data_cb
};

// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void *ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(wifi_event_group, CONNECTED_BIT);

			// spi_sensor_init();
			// adc_init();

			// Connect to MQTT server with serial number of current device
			mqtt_client_settings.client_id[0] = 0;
			strcpy(mqtt_client_settings.client_id, DEVICESN);
			// Generate according ROOM path
			MQTT_ROOM[0] = 0;
			snprintf(MQTT_ROOM, sizeof(MQTT_ROOM), "%s%s/mpu9255", MQTT_ROOM_PREFIX, DEVICESN);
			mqtt_start(&mqtt_client_settings);

			break;

		case SYSTEM_EVENT_STA_DISCONNECTED:
			printf("DISCONNECTED FROM WI-FI\n");

			/* This is a workaround as ESP32 WiFi libs don't currently
			   auto-reassociate. */
			esp_wifi_connect();
			
			// Disconnect form MQTT server
			mqtt_stop();

			xEventGroupClearBits(wifi_event_group, CONNECTED_BIT);
			break;
		default:
			break;
	}
	return ESP_OK;
}

// Init SD and if success - then make files dancing
void casablanca() {
	if( sd_init() ) {
		char directory[] = "sensors";

		// Final file path _INSIDE SDCARD LIB_ will be as exampled: "/sdcard/sensor1/20171212.txt"
		// There it will be as sensor1/20171212.txt
		char dated_filename[40];
		snprintf(dated_filename, sizeof(dated_filename), "%s/%s.txt", directory, getDateByMask());

		// SD directory and file detection 
		if( sd_file_exists(dated_filename) ) {
			printf("File exists!\n");
			sd_file_delete(dated_filename);
		}

		// SD card write cycle
		if( sd_file_create(dated_filename) ) {
			// Open file for appending into it after remaining contents
			FILE* created_file = sd_file_open(dated_filename, "a");// append mode

			const int seconds = 10;
			const int frequency = 256;

			// Fill text-datablock
			for(int outerator = 0; outerator < seconds; outerator++) {
				// Place timestamp part
				char timestamp_str[16];
				snprintf(timestamp_str, sizeof(timestamp_str), "%LF\r\n", whatCurrentMilliTimeIs());
				
				sd_file_append(created_file, timestamp_str);
	
				do_sensor_measurements();
				do_FFT();
				
				// Place FFT magnitudes part
				for(int iterator = 0; iterator < frequency; iterator++) {
					// Place magnitude and divider
					char measure_str[12];
					snprintf(measure_str, sizeof(measure_str), "%lf", vReal[iterator]);

					sd_file_append(created_file, measure_str);
					if(iterator != frequency-1) sd_file_append(created_file, ",");
				}
				sd_file_append(created_file, "\r\n");
			}
			sd_file_close(created_file);
		}

		// SD binary write cycle
		sd_directory_create("binary_sensors");
		dated_filename[0] = 0;	// clear string
		snprintf(dated_filename, sizeof(dated_filename), "%s/%s.bin", "binary_sensors", getDateByMask());

		// SD card write cycle
		if( sd_file_create(dated_filename) ) {
			FILE* created_file = sd_file_open(dated_filename, "wb");// write binary mode
			sd_file_close(created_file);

			sd_rewrite_binary_example(dated_filename);
		}

		// Uninit the SD card
		sd_uninit();
	}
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
		
		// Close storage handler
		nvs_close(flash_handler);
	} else {
		printf("[SYSTEM] Error (%d) opening NVS handle!\n", err);
	}

	// Set the final string to global variable
	strcat(DEVICESN, obtained_SN);
}

static void initSystem() {
	printf("[SYSTEM] Free memory: %d bytes\n", esp_get_free_heap_size());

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
	printf("[SYSTEM] Device serial number is: %s\n", DEVICESN);
}

// Create TCP stack and attemp to start wi-fi and connect to AP
static void initNetwork() {
	tcpip_adapter_init();
	wifi_event_group = xEventGroupCreate();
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
	printf("[APP] Startup..\n");

	// Init flash, get device ID, check stats
	initSystem();

	// Start network stack
	initNetwork();
}
