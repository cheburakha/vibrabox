// FreeRTOS and ESP-IDF system libs
#include "esp_system.h"
#include "esp_event_loop.h" // ESP_ERROR_CHECK etc
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "freertos/timers.h"
#include "esp_wifi.h"

// Application components
#include "helper.h"
#include "settings.h"

#include "timelib.h"		// UNIX real-time component with SNTP and timezones
#include "nvs_kv.h"			// Non-Volatile Storage wrapper for key-value handling
#include "microsd.h"		// micro SD library wrapper over virtual file system
#include "extended_math.h"	// math macros
#include "arduinoFFT.h"
#include "wifi.h"
#include "http.h"
#include "zlib.h"

#include "sensors_typedefs.h"
#include "sensors_interfaces.h"
#include "sensors_mpu_9255.h"

// Production proof
#define YASHASAYS "LUCSHE BI DELALI NA RASPBERRY"

// C99 key-value style assignment
const char* sensors_typelist[] = {
	[mpu6050_sensor] = "mpu6050",
	[mpu9250_sensor] = "mpu9250",
	[mpu9255_sensor] = "mpu9255",
	[dht11_sensor] = "dht11",
	[dht22_sensor] = "dht22",
	[bmp280_sensor] = "bmp280",
};

const char* measures_typelist[] = {
	[acc_measure] = "acc",
	[acc_fft_measure] = "accfft",
	[temp_measure] = "temp",
	[mag_measure] = "mag",
	[vel_measure] = "vel",
	[light_measure] = "light",
};

const char* modes_list[] = {
	[mode_nonstop] = "nonstop",
	[mode_minuteman] = "minuteman",
	[mode_stopped] = "stopped",
};

// Channel - measurements task object prototype
typedef struct {
	TaskHandle_t handler;
	QueueHandle_t* pipe;
	TimerHandle_t timer;
	int timer_id;
	MPU_DEVICE_S* device;
	CHANNEL_DATA_S data;
} CHANNEL_S;

// Whole device's common object definition
typedef struct {

	// Hardware components
	SD_S sd;		// attached storage card
	WIFI_S wifi;	// wireless network control
	EventGroupHandle_t system_events;	// wifi connection, sntp gaining, freespace enough etc

	// Scheduler and queue management
	QueueHandle_t channelQueue,
				  writeQueue;
	TaskHandle_t xWatchTask,	// observer task
				 xProcessingTask,	// calculations
				 xWriteTask,		// writing into storage
				 xCompressTask,		// compression over saved file
				 xSendTask;			// task for prepared file sending

	SETTINGS_S 	settings;	// device's SN, description, toggles etc
	STATS_S 	stats;		// statistics since boot
	HTTP_HOST_S dest_server;// backend server's destination info

	MPU_DEVICE_S* MPUs[2];				// attached physical sensors as devices for channels
	CHANNEL_INFO_S* channels_info[2];	// channel's descriptions
	CHANNEL_S* channels[2];				// channel's task objects with data output and meta reference

} VIBRABOX_S;

// Create device's global object
static VIBRABOX_S BOX;


