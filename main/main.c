// FreeRTOS and system libs
#include "esp_system.h"
#include "esp_event_loop.h" // ESP_ERROR_CHECK etc
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"

// Application libs
#include "helper.h"
#include "settings.h"
#include "apptime.h"

// Network components
#include "esp_wifi.h"
#include "http.h"

// Storage components
#include "nvs_kv.h"		// Non-Volatile Storage wrapper for key-value handling
#include "microsd.h"	// micro SD library wrapper over virtual file system

// Calculations
#include "extended_math.h"
#include "MPU9255.h"
#include "arduinoFFT.h"
#include "miniz.h"


// Production proof
#define YASHA "LUCSHE BI DELALI NA RASPBERRY"

#define SENSOR_TYPE__MPU 	 "mpu9255"
#define MEASURE_TYPE__ACCFFT "accfft"

// Whole device's common object
typedef struct {
	// Device's SN, WIFI SSID/PASS etc
	SETTINGS_STRUCT SETTINGS;
	// FreeRTOS tasks and queue management
	QueueHandle_t measuresQueue,
				  datablockQueue;
	BaseType_t 	xReturnedKiloTask,// returned while task creating
				xReturnedFFTTask,
				xReturnedSDTask,
				xReturnedZIPTask,
				xReturnedHTTPTask;
	TaskHandle_t xKiloTask,	// task for measurements
				 xFFTTask,	// task for calculations
				 xSDTask,	// task for writing into storage
				 xZIPTask,	// task for zip compression over saved file
				 xHTTPTask;	// task for prepared file sending
	// Connection handlers
	EventGroupHandle_t wifi_event_group;	// Wi-Fi stack handling
	EventGroupHandle_t sntp_event_group;	// SNTP time getting
	// Attached sensors devices
	MPU_STRUCT MPUs[3];
} VIBRABOX_STRUCT;

// Measures handler structure plus timestamps
typedef struct {
	// Stamps are FreeRTOS ticks since whole device started, one tick is 1ms (configured in Make SDK via menuconfig)
	long double stamp_start;	// 10 bytes
	long double stamp_end;		// 10 bytes
	float accelerobuf[2][1000];	// 2 * 1000 * 4 bytes
} MEASURE_STRUCT;	// ~ 8020+ bytes

// Input vector that receive computed results from FFT
typedef struct {// datablock mask
	float vReal[1024];		// 1024 * 4 bytes
	float vImag[1024];		// 1024 * 4 bytes
	float vRealMean;		// 4 bytes
} FFT_STRUCT;	// ~ 8196+ bytes

// Formed message which string is meant to be sent via network
typedef struct {
	char sensor_device[32];	// 4 * 32 bytes - sensor device nomenclature: sensor type + onboard index number + measurements type
	long double stamp_start;// 10 bytes - measurement start UNIX time, ms precision, UTC+0 (default)
	long double stamp_end;	// 10 bytes - measurement ending UNIX time, ms precision, UTC+0 (default)
	int frequency;			// 4 bytes - measure frequency (optional)
	float mean_fft;			// 4 bytes - mean FFT (optional)
	float data[1024];		// 4 * 1024 - array with data
} DATABLOCK_STRUCT;	// ~ 4348+ bytes


// FFT frequency setting and buffer variables
#define MEASUREMENT_FREQ 	1000
#define SAMPLES_COUNT 		1024	// This value MUST be a power of 2

// Spawn device's global object
VIBRABOX_STRUCT BOX;



