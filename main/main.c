#include "helper.h"
#include "settings.h"
#include "extended_math.h"

#include "esp_system.h"

#include "apptime.h"
#include "MPU9255.h"
#include "fixedFFT.h"
#include "arduinoFFT.h"

// FreeRTOS libs
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"

// Network components
#include "esp_wifi.h"
#include "mqtt.h"
#include "espcurl.h"

// Storage components
#include "nvs_kv.h"		// Non-Volatile Storage wrapper for key-value handling
#include "microsd.h"	// micro SD library wrapper over virtual file system

#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/netdb.h"
#include "lwip/dns.h"

// Whole device's common object
typedef struct {
	SETTINGS_STRUCT SETTINGS;	// device's SN, WIFI SSID/PASS etc

	// FreeRTOS tasks and queue management
	QueueHandle_t qh;
	BaseType_t 	xReturnedSensorTask;
	BaseType_t 	xReturnedFFTTask;
	TaskHandle_t xSensorTask;
	TaskHandle_t xFFTTask;

	// Connection handlers - WiFi and MQTT variables
	EventGroupHandle_t wifi_event_group;	// Wi-Fi stack handling
	mqtt_client *client;
	bool mqtt_is_connected;

	// MicroSD presence
	bool microsd_is_installed;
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
	float readyFFT[1024];		// 4 * 1024 bytes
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

// static void form_diagonal() {
// 	Vector length as dimensional diagonal for three orthogonal axis
// 	vReal[iter] = sqrt(
// 		(acc_buffer[iter].x * acc_buffer[iter].x) +
// 		(acc_buffer[iter].y * acc_buffer[iter].y) +
// 		(acc_buffer[iter].z * acc_buffer[iter].z)
// 	);
// }

/* Constants that aren't configurable in menuconfig */
#define WEB_SERVER "cheburakha.ru"
#define WEB_PORT 80
#define WEB_URL "http://cheburakha.ru/"


static const char *GET_REQUEST = "GET " WEB_URL " HTTP/1.0\r\n"
    "Host: "WEB_SERVER"\r\n"
    "User-Agent: esp-idf/1.0 esp32\r\n"
    "\r\n";

static const char *POST_REQUEST = "POST " WEB_URL " HTTP/1.0\r\n"
    "Host: "WEB_SERVER"\r\n"
    "User-Agent: esp-idf/1.0 esp32\r\n"
	"name1=wololo1&name2=wololo2\r\n"
    "\r\n";

static void testPOST() {
    char *hdrbuf = calloc(1024, 1);	// init the pointer to array of 1024 elements by 1 size each and full em by zeroes
    assert(hdrbuf);
    char *bodybuf = calloc(4096, 1);
    assert(bodybuf);

	systemlog_ramleft();

    printf("HTTP POST with 3 params\r\n");

	if (formpost) curl_formfree(formpost);
	formpost = NULL;
	lastptr = NULL;

    // Add parameters
    curl_formadd(&formpost, &lastptr, CURLFORM_COPYNAME, "param1", CURLFORM_COPYCONTENTS, "1234", CURLFORM_END);
    curl_formadd(&formpost, &lastptr, CURLFORM_COPYNAME, "param2", CURLFORM_COPYCONTENTS, "esp32", CURLFORM_END);
    curl_formadd(&formpost, &lastptr, CURLFORM_COPYNAME, "param3", CURLFORM_COPYCONTENTS, "Test from ESP32", CURLFORM_END);

    int res = Curl_POST(SETTINGS_POST_URL, hdrbuf, bodybuf, 1024, 4096);
	Curl_print_response(hdrbuf, bodybuf, res);

	free(bodybuf);
    free(hdrbuf);
}

float hamming_window(int n, int _N) {
    return (0.54f - 0.46f * cosf(2*M_PI*n/(_N-1)));
}

#define FFTSIZE 128

void fixedFFTtest(short siren_array[]) {
	int log2n = 7; // 2^10 = 1024

	const int fs = 16384;

	short fx[FFTSIZE * 2];
	short xx[FFTSIZE * 2];

	short module[FFTSIZE];

	for(int i = FFTSIZE; i < FFTSIZE*2; i++) {
		fx[i] = 0;
		xx[i] = 0;
	}

	for (int i = 0; i < FFTSIZE; i++){
		// xx[i] = (siren_array[i+1] - 64/2) << 8;
		xx[i] = (siren_array[i] - 64/2) << 8;
		fx[i] = xx[i] * hamming_window(i, FFTSIZE);
	}
    // Pass to fix_fft real array, imaginary array,
	int scale = fix_fft(&fx[0], &fx[FFTSIZE], log2n, 0);
	printf("scale = %d\n", scale);

	for(int i = 0; i < FFTSIZE; i++) {
		module[i] = (short) sqrt((double)(fx[i] * fx[i] + fx[FFTSIZE+i] * fx[FFTSIZE+i]));
	}

	for(int i = 0; i < FFTSIZE / 2; i++) {
		module[i] *= 2; // restore amplitude
		printf("Index: %d, iter: %d, module: %d\n", i * (fs / 2) / (FFTSIZE/2), i, module[i]);
	}
}

static void FFT(MESSAGE_STRUCT* message, int mpu_number) {
    // Shift the measures array first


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

	// Form mean FFT - calculate the average vReal result
	float mean = message->vReal[0];
	for (int iter = 1; iter < SAMPLES_COUNT; iter++) {
		mean = (mean + message->vReal[iter]) / 2.0;
	}
	message->vRealMean = mean;
}


// Init SD and if success - then make files dancing
static void write_datablock(MESSAGE_STRUCT* message) {
	if(!BOX.microsd_is_installed) return;
		// char dated_filename[40];
		// snprintf(dated_filename, sizeof(dated_filename), "%s/%s.txt", directory, getDateByMask());
		// // SD directory and file detection
		// // Create subroot based on device's serial number
		// snprintf(SD_PATH, sizeof(SD_PATH), "%s", BOX.SETTINGS.SN);
		// sd_directory_create(SD_PATH);
		// // Create folder for sensors into device's subroot
		// snprintf(SD_PATH, sizeof(SD_PATH), "%s/sensors", BOX.SETTINGS.SN);
		// sd_directory_create(SD_PATH);
		// // Create folder for current sensor
		// snprintf(SD_PATH, sizeof(SD_PATH), "%s/sensors/%s", BOX.SETTINGS.SN, CONNECTED_SENSORS[0]);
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

// Append system info, magnitudes from FFT and timestamps into a single JSON message
static void make_datablock(MESSAGE_STRUCT* message) {
	int len = snprintf(message->msg_string, sizeof(message->msg_string), "{");
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"type\":\"mpu9255_0_acc_fft\",");
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"freq\":1024,");
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"tstart\":%.3Lf,", message->mpu_measures.stamp_start);
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"tend\":%.3Lf,", message->mpu_measures.stamp_end);
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"mean_fft\":%.2f,", message->vRealMean);

	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "\"data\":");
	len += StringlibPackArrayIntoField(
		message->msg_string + len,
		sizeof(message->msg_string) - len,
		message->vReal,			// pointer to array
		SAMPLES_COUNT / 2 		// pick a half of FFT output
	);
	len += snprintf(message->msg_string + len, sizeof(message->msg_string) - len, "}");
}