void calculateFFT(float* src, size_t src_count) {
	static float vReal[4096];
	static float vImag[4096];

	int iter = 0;
	size_t fft_count = (size_t) (src_count * 1.024);// FFT-in count must be a power of two

	// Clear arrays
	for(iter = 0; iter < fft_count; iter++) {
		vReal[iter] = 0;
		vImag[iter] = 0;
	}

	memcpy( vReal, src, sizeof(float) * src_count );
	// HACK - fill the rest with last values
	for(iter = src_count; iter < fft_count; iter++) vReal[iter] = vReal[iter-1];

	arduinoFFT_Windowing(vReal, fft_count, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */
	arduinoFFT_Compute(vReal, vImag, fft_count, FFT_FORWARD); 	/* Computed real values FFT */
	arduinoFFT_ComplexToMagnitude(vReal, vImag, fft_count); 	/* Compute magnitudes */

	// HACK because of zeroed end in source array
	vReal[0] = vReal[1];
	// Form an appropriate output - take only half of output and absolute it
	for(iter = 0; iter < src_count/2; iter++) vReal[iter] = ABS(vReal[iter]);
	memcpy( src, vReal, sizeof(float) * (src_count/2) );
}

// Form mean value of source data array
float calculateMean(float* data, const size_t count) {
	float mean = data[0];
	for(int iter = 1; iter < count - 1; iter++)
		mean = ((mean + data[iter]) / 2.0);
	return mean;
}

static bool storageLessThanLimit(VIBRABOX_S* box) {
	sd_card_getspace(&box->sd);
	return (box->sd.mbytes_free <= SETTINGS_FREESPACE_OFFSET);
}

static void deleteBlankFiles(VIBRABOX_S* box) {
	int deleted = 0;
	if( (deleted += sd_files_delete_blanks(box->settings.measured_dir)) > 0 ) {
		box->stats.deleted += deleted;
		systemlog_warn("Deleted [%u] blank files", deleted);
	}
}


static void WatchTask(void* pvParam) {
	// VIBRABOX_S* box = (VIBRABOX_S*) pvParam;

	const int watchDelay = 10 * 1000;	// ms

	while(true) {
		systemlog_warn("I'm watching ...");
		systemlog_ramleft();

		// Check if remaining space is not less than offset
		// deleteBlankFiles(box);	// VERY SLOW because of stat
		if( storageLessThanLimit(&BOX) ) {
			// Insufficient storage amount - clearing
			xEventGroupClearBits(BOX.system_events, SPACE_ENOUGH_BIT);
			systemlog_warn("Free space [%hu], limit [%d], clearing ...", BOX.sd.mbytes_free, SETTINGS_FREESPACE_OFFSET);

			// Clear files that already sent
			BOX.stats.deleted += sd_directory_clear(BOX.settings.sent_dir);
			// If there is still not enough space then attempt to clear finished but not sent files
			if( storageLessThanLimit(&BOX) ) BOX.stats.deleted += sd_directory_clear(BOX.settings.measured_dir);

			systemlog_warn("Total cleared files: [%u]", BOX.stats.deleted);
		}
		if( (xEventGroupGetBits(BOX.system_events) & SPACE_ENOUGH_BIT) == 0 ) xEventGroupSetBits(BOX.system_events, SPACE_ENOUGH_BIT);

		vTaskDelay(watchDelay / portTICK_PERIOD_MS);
	}
	BOX.xWatchTask = NULL;
	vTaskDelete(NULL);
}

// Task that should grab measuring data from sensors
void ChannelTask(void* pvParam) {
	// Inner variables
	CHANNEL_S* channel = (CHANNEL_S*) pvParam;	// get channel's object from passed argument
	int frequency = channel->data.info->freq;	// meaningful for delays between measures
	int iter = 0;								// ITERATOR
	float* dest = NULL;							// measurements array's pointer
	size_t quantity = 0;						// length of measurements array
	switch(channel->data.info->mtype) {
		case acc_fft_measure:
			dest = channel->data.measures.accel.array_x;
			quantity = COUNT(channel->data.measures.accel.array_x);
			break;
		case acc_measure:
			dest = channel->data.measures.accel.array_x;
			quantity = COUNT(channel->data.measures.accel.array_x);
			break;
		default: break;
	}
	// Run task all the time
	while(dest != NULL) {
		// Wait for SNTP to obtain time - otherwise timestamps would be taken from two last centuries
		xEventGroupWaitBits(BOX.system_events, SNTP_GAIN_BIT, false, true, portMAX_DELAY);

		// Detect channel mode
		if(channel->data.info->mode == mode_stopped) {
			vTaskDelay( 10 * 1000 / portTICK_PERIOD_MS);
			systemlog_warn("Channel [%u] is disabled", channel->data.info->name);
		} else if(channel->data.info->mode == mode_minuteman) {
			vTaskDelay( 60 * 1000 / portTICK_PERIOD_MS);
		}

		// Measure data for samples and mark timestamps
		channel->data.ts.start = whatCurrentMilliTimeIs();
		for(iter = 0; iter < quantity; iter++) {
			mpu_read_data(channel->device, &dest[iter]);	// TODO: different callbacks
			vTaskDelay( (1000/frequency) / portTICK_PERIOD_MS);	// delay for ms amount
		}
		channel->data.ts.end = whatCurrentMilliTimeIs();
		// Send measurement data for processing
		if( !xQueueSend( *(channel->pipe), &(channel->data), 1000 ) ) systemlog_warn("Failed to put into [channelqueue] for 1s!");
	}
	// Finish channel task
	channel->handler = NULL;
	if(channel->data.info != NULL) free(channel->data.info);
	if(channel != NULL) free(channel);
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via network
static void ProcessingTask(void* pvParam) {
	// Inner variables
	static CHANNEL_DATA_S channel_data;
	static float* src = NULL;	// source array's pointer
	static size_t quantity = 0;
	static bool doFFT = false;

	while(true) {
        // Task awaits measures struct data from queue pipe for 5000ms
		// channel_data = (CHANNEL_DATA_S) {0};	// clear data struct
		if( !xQueueReceive(BOX.channelQueue, &channel_data, 10000) ) {
			systemlog_warn("No data in [channelqueue] for 10s!");
			continue;
		}
		if(channel_data.info == NULL) {
			systemlog_warn("Undefined data!");
			continue;
		}

		// Got data - process it
		switch(channel_data.info->mtype) {
			case acc_fft_measure:
				src = channel_data.measures.accel.array_x;
				quantity = COUNT(channel_data.measures.accel.array_x);
				doFFT = true;
				break;
			case acc_measure:
				src = channel_data.measures.accel.array_x;
				quantity = COUNT(channel_data.measures.accel.array_x);
				doFFT = false;
				break;
			default: break;
		}

		if(doFFT) {
			// TODO: Shift the measures array first
			// TODO: Deal with diagonal from three axis - now it takes only 'x' dimension on that development stage
			// form_diagonal(acc_buffer[iter].x, acc_buffer[iter].y, acc_buffer[iter].z);
			calculateFFT(src, quantity);
			channel_data.av = calculateMean(src, quantity/2);
		} else {
			channel_data.av = calculateMean(src, quantity);
		}

		// Send calculated data to writing task
		if(!xQueueSend(BOX.writeQueue, &channel_data, 1000)) systemlog_warn("Failed to put into [writequeue] for 1s!");
	}
	BOX.xProcessingTask = NULL;
	vTaskDelete(NULL);
}


//
static void WriteTask(void* pvParam) {
	// Inner variables
	static CHANNEL_DATA_S channel_data;
	static FILE_STRUCT writing_file;// ~ 1024 bytes
	static char buffer[255];		// 1020 bytes
	static int64_t currentsize = 0;		// 8 bytes - opened file's size
	static int window = 0, frequency = 0;
	static int iter = 0, outer = 0;
	static float* src = NULL;	// source array's pointer
	static size_t quantity = 0;

	// Check SD card presence exlicitly
	while(BOX.sd.mounted) {
		// Perform only if enough memory amount remains
		xEventGroupWaitBits(BOX.system_events, SPACE_ENOUGH_BIT, false, true, portMAX_DELAY);

		// Task awaits measures struct data from queue pipe for 5000ms
		// channel_data = (CHANNEL_DATA_S) {0};	// clear data substruct
		if( !xQueueReceive(BOX.writeQueue, &channel_data, 10000) ) {
			systemlog_warn("No data in [writequeue] for 10s!");
			continue;
		}

		src = channel_data.measures.accel.array_x;
		quantity = COUNT(channel_data.measures.accel.array_x);

		// Check if file has been already opened - otherwise create a new one
		if( writing_file.stream == NULL ) {
			snprintf(writing_file.path, sizeof(writing_file.path), "%s/%lld", BOX.settings.measured_dir, (long long) channel_data.ts.start );
			systemlog("Creating new file [%s] ...", writing_file.path);
			if( (writing_file.stream = sd_file_open(writing_file.path, "a")) == NULL ) {// open file with append mode
				systemlog_error("Couldn't open [%s] !", writing_file.path);
				vTaskDelay(200 / portTICK_PERIOD_MS);
				continue;
			}

			// Add device's meta to a new file
			sd_file_append(writing_file.stream, "{\r\n\"meta\":{\"id\":\"%s\",\"description\":\"%s\",\"channels\":{", BOX.settings.SN, BOX.settings.description);
			for(outer = 0; outer < COUNT(BOX.channels_info); outer++) {
				if(BOX.channels_info[outer] == NULL) continue;
				if(outer > 0) { if(BOX.channels_info[outer-1] != NULL) sd_file_append(writing_file.stream, ","); }

				sd_file_append(
					writing_file.stream,
					"\"%u\":{\"type\":\"%s\",\"description\":\"%s\",\"mode\":\"%s\",\"device\":\"%s\",\"freqs\":[0.0",
					BOX.channels_info[outer]->name,
					measures_typelist[BOX.channels_info[outer]->mtype],
					BOX.channels_info[outer]->descr,
					modes_list[BOX.channels_info[outer]->mode],
					sensors_typelist[BOX.channels_info[outer]->dtype]
				);
				window = BOX.channels_info[outer]->window;
				frequency = BOX.channels_info[outer]->freq;
				for(iter = 1; iter < frequency * window; iter++) {
					if(iter%2 == 0) sd_file_append(writing_file.stream, ",%.2f", ((float) iter/2.0) / ((float) window) );
				}
				sd_file_append(writing_file.stream, "]}");
			}
			sd_file_append(
				writing_file.stream,
				"},\"br0\":\"%s\",\"br1\":\"%s\",\"sd\":\"%humb/%humb\",\"ram\":\"%dkb\"},\r\n",
				BOX.settings.br_cpu0, BOX.settings.br_cpu1, BOX.sd.mbytes_free, BOX.sd.mbytes_total, esp_get_free_heap_size()/1024
			);
			sd_file_append(writing_file.stream, "\"data\":[\r\n");
		}

		// Add new data to file
		sd_file_append(
			writing_file.stream,
			"{\"ch\":\"%u\",\"ts\":%.3Lf,\"te\":%.3Lf,\"av\":%.2f,\"dt\":[%.2f",
			channel_data.info->name, channel_data.ts.start, channel_data.ts.end, channel_data.av, src[0]
		);
		for(iter = 1; iter < quantity / 2; iter++) // pick a half of FFT output
			sd_file_append(writing_file.stream, ",%.2f", src[iter]);
		sd_file_append(writing_file.stream, "]}");

		// Calculate statistics
		currentsize = sd_file_size_stream(writing_file.stream);
		systemlog("Added, filesize is [%lld] b", currentsize);

		// Check if filesize exceeds limitation
		if( currentsize < SETTINGS_FILESIZE_LIMIT ) {
			// Continue to add
			sd_file_append(writing_file.stream, ",\r\n");
		} else {
			// Add closing tags
			sd_file_append(writing_file.stream, "\r\n]\r\n}\r\n");
			sd_file_close(writing_file.stream);
			// Close file and rename it
			if( sd_file_close(writing_file.stream) ) {
				writing_file.stream = NULL;
				snprintf(buffer, sizeof(buffer), "%s_%lld.json", writing_file.path, (long long) channel_data.ts.end );
				sd_file_rename(writing_file.path, buffer);
				writing_file.path[0] = 0;
				systemlog_success("Finished [%s], total [%u] files", buffer, ++BOX.stats.created);
			} else systemlog_error("Cannot close [%s] !", writing_file.path);
		}
	}
	BOX.xWriteTask = NULL;
	vTaskDelete(NULL);
}

static void SendTask(void* pvParam) {
	static FILE_STRUCT sending_file;// ~ 1024 bytes
	static char bufpath[255];		// 1020 bytes
	static char filename[32];		// 128 bytes
	static bool gotfile = false;
	static bool gotwifi = false;

	while(true) {
		// Find first occurence file by ".json" extension
		gotfile = sd_find_file_by_extension(BOX.settings.measured_dir, ".json", sending_file.path);
		gotwifi = ((xEventGroupGetBits(BOX.system_events) & WIFI_CONNECTED_BIT ) != 0);

		// Search for finished file and check WiFi is connected
		if( gotfile && gotwifi ) {
			systemlog("Starting to send file [%s] ...", sending_file.path);

			// Send that file to backend and rename it's extension if sending is successful
			if( HTTP_SendTextFile(&BOX.dest_server, &sending_file) ) {
				systemlog_success("Sent [%s], total [%u] files", sending_file.path, ++BOX.stats.sent);
				sd_extract_filename(sending_file.path, filename);
				snprintf( bufpath, sizeof(bufpath), "%s/%s", BOX.settings.sent_dir, filename );
				sd_file_rename(sending_file.path, bufpath);
				vTaskDelay(2000 / portTICK_PERIOD_MS);	// left some cpu window
			} else {
				systemlog_warn("Failed to send [%s], retry in [%d] s ...", sending_file.path, HTTP_RETRY_DELAY/1000);
				vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
			}
		} else {
			systemlog_warn(
				"File ready [%s], WiFi ready [%s] - wait [%d] s ...",
				gotfile ? trueword: falseword, gotwifi ? trueword: falseword, HTTP_RETRY_DELAY/1000
			);
			vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
		}
	}
	BOX.xSendTask = NULL;
	vTaskDelete(NULL);
}


// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void* ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(BOX.system_events, WIFI_CONNECTED_BIT);
			systemlog_success("Wi-Fi connected");
			initTimeSystem( &(BOX.system_events) ); // start RTC with SNTP sync
			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			systemlog_warn("Wi-Fi unconnected!");
			esp_wifi_connect();	/* This is a workaround as ESP32 WiFi libs don't currently auto-reassociate. */
	        xEventGroupClearBits(BOX.system_events, WIFI_CONNECTED_BIT);
			break;
		default:
			break;
	}
	return ESP_OK;
}