void FFT(MEASURE_STRUCT* measures, int mpu_number, FFT_STRUCT* fft_data) {
	// TODO: Shift the measures array first
	// ...
	// TODO: Deal with diagonal from three axis
	// ...
	// static void form_diagonal() {
	// 	Vector length as dimensional diagonal for three orthogonal axis
	// 	vReal[iter] = sqrt(
	// 		(acc_buffer[iter].x * acc_buffer[iter].x) +
	// 		(acc_buffer[iter].y * acc_buffer[iter].y) +
	// 		(acc_buffer[iter].z * acc_buffer[iter].z)
	// 	);
	// }

	// Fill the real array by measurements from accelerations
	for (int iter = 0; iter < MEASUREMENT_FREQ; iter++) {
		// HACK - take only x dimension on that development stage
		fft_data->vReal[iter] = measures->accelerobuf[mpu_number][iter];
	}
	// HACK: fill the rest 24 values equaled to last measured
	for(int iter = MEASUREMENT_FREQ; iter < SAMPLES_COUNT; iter++) {
		fft_data->vReal[iter] = measures->accelerobuf[mpu_number][MEASUREMENT_FREQ-1];
	}
	// Imaginary part must be zeroed in case of looping to avoid wrong calculations and overflows
	memset(fft_data->vImag, 0.0, sizeof(fft_data->vImag));
	// printf("Weighed data:\n");
	arduinoFFT_Windowing(fft_data->vReal, SAMPLES_COUNT, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */
	// printf("Computed Real values:\n");
	arduinoFFT_Compute(fft_data->vReal, fft_data->vImag, SAMPLES_COUNT, FFT_FORWARD); /* Compute FFT */
	// printf("Computed magnitudes:\n");
	arduinoFFT_ComplexToMagnitude(fft_data->vReal, fft_data->vImag, SAMPLES_COUNT); /* Compute magnitudes */
	// HACK
	fft_data->vReal[0] = fft_data->vReal[SAMPLES_COUNT];
	// Form an appropriate output
	for(int iter = 0; iter < SAMPLES_COUNT; iter++) {
		// Form an absolute magnitudes
		fft_data->vReal[iter] = ABS(fft_data->vReal[iter]);
	}
	// Form mean FFT - calculate the average vReal result
	float mean = fft_data->vReal[0];
	for (int iter = 1; iter < SAMPLES_COUNT; iter++) {
		mean = (mean + fft_data->vReal[iter]) / 2.0;
	}
	fft_data->vRealMean = mean;
}


// Task that should grab measuring data from sensors
static void KiloTask(void* pvParam) {
	MEASURE_STRUCT mpu_data;	// ~ 8020+ bytes
    // total must be allocated 8.5kb+ for that task
	while(true) {
		// Measure acceleration for 1000 samples (~1 second) and timestamps
		mpu_data.stamp_start = whatCurrentMilliTimeIs();
		mpu_read_data(BOX.MPUs, mpu_data.accelerobuf[0], mpu_data.accelerobuf[1]);	// form 1kHz x 1sec of triple-axis acceleration data
		mpu_data.stamp_end = whatCurrentMilliTimeIs();

        // Send measurements data to calculate over it
		if(!xQueueSend(BOX.measuresQueue, &mpu_data, 1000)) systemlog_warn("Failed to insert data into [measures] queue for 1000 seconds!\n");
	}
	// Finish task
	BOX.xKiloTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via network
static void FFTTask(void* pvParam) {
	MEASURE_STRUCT measures_data;	// ~ 8020+ bytes
	FFT_STRUCT fft_data;			// ~ 8196+ bytes
	DATABLOCK_STRUCT datablock;		// ~ 4348+ bytes
    // total must be allocated 21kb+ for that task
	while(true) {
        // Task awaits measures struct data from queue pipe for 5000ms
		if(xQueueReceive(BOX.measuresQueue, &measures_data, 5000)) {
			// Handle data from various sensors
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter].device.ready) {

					FFT(&measures_data, iter, &fft_data);
					memcpy( datablock.data, fft_data.vReal, sizeof(datablock.data) );
					datablock.mean_fft 		= fft_data.vRealMean;
					datablock.frequency 	= MEASUREMENT_FREQ;
					datablock.stamp_start 	= measures_data.stamp_start;
					datablock.stamp_end 	= measures_data.stamp_end;
					snprintf(datablock.sensor_device, sizeof(datablock.sensor_device), "%s_%d_%s", SENSOR_TYPE__MPU, iter, MEASURE_TYPE__ACCFFT);
					// Send calculated data to write it into sd card
					if(!xQueueSend(BOX.datablockQueue, &datablock, 1000)) systemlog_warn("Failed to insert data into [datablock] queue for 1000 seconds!\n");
				}
			}
		} else {
			systemlog_warn("Failed to receive data from [measures] queue within 5000 ms!");
		}
	}
	// Finish task
	BOX.xFFTTask = NULL;// null the task handler
	vTaskDelete(NULL);	// task closes itself
}