// Send JSON datablock via MQTT
static void send_datablock(MESSAGE_STRUCT* message, mqtt_client* client, char* room_path) {
	if(BOX.mqtt_is_connected) {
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

		if(!xQueueSend(BOX.qh, &mpu_data, 1000)) systemlog_error("Failed to insert into queue for 1000 seconds!\n");
	}
    // Finish task
	BOX.xSensorTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}

void sdTask(void *pvParam) {
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via MQTT
void fftTask(void* pvParam) {
	// Receive MQTT sending object
	mqtt_client *client = (mqtt_client *)pvParam;

	MESSAGE_STRUCT ongoing_message;

	while(true) {

		if(!xQueueReceive(BOX.qh, &ongoing_message.mpu_measures, 5000)) {
			systemlog_error("Failed to receive sensor data within 5000 ms");
			// puts("Failed to receive sensor data within 5000 ms");
		} else {
			systemlog_ramleft();

            // Handle data from various sensors
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter].device.ready) {
					FFT(&ongoing_message, iter);
					// fixedFFTtest(  );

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
	Curl_info();
	testPOST();

	vTaskDelete(NULL);	// task closes itself
}

// MQTT CALLBACKS
void connected_cb(void *self, void *params) {
	mqtt_client *client = (mqtt_client *) self;
	BOX.mqtt_is_connected = true;

	// mqtt_subscribe(client, SETTINGS_MQTT_ROOM_PREFIX, 0);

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
	BOX.mqtt_is_connected = true;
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
	.host = SETTINGS_HOST_IP,
	.port = SETTINGS_MQTT_PORT,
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
			systemlog_success("Wi-Fi connected\n");

			initTimeSystem(BOX.wifi_event_group); // start RTC with SNTP sync - will be performed only after Wi-Fi connection

            // tskNO_AFFINITY is for selecting any suitable core arbitrary by FreeRTOS
			// xTaskCreatePinnedToCore(&curlTask, "curlTask", 10*1024, NULL, 5, NULL, tskNO_AFFINITY);

			// Connect to MQTT server with serial number of current device
			// mqtt_start(&mqtt_client_settings);
			break;

		case SYSTEM_EVENT_STA_DISCONNECTED:
			systemlog_warn("Wi-Fi disconnected!\n");

			/* This is a workaround as ESP32 WiFi libs don't currently
			   auto-reassociate. */
			esp_wifi_connect();

			// Disconnect form MQTT server
			// mqtt_stop();

			xEventGroupClearBits(BOX.wifi_event_group, CONNECTED_BIT);
			break;
		default:
			break;
	}
	return ESP_OK;
}

static void http_get_task(void *pvParameters) {
    const struct addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = SOCK_STREAM,
    };
    struct addrinfo *res;
    struct in_addr *addr;
    int s, r;
    char recv_buf[64];

    while(true) {
        // Wait for the callback to set the CONNECTED_BIT in the event group
        xEventGroupWaitBits( BOX.wifi_event_group, CONNECTED_BIT, false, true, portMAX_DELAY );
        printf("Connected to AP\n");

        int err = getaddrinfo(WEB_SERVER, "80", &hints, &res);

        if(err != 0 || res == NULL) {
            printf("DNS lookup failed err=%d res=%p\n", err, res);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            continue;
        }

        /* Code to print the resolved IP.
           Note: inet_ntoa is non-reentrant, look at ipaddr_ntoa_r for "real" code */
        addr = &((struct sockaddr_in *)res->ai_addr)->sin_addr;
        printf("DNS lookup succeeded. IP=%s\n", inet_ntoa(*addr));

        s = socket(res->ai_family, res->ai_socktype, 0);
        if(s < 0) {
            printf("... Failed to allocate socket.\n");
            freeaddrinfo(res);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            continue;
        }
        printf("... allocated socket\n");

        if( connect(s, res->ai_addr, res->ai_addrlen) != 0 ) {
            printf("... socket connect failed errno=%d\n", errno);
            close(s);
            freeaddrinfo(res);
            vTaskDelay(4000 / portTICK_PERIOD_MS);
            continue;
        }

        printf("... connected\n");
        freeaddrinfo(res);

        if( write(s, POST_REQUEST, strlen(POST_REQUEST)) < 0 ) {
            printf("... socket send failed\n");
            close(s);
            vTaskDelay(4000 / portTICK_PERIOD_MS);
            continue;
        }
        printf("... socket send success\n");

        struct timeval receiving_timeout;
        receiving_timeout.tv_sec = 5;
        receiving_timeout.tv_usec = 0;
        if (setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &receiving_timeout,
                sizeof(receiving_timeout)) < 0) {
            printf("... failed to set socket receiving timeout\n");
            close(s);
            vTaskDelay(4000 / portTICK_PERIOD_MS);
            continue;
        }
        printf("... set socket receiving timeout success\n");

        /* Read HTTP response */
        do {
            bzero(recv_buf, sizeof(recv_buf));
            r = read(s, recv_buf, sizeof(recv_buf)-1);
            for(int i = 0; i < r; i++) {
                putchar(recv_buf[i]);
            }
			printf("\r\n");
        } while(r > 0);

        printf("... done reading from socket. Last read return=%d errno=%d\r\n", r, errno);
        close(s);
        for(int countdown = 10; countdown >= 0; countdown--) {
            printf("%d... \n", countdown);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
        }
		systemlog_ramleft();
        printf("Starting again!\n");
    }
}

