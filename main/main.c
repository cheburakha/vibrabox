// FreeRTOS and ESP-IDF system libs
#include "esp_system.h"
#include "esp_event_loop.h" // ESP_ERROR_CHECK etc
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "freertos/timers.h"
#include "esp_int_wdt.h"
#include "esp_task_wdt.h"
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

#include "sensors_typedefs.h"
#include "sensors_interfaces.h"
#include "sensors_mpu_9255.h"

// Production proof
#define YASHASAYS "LUCSHE BI DELALI NA RASPBERRY"

// C99 key-value style assignment
const char *sensors_typelist[] = {
	[mpu6050_sensor] = "mpu6050",
	[mpu9250_sensor] = "mpu9250",
	[mpu9255_sensor] = "mpu9255",
	[dht11_sensor] = "dht11",
	[dht22_sensor] = "dht22",
	[bmp280_sensor] = "bmp280",
};

const char *measures_typelist[] = {
	[acc_measure] = "acc",
	[acc_fft_measure] = "accfft",
	[temp_measure] = "temp",
	[mag_measure] = "mag",
	[vel_measure] = "vel",
	[light_measure] = "light",
};

const char *modes_list[] = {
	[mode_nonstop] = "nonstop",
	[mode_minuteman] = "minuteman",
	[mode_stopped] = "stopped",
};


// Whole device's common object definition
typedef struct {

	// Hardware components
	SD_S sd;		// attached storage card
	WIFI_S wifi;	// wireless network control
	EventGroupHandle_t system_events;	// wifi connection, sntp gaining, freespace enough etc

	// Scheduler and queue management
	TaskHandle_t xMainTask,		// observer task
				 xChannelsTask,		// channels task
				 xProcessingTask,	// calculations
				 xWriteTask,		// writing into storage
				 xCompressTask,		// compression over saved file
				 xNetworkTask;		// task for prepared file sending

	SETTINGS_S 	settings;		// device's SN, description, toggles etc
	STATS_S 	stats;			// statistics since boot
	HTTP_HOST_S dest_server;	// backend server's destination info

} VIBRABOX_S;


// Global variables
static VIBRABOX_S BOX;						// device's global object
static MPU_DEVICE_S *MPUs[1];				// attached physical sensors
static CHANNEL_INFO_S *channels_info[1];	// channel's descriptions
static QueueHandle_t channelQueue, writeQueue;


void calculateFFT(float *vReal, float *vImag, const size_t fft_count) {
	arduinoFFT_Windowing(vReal, fft_count, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	// Weigh data
	arduinoFFT_Compute(vReal, vImag, fft_count, FFT_FORWARD); 	// Computed real values FFT
	arduinoFFT_ComplexToMagnitude(vReal, vImag, fft_count); 	// Compute magnitudes
}

// Form mean value of source data array
static float calculateMean(float *data, const size_t count) {
	float mean = data[0];
	for(int iter = 1; iter < count; iter++)
		mean = ((mean + data[iter]) / 2.0);
	return mean;
}

static bool storageLessThanLimit() {
	sd_card_getspace(&BOX.sd);
	return (BOX.sd.mbytes_free <= SETTINGS_FREESPACE_OFFSET);
}

// static void deleteBlankFiles() {
// 	int deleted = 0;
// 	if( (deleted += sd_files_delete_blanks(BOX.settings.measured_dir)) > 0 ) {
// 		BOX.stats.deleted += deleted;
// 		systemlog_warn("Deleted [%u] blank files", deleted);
// 	}
// }

/*
 * Macro to check the outputs of TWDT functions and trigger an abort if an
 * incorrect code is returned.
 */
#define CHECK_ERROR_CODE(returned, expected) ({	\
	if(returned != expected){					\
		systemlog_error("TWDT ERROR");			\
		abort();								\
	}											\
})

void rebootSystem() {
	systemlog_warn("Attempting to reboot a system!");
	for(int iter = 10; iter > 0; iter--) {
		systemlog_warn("Rebooting in %ds !", iter);
		vTaskDelay(1000 / portTICK_PERIOD_MS);
	}
	sd_uninit(&BOX.sd); // Uninit the SD card
	deviceRestart();
}

void TaskFinish(TaskHandle_t *xHandle) {
	*xHandle = NULL;
	vTaskDelete(NULL);	// task closes itself
}