void initNVS(VIBRABOX_S* box) {
	NVSInit();
	// Obtain device's unique ID (from internal SPI flash or generate the new one)
	// Unique ID is meaningful for network and card writing purposes
	if ( NVSKeyValueRead("serial_number", box->settings.SN, sizeof(box->settings.SN)) != ESP_OK ) {
		// SN string: 4-symbol prefix + 36-symbol pseudo GUID + '\0' = 41 symbols
		snprintf(box->settings.SN, sizeof(box->settings.SN), "esp-%s", StringlibGeneratePseudoGUID());
		NVSKeyValueWrite("serial_number", box->settings.SN);	// write generated serial into flash
	}
	// systemlog("Device serial number is [%s]", box->settings.SN);
}

void initFS(VIBRABOX_S* box) {
	if( sd_init(&box->sd) ) {	// ! MICROSD LIB USES HSPI !
		// Mountpoint root of VFS is "/sdcard/"
		// Create subroot for current device based on it's GUID-made SN
		snprintf(box->settings.device_dir, sizeof(box->settings.device_dir), "%s/%s", SD_BASE_ROOT, box->settings.SN);
		if( !sd_directory_exist(box->settings.device_dir) ) sd_directory_create(box->settings.device_dir);
		// Create sensors directory inside device's subroot
		snprintf(box->settings.measured_dir, sizeof(box->settings.measured_dir), "%s/measured", box->settings.device_dir);
		if( !sd_directory_exist(box->settings.measured_dir) ) sd_directory_create(box->settings.measured_dir);
		// Create sent files directory
		snprintf(box->settings.sent_dir, sizeof(box->settings.sent_dir), "%s/sent", box->settings.device_dir);
		if( !sd_directory_exist(box->settings.sent_dir) ) sd_directory_create(box->settings.sent_dir);

	} else {
		systemlog_error("SD not found!");
	}
}