void obtainSettings() {
	// Obtain device's unique ID (from internal SPI flash or generate the new one)
	// That unique ID is meaningful for network and SD writing purposes
	size_t SN_length = sizeof(BOX.SETTINGS.SN);
	if ( NVSKeyValueRead("serial_number", BOX.SETTINGS.SN, SN_length) != ESP_OK ) {
		snprintf(BOX.SETTINGS.SN, SN_length, "esp-%s", StringlibGeneratePseudoGUID());	// SN string: 4-symbol prefix + 36-symbol pseudo GUID + '\0' = 41 symbols
		NVSKeyValueWrite("serial_number", BOX.SETTINGS.SN);	// write generated serial into flash
	}
	systemlog("Device serial number is: %s\n", BOX.SETTINGS.SN);

    // Network settings
	snprintf(BOX.SETTINGS.WIFI_SSID, sizeof(BOX.SETTINGS.WIFI_SSID), "%s", DEFAULT_WIFI_SSID);
	snprintf(BOX.SETTINGS.WIFI_PASS, sizeof(BOX.SETTINGS.WIFI_SSID), "%s", DEFAULT_WIFI_PASS);
	systemlog("WIFI SSID:[%s] and PASS:[%s]\n", BOX.SETTINGS.WIFI_SSID, BOX.SETTINGS.WIFI_PASS);

	// Pass unique ID to MQTT settings
	snprintf(mqtt_client_settings.client_id, sizeof(mqtt_client_settings.client_id), "%s", BOX.SETTINGS.SN);
}