static void SDTask(void* pvParam) {
	DATABLOCK_STRUCT blk;		// ~ 4348+ bytes
	FILE_STRUCT working_file;	// ~ 1024 bytes
	char bufpath[255];			// ~ 1020 bytes
	// total must be allocated 7kb+ for that task

	// Check SD card presence exlicitly
	if( sd_card_is_mounted() ) {
		int64_t SDCAPACITY = sd_card_total_size();
		int64_t SENSORSSIZE = sd_directory_size(SD_BASE_ROOT);
		int64_t DELETEDCOUNT = 0;
		int64_t CURRENTFILESIZE = 0;

		// Run task all the time
		while (true) {
			// Check if remaining space is not less than 500mb
			if( SDCAPACITY - SENSORSSIZE <= SD_FREESPACE_OFFSET ) {
				systemlog_warn("Too few space remains on SD card, clearing files that have been already sent ...\n");
				DELETEDCOUNT = sd_files_delete_by_mask(BOX.SETTINGS.SENSORS_SUBDIRECTORY, ".sent");
				systemlog_warn("Deleted count is [%lld]", DELETEDCOUNT);
				vTaskDelay(50 / portTICK_PERIOD_MS);
				SENSORSSIZE = sd_directory_size(SD_BASE_ROOT);
				vTaskDelay(50 / portTICK_PERIOD_MS);
				continue;
			}
			// Creating current file
			snprintf(working_file.path, sizeof(working_file.path), "%s/%lld", BOX.SETTINGS.SENSORS_SUBDIRECTORY, (long long) whatCurrentMilliTimeIs() );
			systemlog("Creating new file [%s] ...", working_file.path);
			working_file.stream = sd_file_open(working_file.path, "a");	// open file with append mode
			// Add device meta info to file
			sd_file_append(working_file.stream, "{\r\n\"meta\":{\"device_id\":\"%s\",\"device_description\":\"%s\",\"sensors\":[", BOX.SETTINGS.SN, BOX.SETTINGS.DESCRIPTION);
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter].device.ready) {
					if(iter > 0) {
						if(BOX.MPUs[iter-1].device.ready) sd_file_append(working_file.stream, ",");
					}
					sd_file_append(working_file.stream, "\"%s_%d_%s\"", SENSOR_TYPE__MPU, iter, MEASURE_TYPE__ACCFFT);
				}
			}
			sd_file_append(working_file.stream, "]},\r\n\"data\":[\r\n");
			// Start receiving data - put JSON's objects as array items
			int failcounter = 10;	// loop safety
			while( working_file.stream && failcounter > 0 ) {
				if(xQueueReceive(BOX.datablockQueue, &blk, 5000)) {
					failcounter = 10;
					// ADD NEW DATA TO FILE
					sd_file_append(
						working_file.stream,
						"{\"dv\":\"%s\",\"ts\":%.3Lf,\"te\":%.3Lf,\"fr\":%d,\"av\":%.2f,\"dt\":[%.2f",
						blk.sensor_device, blk.stamp_start, blk.stamp_end, blk.frequency, blk.mean_fft, blk.data[0]
					);
					for(int iter = 1; iter < COUNT(blk.data) / 2; iter++) sd_file_append(working_file.stream, ",%.2f", blk.data[iter]);	// pick a half of FFT output
					sd_file_append(working_file.stream, "]}");
					// Calculate file's size
					CURRENTFILESIZE = sd_file_size_stream(working_file.stream);
					systemlog("Appended, filesize is [%lld]", CURRENTFILESIZE);
					// Check if file's size is less than limitation
					if( CURRENTFILESIZE < FILE_SIZE_LIMIT ) {	// continue to add JSON's objects
						sd_file_append(working_file.stream, ",\r\n");
					} else {							// stop adding new data if file is full - switch to newer one
						sd_file_append(working_file.stream, "\r\n]\r\n}\r\n");
						break;
					}
				} else {
					failcounter--;
					systemlog_warn("Failed to receive data from [datablock] queue within 5000 ms!");
				}
			}
			SENSORSSIZE += sd_file_size_stream(working_file.stream);// update directory size

			systemlog_warn("Current file is too big, closing ...");
			sd_file_close(working_file.stream);
			// Add array's closing bracket
			snprintf(bufpath, sizeof(bufpath), "%s_%lld.json", working_file.path, (long long) whatCurrentMilliTimeIs() );
			sd_file_rename(working_file.path, bufpath);
		}
	}
	// Finish task
	BOX.xSDTask = NULL;	// null the task handler
	vTaskDelete(NULL);	// task closes itself
}