static void MainTask(void *pvParam) {
	// VIBRABOX_S *box = (VIBRABOX_S *) pvParam;

	CHECK_ERROR_CODE(esp_task_wdt_add(NULL), ESP_OK);	// subscribe this task to TWDT
	CHECK_ERROR_CODE(esp_task_wdt_status(NULL), ESP_OK);// then check if it is subscribed

	while(true) {
		CHECK_ERROR_CODE(esp_task_wdt_reset(), ESP_OK);	// reset the task watchdog

		// Check if remaining space is not less than offset
		// deleteBlankFiles();	// VERY SLOW because of stat
		if( storageLessThanLimit() ) {
			// Insufficient storage amount - clearing
			xEventGroupClearBits(BOX.system_events, SPACE_ENOUGH_BIT);
			systemlog_warn("Free space [%hu], limit [%d], clearing ...", BOX.sd.mbytes_free, SETTINGS_FREESPACE_OFFSET);

			// Clear files that already sent
			BOX.stats.deleted += sd_directory_clear(BOX.settings.sent_dir);
			// If there is still not enough space then attempt to clear finished but not sent files
			if( storageLessThanLimit() ) BOX.stats.deleted += sd_directory_clear(BOX.settings.measured_dir);

			systemlog_warn("Total cleared files: [%u]", BOX.stats.deleted);
		}
		if( (xEventGroupGetBits(BOX.system_events) & SPACE_ENOUGH_BIT) == 0 ) xEventGroupSetBits(BOX.system_events, SPACE_ENOUGH_BIT);

		if(BOX.stats.unsuccessful > HTTP_UNSUCCESSFUL_LIMIT) {
			systemlog_warn("Device might be misconnected - restarting ...");
			rebootSystem();
		}

		// Call card printing only after checking freespace
		systemlog_info("Files: created [%u], sent [%u], deleted [%u]", BOX.stats.created, BOX.stats.sent, BOX.stats.deleted);
		systemlog_info("Memory: RAM [%d], Card [%humb / %humb]", esp_get_free_heap_size(), BOX.sd.mbytes_free, BOX.sd.mbytes_total);

		vTaskDelay(WATCH_DELAY / portTICK_PERIOD_MS);
	}
	TaskFinish( &BOX.xMainTask );
}