// Find config file at SD ROOT
void obtainSettings(VIBRABOX_S* box) {
	if( box->sd.mounted ) {
		char buffer[255];	// 4 * 255 bytes
		// If any settings file is present then parse it
		if( (box->settings.config_found = sd_find_file_by_extension(SD_BASE_ROOT, ".cfg", buffer)) == true ) {
			// Common
			sd_get_value_by_key(buffer, "description", box->settings.description);
			// Wi-Fi settings
			sd_get_value_by_key(buffer, "ssid", box->wifi.ssid);
			sd_get_value_by_key(buffer, "pass", box->wifi.pass);
			// HTTP posting settings
			sd_get_value_by_key(buffer, "http_domain", box->dest_server.domain);
			sd_get_value_by_key(buffer, "http_port",   box->dest_server.port);
			sd_get_value_by_key(buffer, "http_route",  box->dest_server.route);
		} else {
			systemlog_error("No config file on SD!");
		}
	} else {
		systemlog_error("No config file - SD is not mounted!");
	}
}


// Start SPI buses and sensors accordingly
// ! USE HSPI ONLY WHEN SD IS NOT BEING USED: MOSI/GPIO_NUM_17, MISO/GPIO_NUM_5, SCLK/GPIO_NUM_16 !
void startSensors(VIBRABOX_S* box) {
	// Start VSPI bus - MOSI is 21, MISO is 22, SCLK is 18
	spi_bus_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);
	// Init first sensor, CS pin is 19
	box->MPUs[0] = mpu_init(VSPI_HOST, GPIO_NUM_19);
	// Init second sensor, CS pin is 23
	// box->MPUs[1] = mpu_init(VSPI_HOST, GPIO_NUM_23);
}