static void HTTPTask(void* pvParam) {
	FILE_STRUCT working_file;	// ~ 1024 bytes
	char bufpath[255];			// ~ 1020 bytes

	while (true) {
		// Find first occurence file by ".json" extension
		sd_find_file_by_extension(BOX.SETTINGS.SENSORS_SUBDIRECTORY, ".json", working_file.path);
		// If any file found
		if( strlen(working_file.path) ) {
			systemlog("Starting to send file [%s] ...", working_file.path);

			// Wait for the WiFi to be connected
			xEventGroupWaitBits( BOX.wifi_event_group, CONNECTED_BIT, false, true, portMAX_DELAY );

			// Send that file to backend and rename it's extension if sending is successful
			if( HTTP_SendTextFile(BOX.SETTINGS.HTTP_DOMAIN, BOX.SETTINGS.HTTP_ROUTE, BOX.SETTINGS.HTTP_PORT, &working_file) ) {
				systemlog("File [%s] is sent!", working_file.path);
				snprintf(bufpath, sizeof(bufpath), "%s.sent", working_file.path );
				sd_file_rename(working_file.path, bufpath);
				vTaskDelay(2000 / portTICK_PERIOD_MS);	// left some cpu window
			} else {
				systemlog_warn("Failed to send file [%s], retry in 10s ...", working_file.path);
				vTaskDelay(10000 / portTICK_PERIOD_MS);
			}
		} else {
			systemlog_warn("No saved files present - awaiting for 20s ...");
			vTaskDelay(20000 / portTICK_PERIOD_MS);
		}
	}
	// Finish task
	BOX.xHTTPTask = NULL;	// null the task handler
	vTaskDelete(NULL);		// task closes itself
}

static void ZIPTask(void* pvParam) {
	while (true) {

	}

}

// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void* ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(BOX.wifi_event_group, CONNECTED_BIT);
			systemlog_success("Wi-Fi connected\n");
			initTimeSystem(&BOX.wifi_event_group, &BOX.sntp_event_group); // start RTC with SNTP sync - will be performed only after Wi-Fi connection
			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			xEventGroupClearBits(BOX.wifi_event_group, CONNECTED_BIT);
			systemlog_warn("Wi-Fi unconnected!\n");
			/* This is a workaround as ESP32 WiFi libs don't currently auto-reassociate. */
			esp_wifi_connect();
			break;
		default:
			break;
	}
	return ESP_OK;
}

void initFileStorage() {
	if( sd_init() ) {	// ! MICROSD LIB USES HSPI !
		systemlog_success("SD card is installed\n");
	} else {
		systemlog_error("SD card is not found!\n");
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

	// Find config file at SD ROOT
	if( sd_card_is_mounted() ) {
		// Mountpoint root of VFS is "/sdcard/"
		char path[255];	// 4 * 255 bytes

		// Subroot for current device based on it's GUID-made SN
		snprintf(path, sizeof(path), "%s/%s", SD_BASE_ROOT, BOX.SETTINGS.SN);
		if( !sd_directory_exist(path) ) sd_directory_create(path);

		// Sensors directory inside device's subroot
		snprintf(BOX.SETTINGS.SENSORS_SUBDIRECTORY, sizeof(BOX.SETTINGS.SENSORS_SUBDIRECTORY), "%s/%s/%s", SD_BASE_ROOT, BOX.SETTINGS.SN, SENSORS_DIRNAME);
		if( !sd_directory_exist(BOX.SETTINGS.SENSORS_SUBDIRECTORY) ) sd_directory_create(BOX.SETTINGS.SENSORS_SUBDIRECTORY);

		FILE_STRUCT working_file;	// ~ 1024 bytes
		sd_find_file_by_extension(SD_BASE_ROOT, ".cfg", working_file.path);

		// If any settings file is present
		if( strlen(working_file.path) ) {
			systemlog_success("Config file is present");
			// Wi-Fi settings
			sd_get_value_by_key(working_file.path, "ssid", BOX.SETTINGS.WIFI_SSID);
			sd_get_value_by_key(working_file.path, "pass", BOX.SETTINGS.WIFI_PASS);
			// HTTP posting settings
			sd_get_value_by_key(working_file.path, "http_domain", BOX.SETTINGS.HTTP_DOMAIN);
			sd_get_value_by_key(working_file.path, "http_route",  BOX.SETTINGS.HTTP_ROUTE);
			sd_get_value_by_key(working_file.path, "http_port",   BOX.SETTINGS.HTTP_PORT);
			// Other
			sd_get_value_by_key(working_file.path, "description", BOX.SETTINGS.DESCRIPTION);
		} else {
			systemlog_warn("No config file on SD!");
		}

	}

}

void startSensors() {
	// Start SPI buses and sensors accordingly
	// Start VSPI bus - MOSI is 21, MISO is 22, SCLK is 18
	spi_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);
	// Init first sensor, CS pin is 19
	BOX.MPUs[0].device = mpu_init(VSPI_HOST, GPIO_NUM_19);
	// USE HSPI ONLY WHEN SD IS NOT BEING USED!
	// Start HSPI bus - MOSI is 17, MISO is 5, SCLK is 16
	// spi_init(HSPI_HOST, GPIO_NUM_17, GPIO_NUM_5, GPIO_NUM_16);
	// Init second sensor, CS pin is 23
	BOX.MPUs[1].device = mpu_init(VSPI_HOST, GPIO_NUM_23);
}