// Task that should grab measuring data from sensors
void ChannelsTask(void *pvParam) {
	// Inner variables
	static CHANNEL_DATA_S cdata_out;
	static int name = 0, iter = 0;
	int frequency = channels_info[name]->freq;	// meaningful for delays between measures
	cdata_out.header.name = name;

	switch(channels_info[name]->mtype) {
		case acc_fft_measure:
			break;
		default: break;
	}

	// Wait for SNTP to obtain time - otherwise timestamps would be taken from two last centuries
	xEventGroupWaitBits(BOX.system_events, SNTP_GAIN_BIT, false, true, portMAX_DELAY);

	// Subscribe this task to TWDT, then check if it is subscribed
	CHECK_ERROR_CODE(esp_task_wdt_add(NULL), ESP_OK);
	CHECK_ERROR_CODE(esp_task_wdt_status(NULL), ESP_OK);

	// Run task all the time
	while(channels_info[name] != NULL) {
		CHECK_ERROR_CODE(esp_task_wdt_reset(), ESP_OK);	// reset the task watchdog

		// Detect channel mode
		if(channels_info[name]->mode == mode_stopped) {
			vTaskDelay( 10 * 1000 / portTICK_PERIOD_MS);
			systemlog_warn("Channel [%u] is disabled", name);
		} else if(channels_info[name]->mode == mode_minuteman) {
			vTaskDelay( 60 * 1000 / portTICK_PERIOD_MS);
		}

		// Measure data for samples and mark timestamps
		cdata_out.header.ts.start = CurrentMSTime();
		for(iter = 0; iter < COUNT(cdata_out.values)/2; iter++) {
			mpu_read_data(MPUs[name]);
			cdata_out.values[2*iter]   = MPUs[name]->rx_data[2];
			cdata_out.values[2*iter+1] = MPUs[name]->rx_data[3];
			vTaskDelay( (1000/frequency) / portTICK_PERIOD_MS);	// delay for ms amount
		}
		cdata_out.header.ts.end = CurrentMSTime();
		// Send measurement data for processing
		if( !xQueueSend( channelQueue, &cdata_out, 1000 ) ) systemlog_warn("Failed to fill [channelqueue] for 1s!");
	}
	// Finish channel task
	BOX.xChannelsTask = NULL;
	if(channels_info[name] != NULL) free(channels_info[name]);
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via network
static void ProcessingTask(void *pvParam) {
	// Inner variables
	static CHANNEL_DATA_S cdata_in;
	static WRITE_DATA_S wdata_out;
	static bool doFFT = false;
	static int iter = 0;
	static size_t collected = 0;

	static float vReal[DEFAULT_WINDOW_SECS * 1024];
	static float vImag[DEFAULT_WINDOW_SECS * 1024];
	static uint8_t capacitor[DEFAULT_WINDOW_SECS*2*1000];

	xEventGroupWaitBits(BOX.system_events, SNTP_GAIN_BIT, false, true, portMAX_DELAY);

	// Subscribe this task to TWDT, then check if it is subscribed
	CHECK_ERROR_CODE(esp_task_wdt_add(NULL), ESP_OK);
	CHECK_ERROR_CODE(esp_task_wdt_status(NULL), ESP_OK);

	while(true) {
		CHECK_ERROR_CODE(esp_task_wdt_reset(), ESP_OK);	// reset the task watchdog

		// Task awaits measures struct data from queue pipe for 5000ms
		if( !xQueueReceive(channelQueue, &cdata_in, 10000) ) {
			systemlog_warn("No data in [channelqueue] for 10s!");
			continue;
		}

		// Got data - process it
		doFFT = false;
		switch(channels_info[cdata_in.header.name]->mtype) {
			case acc_fft_measure:
				doFFT = true;
				break;
			default: break;
		}

		wdata_out.header = cdata_in.header;
		if(doFFT) {
			// TODO: Deal with diagonal from three axis - now it takes only 'x' dimension on that development stage
			// form_diagonal(acc_buffer[iter].x, acc_buffer[iter].y, acc_buffer[iter].z);

			memmove(capacitor + COUNT(cdata_in.values), capacitor, sizeof(capacitor[0]) * (COUNT(capacitor) - COUNT(cdata_in.values)));
			memcpy(capacitor, cdata_in.values, sizeof(cdata_in.values));

			if(collected >= (DEFAULT_WINDOW_SECS-1) * COUNT(wdata_out.values) ) {
				// Clear arrays and fill from capacitor
				for(iter = 0; iter < COUNT(capacitor)/2; iter++) {
					vImag[iter] = 0;
					vReal[iter] = ((float) ( (capacitor[2*iter] << 8) | capacitor[2*iter+1] ) / MPUs[cdata_in.header.name]->acc_scale);
					// HACK - byteshift raw mpu data right into a float
				}
				for(iter = COUNT(capacitor)/2; iter < COUNT(vReal); iter++) {
					vImag[iter] = 0;
					vReal[iter] = vReal[iter-1];						// HACK - fill the rest of FFT array with last values recursively
				}
				calculateFFT(vReal, vImag, COUNT(vReal));
				vReal[0] = vReal[1];									// HACK - ignore first value because of zeroed end in source array
				for(iter = 0; iter < COUNT(wdata_out.values); iter++)	// HACK - form an appropriate output - take only half of output and absolute it
					wdata_out.values[iter] = ABS(vReal[iter]);

				wdata_out.av = calculateMean(wdata_out.values, COUNT(wdata_out.values));

				// Send calculated data to writing task
				if(!xQueueSend(writeQueue, &wdata_out, 1000)) systemlog_warn("Failed to put into [writequeue] for 1s!");
			}
			else collected += COUNT(wdata_out.values);
		}

	}
	BOX.xProcessingTask = NULL;
	vTaskDelete(NULL);
}


//
static void WriteTask(void *pvParam) {
	// Inner variables
	static WRITE_DATA_S wdata_in;
	static FILE_OBJ_S writing_file;// ~ 1024 bytes
	static char buffer[SD_MAXPATH];		// 1020 bytes
	static int64_t currentsize = 0;		// 8 bytes - opened file's size
	static int window = 0, frequency = 0;
	static int iter = 0, outer = 0;

	// Subscribe this task to TWDT, then check if it is subscribed
	CHECK_ERROR_CODE(esp_task_wdt_add(NULL), ESP_OK);
	CHECK_ERROR_CODE(esp_task_wdt_status(NULL), ESP_OK);

	// Check SD card presence exlicitly
	while(BOX.sd.mounted) {
		CHECK_ERROR_CODE(esp_task_wdt_reset(), ESP_OK);	// reset the task watchdog

		// Perform only if enough memory amount remains and time has synced
		xEventGroupWaitBits(BOX.system_events, SNTP_GAIN_BIT | SPACE_ENOUGH_BIT, false, true, portMAX_DELAY);

		// Task awaits measures struct data from queue pipe for 5000ms
		// wdata_in = (CHANNEL_DATA_S) {0};	// clear data substruct
		if( !xQueueReceive(writeQueue, &wdata_in, 10000) ) {
			systemlog_warn("No data in [writequeue] for 10s!");
			continue;
		}

		// Check if file has been already opened - otherwise create a new one
		if( writing_file.stream == NULL ) {
			snprintf(writing_file.path, sizeof(writing_file.path), "%s/%lld", BOX.settings.measured_dir, (long long) wdata_in.header.ts.start );
			systemlog("Creating new [%s] ...", sd_extract_filename(writing_file.path));
			if( (writing_file.stream = sd_file_open(writing_file.path, "a")) == NULL ) {// open file with append mode
				systemlog_error("Couldn't open [%s] !", writing_file.path);
				vTaskDelay(200 / portTICK_PERIOD_MS);
				continue;
			}

			// Add device's meta to a new file
			sd_file_append(writing_file.stream, "{\r\n\"meta\":{\"id\":\"%s\",\"description\":\"%s\",\"channels\":{", BOX.settings.SN, BOX.settings.description);
			for(outer = 0; outer < COUNT(channels_info); outer++) {
				if(channels_info[outer] == NULL) continue;
				if(outer > 0) { if(channels_info[outer-1] != NULL) sd_file_append(writing_file.stream, ","); }

				sd_file_append(
					writing_file.stream,
					"\"%u\":{\"type\":\"%s\",\"description\":\"%s\",\"mode\":\"%s\",\"device\":\"%s\",\"freqs\":[0",
					outer, measures_typelist[channels_info[outer]->mtype],
					channels_info[outer]->descr,
					modes_list[channels_info[outer]->mode],
					sensors_typelist[channels_info[outer]->dtype]
				);
				frequency = channels_info[outer]->freq;
				window = channels_info[outer]->window;
				for(iter = 1; iter < frequency * window; iter++) {
					if(iter%2 == 0) sd_file_append(writing_file.stream, ",%.2f", ((float) iter/2.0) / ((float) window) );
				}
				sd_file_append(writing_file.stream, "]}");
			}
			sd_file_append(
				writing_file.stream,
				"},\"br0\":\"%s\",\"sd\":\"%humb/%humb\",\"ram\":\"%dkb\"},\r\n",
				BOX.settings.br_cpu0, BOX.sd.mbytes_free, BOX.sd.mbytes_total, esp_get_free_heap_size()/1024
			);
			sd_file_append(writing_file.stream, "\"data\":[\r\n");
		}

		// Add new data to file
		// Common part
		sd_file_append(writing_file.stream, "{\"ch\":\"%d\",\"te\":%.3Lf,\"av\":%.1f,", wdata_in.header.name, wdata_in.header.ts.end, wdata_in.av);
		// Data part
		sd_file_append(writing_file.stream, "\"dt\":[%.1f", wdata_in.values[0]);
		for(iter = 1; iter < COUNT(wdata_in.values); iter++) // pick a half of FFT output
			sd_file_append(writing_file.stream, ",%.1f", wdata_in.values[iter]);
		sd_file_append(writing_file.stream, "]}");

		// Calculate statistics
		currentsize = sd_file_size_stream(writing_file.stream);
		systemlog("Added, size [%lld] kb", currentsize/1024);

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
				snprintf(buffer, sizeof(buffer), "%s_%lld.json", writing_file.path, (long long) wdata_in.header.ts.end);
				sd_file_rename(writing_file.path, buffer);
				BOX.stats.created++;
				systemlog_success("Finished [%s]", sd_extract_filename(buffer));
			} else systemlog_error("Cannot close [%s] !", writing_file.path);
		}
	}
	BOX.xWriteTask = NULL;
	vTaskDelete(NULL);
}