void tellMeAboutYourself(VIBRABOX_S* box) {
	systemlog("Info about that box:");
	systemlog("- Serial Number: [\"%s\"];", box->settings.SN);
	systemlog("- Card installed: [%s];", box->sd.mounted ? trueword : falseword);
	if(box->sd.mounted) systemlog("- Card memory: [%humb / %humb];", box->sd.mbytes_free, box->sd.mbytes_total);
	systemlog("- Config present: [%s];", box->settings.config_found ? trueword : falseword);
	systemlog("- Description: [\"%s\"];", box->settings.description);
	systemlog("- Wi-Fi: [\"%s\"/\"%s\"];", box->wifi.ssid, box->wifi.pass);
	systemlog("- Backend: [\"%s\", \"%s\", \"%s\"];", box->dest_server.domain, box->dest_server.port, box->dest_server.route);
}

void initSystem(VIBRABOX_S* box) {
	// Boot reasons for both cores
	deviceGetResetReason(0, box->settings.br_cpu0);
	deviceGetResetReason(1, box->settings.br_cpu1);
	box->system_events = xEventGroupCreate();
	// Start Non-Volatile Storage stack
	initNVS(box);	// ! Call NVS flash init before TCP/IP stack init - TCP testing needs NVS for some purposes !
	// SD card detection and initialization
	initFS(box);
	// Set device serial number, WiFi credentials etc
	obtainSettings(box);
    // Obtain connected sensors and preinit them if they are present
	startSensors(box);
	// Print info about box
	tellMeAboutYourself(box);
}