void initSystem() {
	// Start Non-Volatile Storage stack
	NVSInit();	// ! Call NVS flash init before TCP/IP stack init - TCP testing needs NVS for some purposes !
	// SD card detection and initialization
	initFileStorage();
	// Set device serial number, WiFi credentials etc
	obtainSettings();
    // Obtain connected sensors and preinit them if they are present
	startSensors();
}

void rebootSystem() {
	systemlog_warn("Attempting to reboot a system!\n");
	if( sd_card_is_mounted() ) sd_uninit(); // Uninit the SD card
	deviceRestart();
}

// Create TCP stack and attemp to start wi-fi and connect to AP
void initNetwork() {
	tcpip_adapter_init();
	BOX.wifi_event_group = xEventGroupCreate();
	BOX.sntp_event_group = xEventGroupCreate();
	ESP_ERROR_CHECK(esp_event_loop_init(wifi_event_handler, NULL));
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

	wifi_config_t wifi_config = { .sta = { .ssid = "", .password = "", }, };
	memcpy(
		wifi_config.sta.ssid,
		strlen(BOX.SETTINGS.WIFI_SSID) > 0 ? (uint8_t*) BOX.SETTINGS.WIFI_SSID : (uint8_t*) DEFAULT_WIFI_SSID,	// cast char array to uint8_t array
		sizeof(wifi_config.sta.ssid)
	);
	memcpy(
		wifi_config.sta.password,
		strlen(BOX.SETTINGS.WIFI_PASS) > 0 ? (uint8_t*) BOX.SETTINGS.WIFI_PASS : (uint8_t*) DEFAULT_WIFI_PASS,
		sizeof(wifi_config.sta.password)
	);
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	printf("Starting the Wi-Fi with given SSID [%s] and password [%s]\n", wifi_config.sta.ssid, wifi_config.sta.password);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Create FreeRTOS tasks and stack em at system schelduler
void initApp() {
	// Create queues with 1 almost always free place for buffering (while CPU is being overheaded for specific task)
	BOX.measuresQueue 	= xQueueCreate(2, sizeof(MEASURE_STRUCT));	// ~ 2 x 8020+ bytes
	BOX.datablockQueue 	= xQueueCreate(2, sizeof(DATABLOCK_STRUCT));// ~ 2 x 4348+ bytes

	// Wait for SNTP to obtain time - otherwise timestamps would be taken from two last centuries
	xEventGroupWaitBits(BOX.sntp_event_group, CONNECTED_BIT, false, true, portMAX_DELAY);

	// Init FreeRTOS task variables in backward order
	int kiloWORDsize = 1024;// in bytes
	BOX.xReturnedKiloTask	= xTaskCreatePinnedToCore(&KiloTask, "KiloTask", 10 * kiloWORDsize, NULL, 9, BOX.xKiloTask, 1);	// spawn on second core
	BOX.xReturnedFFTTask	= xTaskCreatePinnedToCore(&FFTTask, "FFTTask", 22 * kiloWORDsize, NULL, 5, BOX.xFFTTask, 1);
	BOX.xReturnedSDTask 	= xTaskCreatePinnedToCore(&SDTask, "SDTask", 9 * kiloWORDsize, NULL, 5, BOX.xSDTask, 1);
	BOX.xReturnedHTTPTask 	= xTaskCreatePinnedToCore(&HTTPTask, "HTTPTask", 22 * kiloWORDsize, NULL, 4, BOX.xHTTPTask, 0);
}

// Main APP enter point
void app_main() {
	// Init flash, get device ID, check stats, init SD card
	initSystem();
	// Start network stack
	initNetwork();
    // Append tasks to system scheduler
	initApp();
}