// Move sent file to other directory and update metrics
static bool moveFileToSent(FILE_OBJ_S *file, char *filename) {
	static char bufpath[SD_MAXPATH];	// 1020 bytes
	static bool renamed = false;

	systemlog_success("Sent [%s]", filename);
	BOX.stats.sent++;

	snprintf(bufpath, sizeof(bufpath), "%s/%s", BOX.settings.sent_dir, filename);
	renamed = sd_file_rename(file->path, bufpath);
	file->path[0] = '\0';

	return renamed;
}

static void NetworkTask(void *pvParam) {
	static FILE_OBJ_S sending_file = (FILE_OBJ_S) {0};	// ~ 1024 bytes
	static char response[512];	// 2048 bytes
	static char *fn = NULL;		// filename

	while(true) {
		// Attemp to send only if network connection is present
		xEventGroupWaitBits(BOX.system_events, WIFI_CONNECTED_BIT, false, true, portMAX_DELAY);

		// Check if we already found some file but failed to send it
		if( sending_file.path[0] == '\0' )	// if not then find the first finished file
			sd_find_file_by_extension(BOX.settings.measured_dir, ".json", sending_file.path);
		// Attemp to send file - new one or already found
		if( sending_file.path[0] != '\0' ) {
			fn = sd_extract_filename(sending_file.path);
			systemlog("Sending [%s] ...", fn);

			// Send that file to backend and rename it's extension if sending is successful
			if( HTTP_SendTextFile(&BOX.dest_server, &sending_file, response, sizeof(response) ) ) {
				BOX.stats.unsuccessful = 0;
				if( strstr(response, RESPONSE_RECEIVED) != NULL ) {			// file received
					moveFileToSent(&sending_file, fn);						// move file to sent dir
					vTaskDelay(HTTP_NEXT_DELAY / portTICK_PERIOD_MS);		// left some cpu window
				} else if( strstr(response, RESPONSE_RESTART) != NULL ) {	// order to restart
					moveFileToSent(&sending_file, fn);
					systemlog_warn("Server asked to restart!");
					rebootSystem();
				} else {	// default, no confirmation
					systemlog_warn("Unexpected response:\n%s", response);
					vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
				}
			} else {
				BOX.stats.unsuccessful++;
				systemlog_warn("Failed to send [%s], attemps [%u/%d], wait [%d] s ...", fn, BOX.stats.unsuccessful, HTTP_UNSUCCESSFUL_LIMIT, HTTP_RETRY_DELAY/1000);
				vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
			}
		} else {
			systemlog_warn("Nothing to send - wait [%d] s ...", HTTP_RETRY_DELAY/1000);
			vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
		}
	}
	BOX.xNetworkTask = NULL;
	vTaskDelete(NULL);
}


// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void *ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			systemlog_success("Wi-Fi connected");
			xEventGroupSetBits(BOX.system_events, WIFI_CONNECTED_BIT);
			initTimeSystem( &(BOX.system_events) ); // start RTC with SNTP sync
			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			systemlog_warn("Wi-Fi unconnected!");
			esp_wifi_connect();	// Workaround as ESP32 WiFi libs don't currently auto-reassociate
			xEventGroupClearBits(BOX.system_events, WIFI_CONNECTED_BIT);
			break;
		default:
			break;
	}
	return ESP_OK;
}

void initNVS() {
	NVSInit();
	// Obtain device's unique ID (from internal SPI flash or generate the new one)
	// Unique ID is meaningful for network and card writing purposes
	if ( NVSKeyValueRead("serial_number", BOX.settings.SN, sizeof(BOX.settings.SN)) != ESP_OK ) {
		// SN string: 4-symbol prefix + 36-symbol pseudo GUID + '\0' = 41 symbols
		snprintf(BOX.settings.SN, sizeof(BOX.settings.SN), "esp-%s", Strings_GeneratePseudoGUID());
		NVSKeyValueWrite("serial_number", BOX.settings.SN);	// write generated serial into flash
	}
}

void initFS() {
	if( sd_init(&BOX.sd) ) {	// ! MICROSD LIB USES HSPI !
		// Mountpoint root of VFS is "/sdcard/"
		// Create subroot for current device based on it's GUID-made SN
		snprintf(BOX.settings.device_dir, sizeof(BOX.settings.device_dir), "%s/%s", SD_BASE_ROOT, BOX.settings.SN);
		if( !sd_directory_exist(BOX.settings.device_dir) ) sd_directory_create(BOX.settings.device_dir);
		// Create sensors directory inside device's subroot
		snprintf(BOX.settings.measured_dir, sizeof(BOX.settings.measured_dir), "%s/%s", BOX.settings.device_dir, SD_MEASURED_DIRNAME);
		if( !sd_directory_exist(BOX.settings.measured_dir) ) sd_directory_create(BOX.settings.measured_dir);
		// Create sent files directory
		snprintf(BOX.settings.sent_dir, sizeof(BOX.settings.sent_dir), "%s/%s", BOX.settings.device_dir, SD_SENT_DIRNAME);
		if( !sd_directory_exist(BOX.settings.sent_dir) ) sd_directory_create(BOX.settings.sent_dir);
	} else {
		systemlog_error("SD not found!");
	}
}