void rebootSystem(VIBRABOX_S* box) {
	systemlog_warn("Attempting to reboot a system!");
	sd_uninit(&box->sd); // Uninit the SD card
	deviceRestart();
}

// Create TCP stack and attemp to start wi-fi and connect to AP
void initNetwork(VIBRABOX_S* box) {
	tcpip_adapter_init();
	ESP_ERROR_CHECK(esp_event_loop_init(wifi_event_handler, NULL));
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

	wifi_config_t wifi_config = { .sta = { .ssid = "", .password = "", }, };
	memcpy( wifi_config.sta.ssid, (uint8_t*) box->wifi.ssid, sizeof(wifi_config.sta.ssid) );	// cast char array to uint8_t array
	memcpy( wifi_config.sta.password, (uint8_t*) box->wifi.pass, sizeof(wifi_config.sta.password) );

	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	systemlog_warn("Starting Wi-Fi, SSID [%s] PASS [%s]", wifi_config.sta.ssid, wifi_config.sta.password);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Create FreeRTOS tasks and stack em at system schelduler
void initApp(VIBRABOX_S* box) {
	// Create queues with 1 almost always free place for buffering (while CPU is being overheaded for specific task)
	box->channelQueue = xQueueCreate(2, sizeof(CHANNEL_DATA_S));
	box->writeQueue   = xQueueCreate(2, sizeof(CHANNEL_DATA_S));

	// Counters
	box->stats.created = 0;
	box->stats.deleted = 0;
	box->stats.sent = 0;

	// Init FreeRTOS task variables in backward order
	int kiloWORDsize = 1024 * 1;	// portSTACK_TYPE is uint8_t (1 byte) by default in freertos/portmacro.h

	// Task that are always enabled
	xTaskCreatePinnedToCore(&WatchTask, "WatchTask", 4 * kiloWORDsize, (void *) box, 2, box->xWatchTask, 0 );	// spawn on first core
	xTaskCreatePinnedToCore(&ProcessingTask, "ProcessingTask", 10 * kiloWORDsize, (void *) box, 5, box->xProcessingTask, 1);
	xTaskCreatePinnedToCore(&WriteTask, "WriteTask", 10 * kiloWORDsize, (void *) box, 5, box->xWriteTask, 1);
	xTaskCreatePinnedToCore(&SendTask, "SendTask", 10 * kiloWORDsize, (void *) box, 4, box->xSendTask, 0);
	// xTaskCreatePinnedToCore(&CompressTask, "CompressTask", 64 * kiloWORDsize, NULL, 4, box->xCompressTask, 0);

	// Spawn task for each attached MPU sensor
	char buffer[32];
	for(int iter = 0; iter < COUNT(box->MPUs); iter++) {
		if(box->MPUs[iter] == NULL) continue;	// skip if sensor isn't attached

		// Create new channel meta description
		box->channels_info[iter] = (CHANNEL_INFO_S*) malloc( sizeof(CHANNEL_INFO_S) );
		if(box->channels_info[iter] == NULL) {
			systemlog_error("Cannot allocate memory for [%d] channel meta!", iter);
			break;
		}
		box->channels_info[iter]->name 	= (uint8_t) iter;
		box->channels_info[iter]->dtype = mpu9255_sensor;
		box->channels_info[iter]->mtype = acc_fft_measure;
		box->channels_info[iter]->mode = mode_nonstop;	// working mode
		box->channels_info[iter]->freq = MPU_ACC_FREQ;
		box->channels_info[iter]->window = 1;
		snprintf(box->channels_info[iter]->descr, sizeof(box->channels_info[iter]->descr), "FFT-processed acceleration from MPU9255_%d", iter);

		// Create new channel object
		box->channels[iter] = (CHANNEL_S*) malloc( sizeof(CHANNEL_S) );
		if(box->channels[iter] == NULL) {
			systemlog_error("Cannot allocate memory for [%d] channel object!", iter);
			break;
		}
		box->channels[iter]->data.info = box->channels_info[iter];
		box->channels[iter]->device = box->MPUs[iter];
		box->channels[iter]->pipe = &(box->channelQueue);

		// Spawn a task for channel
		buffer[0] = 0;
		snprintf(buffer, sizeof(buffer), "ChannelTask_%d", iter);
		xTaskCreatePinnedToCore(&ChannelTask, buffer, 4 * kiloWORDsize, (void *) (box->channels[iter]), 8, NULL, 1);	// spawn on second core
	}

}

// Main APP enter point
void app_main() {
	vTaskDelay(1000 / portTICK_PERIOD_MS);

	// Init flash, get device ID, check stats, init SD card
	initSystem(&BOX);
	// Start network stack
	initNetwork(&BOX);
    // Append tasks to system scheduler
	initApp(&BOX);
}