// Generate according to serial number MQTT room path for messages delivering
static void form_paths(VIBRABOX_STRUCT* box) {
	for(int iter = 0; iter < COUNT(box->MPUs); iter++) {
        // Make MQTT paths
		snprintf(box->MPUs[iter].room_path, sizeof(box->MPUs[iter].room_path), "%s%s/sensors/%s_acc_fft", SETTINGS_MQTT_ROOM_PREFIX, box->SETTINGS.SN, box->MPUs[iter].device.name);
	}
}

void startSensors() {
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
}

static void initSystem() {
	// Call NVS flash init before TCP/IP stack init - TCP testing needs NVS for some purposes
	NVSInit();

	// Set device serial number, WiFi credentials etc
	obtainSettings();

	startSensors();

	// MICROSD LIB USES HSPI
	BOX.microsd_is_installed = sd_init();
	if( BOX.microsd_is_installed ) {
		systemlog_success("SD card is installed\n");
		// Final file path _INSIDE SDCARD LIB_ will be as exampled: "/sdcard/sensor1/20171212.txt"
		// There it will be as sensor1/20171212.txt
	} else {
		systemlog_error("SD card not found!\n");
	}

	// Init FreeRTOS variables
	BOX.xSensorTask = NULL;
	BOX.xFFTTask 	= NULL;
	// Create queue with 1 almost always free place for buffering (while CPU is being overheaded)
	BOX.qh = xQueueCreate(2, sizeof(MEASURE_STRUCT));

	form_paths(&BOX);

	systemlog_ramleft();
}

static void rebootSystem() {
	systemlog_warn("Attempting to reboot a system!\n");
	if(BOX.microsd_is_installed) sd_uninit(); // Uninit the SD card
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

	// wifi_config_t wifi_config;
	// strcpy( (char*) wifi_config.sta.ssid, BOX.SETTINGS.WIFI_SSID );		// cast SSID char array to uint8_t array
	// strcpy( (char*) wifi_config.sta.password, BOX.SETTINGS.WIFI_PASS );
    //
	// printf("Network initialization ...\n");
	// printf("SSID is: %s, PASS is: %s\n", wifi_config.sta.ssid, wifi_config.sta.password);

	wifi_config_t wifi_config = {
		.sta = {
			.ssid = 	DEFAULT_WIFI_SSID,
			.password = DEFAULT_WIFI_PASS,
		},
	};
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	printf("Starting the Wi-Fi with given SSID:[%s] and password:[%s]\n", DEFAULT_WIFI_SSID, DEFAULT_WIFI_PASS);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Main APP enter point
void app_main() {
	vTaskDelay(5000/portTICK_PERIOD_MS);
	systemlog("Startup ...\n");

	// Init flash, get device ID, check stats, init SD card
	initSystem();
	// Start network stack
	initNetwork();

	xTaskCreate(&http_get_task, "http_get_task", 4096, NULL, 5, NULL);
}