// Find config file at SD ROOT
void obtainSettings() {
	if( BOX.sd.mounted ) {
		char fnbuffer[SD_MAXPATH];	// filename
		// If any settings file is present then parse it
		if( (BOX.settings.config_isfound = sd_find_file_by_extension(SD_BASE_ROOT, ".cfg", fnbuffer)) == true ) {
			// Common
			char buffer[32];
			sd_get_value_by_key(fnbuffer, "description", BOX.settings.description);
			if( sd_get_value_by_key(fnbuffer, "sd_offset", buffer) ) {
				BOX.settings.sd_offset = Strings_ToInt(buffer);
			}
			// Wi-Fi settings
			sd_get_value_by_key(fnbuffer, "ssid", BOX.wifi.ssid);
			sd_get_value_by_key(fnbuffer, "pass", BOX.wifi.pass);
			// HTTP posting settings
			sd_get_value_by_key(fnbuffer, "http_domain", BOX.dest_server.domain);
			sd_get_value_by_key(fnbuffer, "http_port",   BOX.dest_server.port);
			sd_get_value_by_key(fnbuffer, "http_route",  BOX.dest_server.route);
		} else {
			systemlog_error("No config file on SD!");
		}
	} else {
		systemlog_error("No config file - SD is not mounted!");
	}
}


// Start SPI buses and sensors accordingly
// ! USE HSPI ONLY WHEN SD IS NOT BEING USED: MOSI/GPIO_NUM_17, MISO/GPIO_NUM_5, SCLK/GPIO_NUM_16 !
void startSensors() {
	// Start VSPI bus - MOSI is 21, MISO is 22, SCLK is 18
	// spi_bus_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);

	// Init first sensor, CS pin is 19
	if( (MPUs[0] = mpu_init(VSPI_HOST, GPIO_NUM_19)) != NULL ) {
		// Create new channel meta description
		if( (channels_info[0] = (CHANNEL_INFO_S*) heap_caps_malloc(sizeof(CHANNEL_INFO_S), MALLOC_CAP_8BIT)) == NULL ) {
			systemlog_error("Cannot allocate memory for [%d] channel meta!", 0);
			return;
		}
		channels_info[0]->dtype  =  mpu9255_sensor;
		channels_info[0]->mtype  =  acc_fft_measure;
		channels_info[0]->mode 	 =  mode_nonstop;	// working mode
		channels_info[0]->freq 	 =  MPU_ACC_FREQ;
		channels_info[0]->window =  DEFAULT_WINDOW_SECS;
		snprintf(channels_info[0]->descr, sizeof(channels_info[0]->descr), "FFT-processed acceleration from MPU9255_%d", 0);
	}
	// Init second sensor, CS pin is 23
	// MPUs[1] = mpu_init(VSPI_HOST, GPIO_NUM_23);
}

void tellMeAboutYourself() {
	systemlog_info("Info about that box:");
	systemlog_info("- Serial Number: [\"%s\"];", BOX.settings.SN);
	if(BOX.sd.mounted) {
		systemlog_info("- Card installed, memory: [%humb / %humb];", BOX.sd.mbytes_free, BOX.sd.mbytes_total);
	} else {
		systemlog_info("- Card not installed;");
	}
	systemlog_info("- Config present: [%s];", BOX.settings.config_isfound ? TRUEWORD : FALSEWORD);
	systemlog_info("- Description: [\"%s\"];", BOX.settings.description);
	systemlog_info("- Wi-Fi: [\"%s\"/\"%s\"];", BOX.wifi.ssid, BOX.wifi.pass);
	systemlog_info("- Backend: [\"%s\", \"%s\", \"%s\"];", BOX.dest_server.domain, BOX.dest_server.port, BOX.dest_server.route);
	systemlog_info("- RAM: [%d].", esp_get_free_heap_size());
}

void initSystem() {
	// Boot reasons for both cores
	deviceGetResetReason(0, BOX.settings.br_cpu0);
	deviceGetResetReason(1, BOX.settings.br_cpu1);
	BOX.system_events = xEventGroupCreate();
	// Start Non-Volatile Storage stack
	initNVS();	// ! Call NVS flash init before TCP/IP stack init - TCP testing needs NVS for some purposes !
	// SD card detection and initialization
	initFS();
	// Set device serial number, WiFi credentials etc
	obtainSettings();
	// Obtain connected sensors and preinit them if they are present
	startSensors();
	// Print info about box
	tellMeAboutYourself();
}

// Create TCP stack and attemp to start wi-fi and connect to AP
void initNetwork() {
	tcpip_adapter_init();
	ESP_ERROR_CHECK(esp_event_loop_init(wifi_event_handler, NULL));
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

	wifi_config_t wifi_config = { .sta = { .ssid = "", .password = "", }, };
	memcpy( wifi_config.sta.ssid, (uint8_t*) BOX.wifi.ssid, sizeof(wifi_config.sta.ssid) );	// cast char array to uint8_t array
	memcpy( wifi_config.sta.password, (uint8_t*) BOX.wifi.pass, sizeof(wifi_config.sta.password) );

	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	systemlog_warn("Starting Wi-Fi, SSID [%s] PASS [%s]", wifi_config.sta.ssid, wifi_config.sta.password);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Create FreeRTOS tasks and stack em at system schelduler
void initApp() {
	// Create queues with almost always free place for buffering (while CPU is being overheaded for specific task)
	channelQueue = xQueueCreate(2, sizeof(CHANNEL_DATA_S));
	writeQueue   = xQueueCreate(4, sizeof(WRITE_DATA_S));

	// Counters
	BOX.stats.created = 0;
	BOX.stats.deleted = 0;
	BOX.stats.sent = 0;

	// Initialize or reinitialize TWDT
	systemlog("Initialize Interrupt and Task Watchdogs");
	esp_int_wdt_init();
	CHECK_ERROR_CODE(esp_task_wdt_init(WATCH_TWDT_TO, true), ESP_OK);
	// Subscribe Idle Tasks to TWDT if they were not subscribed at startup
	#ifndef CONFIG_TASK_WDT_CHECK_IDLE_TASK_CPU0
		esp_task_wdt_add(xTaskGetIdleTaskHandleForCPU(0));
	#endif
	#ifndef CONFIG_TASK_WDT_CHECK_IDLE_TASK_CPU1
		esp_task_wdt_add(xTaskGetIdleTaskHandleForCPU(1));
	#endif

	// Init FreeRTOS task variables in backward order
	size_t kiloWORD = 1024 * 1;	// portSTACK_TYPE is uint8_t (1 byte) by default in freertos/portmacro.h

	// Task that are always enabled, 0 - spawn on first core, 1 - second
	if(pdPASS != xTaskCreatePinnedToCore(&MainTask, "MainTask", 5 * kiloWORD, NULL, 2, BOX.xMainTask, 0)) systemlog_error("Cannot start Watch !");
	if(pdPASS != xTaskCreatePinnedToCore(&ChannelsTask, "ChannelsTask", 4 * kiloWORD, (void *) NULL, 8, BOX.xChannelsTask, 1)) systemlog_error("Cannot start Channel !");
	if(pdPASS != xTaskCreatePinnedToCore(&ProcessingTask, "ProcessingTask", 8 * kiloWORD, NULL, 6, BOX.xProcessingTask, 1)) systemlog_error("Cannot start Proccessing !");
	if(pdPASS != xTaskCreatePinnedToCore(&WriteTask, "WriteTask", 12 * kiloWORD, NULL, 6, BOX.xWriteTask, 1)) systemlog_error("Cannot start Write !");
	if(pdPASS != xTaskCreatePinnedToCore(&NetworkTask, "NetworkTask", 8 * kiloWORD, NULL, 4, BOX.xNetworkTask, 0)) systemlog_error("Cannot start Network !");
	// xTaskCreatePinnedToCore(&CompressTask, "CompressTask", 64 * kiloWORDsize, (void *) box, 4, BOX.xCompressTask, 0);
}

// Main APP enter point
void app_main() {
	vTaskDelay(1000 / portTICK_PERIOD_MS);

	// Init flash, get device ID, check stats, init SD card
	initSystem();
	// Start network stack
	initNetwork();
	// Append tasks to system scheduler
	initApp();
}
