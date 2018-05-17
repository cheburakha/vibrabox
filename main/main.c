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
				 xNetworkTask;			// task for prepared file sending

	SETTINGS_S 	settings;	// device's SN, description, toggles etc
	STATS_S 	stats;		// statistics since boot
	HTTP_HOST_S dest_server;// backend server's destination info

	MPU_DEVICE_S* MPUs[1];				// attached physical sensors as devices for channels
	CHANNEL_INFO_S* channels_info[1];	// channel's descriptions
	CHANNEL_S* channels[1];				// channel's task objects with data output and meta reference

} VIBRABOX_S;

// Create device's global object
static VIBRABOX_S BOX;


void calculateFFT(float* vReal, float* vImag, size_t fft_count) {
	arduinoFFT_Windowing(vReal, fft_count, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */
	arduinoFFT_Compute(vReal, vImag, fft_count, FFT_FORWARD); 	/* Computed real values FFT */
	arduinoFFT_ComplexToMagnitude(vReal, vImag, fft_count); 	/* Compute magnitudes */
	// Form an appropriate output - take only half of output and absolute it
	for(int iter = 0; iter < fft_count/2; iter++) vReal[iter] = ABS(vReal[iter]);
}

// Form mean value of source data array
float calculateMean(float* data, const size_t count) {
	float mean = data[0];
	for(int iter = 1; iter < count - 1; iter++)
		mean = ((mean + data[iter]) / 2.0);
	return mean;
}

static bool storageLessThanLimit() {
	sd_card_getspace(&BOX.sd);
	return (BOX.sd.mbytes_free <= SETTINGS_FREESPACE_OFFSET);
}

static void deleteBlankFiles() {
	int deleted = 0;
	if( (deleted += sd_files_delete_blanks(BOX.settings.measured_dir)) > 0 ) {
		BOX.stats.deleted += deleted;
		systemlog_warn("Deleted [%u] blank files", deleted);
	}
}

void rebootSystem() {
	systemlog_warn("Attempting to reboot a system!");
	for(int iter = 10; iter > 0; iter--) {
		systemlog_warn("Rebooting in %ds !", iter);
		vTaskDelay(1000 / portTICK_PERIOD_MS);
	}
	sd_uninit(&BOX.sd); // Uninit the SD card
	deviceRestart();
}

static void WatchTask(void* pvParam) {
	// VIBRABOX_S* box = (VIBRABOX_S*) pvParam;
	while(true) {
		// Check if remaining space is not less than offset
		// deleteBlankFiles(box);	// VERY SLOW because of stat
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

		// Call card printing only after checking freespace
		systemlog_info("Files: created [%u], sent [%u], deleted [%u]", BOX.stats.created, BOX.stats.sent, BOX.stats.deleted);
		systemlog_info("Memory: RAM [%d], Card [%humb / %humb]", esp_get_free_heap_size(), BOX.sd.mbytes_free, BOX.sd.mbytes_total);

		vTaskDelay(WATCH_DELAY / portTICK_PERIOD_MS);
	}
	BOX.xWatchTask = NULL;
	vTaskDelete(NULL);
}

// Task that should grab measuring data from sensors
void ChannelTask(void* pvParam) {
	// Inner variables
	int ch = 0;
	if(ch >= COUNT(BOX.channels)) vTaskDelete(NULL);	// task closes itself
	if(BOX.channels[ch] == NULL) vTaskDelete(NULL);	// get channel's object from passed argument

	int frequency = BOX.channels[ch]->data.info->freq;	// meaningful for delays between measures
	int iter = 0;								// ITERATOR
	float* dest = NULL;							// measurements array's pointer
	size_t quantity = 0;						// length of measurements array
	switch(BOX.channels[ch]->data.info->mtype) {
		case acc_fft_measure:
			dest = BOX.channels[ch]->data.measures.accel.array_x;
			quantity = COUNT(BOX.channels[ch]->data.measures.accel.array_x);
			break;
		case acc_measure:
			dest = BOX.channels[ch]->data.measures.accel.array_x;
			quantity = COUNT(BOX.channels[ch]->data.measures.accel.array_x);
			break;
		default: break;
	}
	// Run task all the time
	while(dest != NULL) {
		// Wait for SNTP to obtain time - otherwise timestamps would be taken from two last centuries
		xEventGroupWaitBits(BOX.system_events, SNTP_GAIN_BIT, false, true, portMAX_DELAY);

		// Detect channel mode
		if(BOX.channels[ch]->data.info->mode == mode_stopped) {
			vTaskDelay( 10 * 1000 / portTICK_PERIOD_MS);
			systemlog_warn("Channel [%d] is disabled", BOX.channels[ch]->data.info->name);
		} else if(BOX.channels[ch]->data.info->mode == mode_minuteman) {
			vTaskDelay( 60 * 1000 / portTICK_PERIOD_MS);
		}

		// Measure data for samples and mark timestamps
		BOX.channels[ch]->data.ts.start = whatCurrentMilliTimeIs();
		for(iter = 0; iter < quantity; iter++) {
			mpu_read_data(BOX.MPUs[ch], &dest[iter]);	// TODO: different callbacks
			vTaskDelay( (1000/frequency) / portTICK_PERIOD_MS);	// delay for ms amount
		}
		BOX.channels[ch]->data.ts.end = whatCurrentMilliTimeIs();
		// Send measurement data for processing
		if( !xQueueSend( BOX.channelQueue, &(BOX.channels[ch]->data), 1000 ) ) systemlog_warn("Failed to fill [channelqueue] for 1s!");
	}
	// Finish channel task
	// BOX.channels[ch]->handler = NULL;
	if(BOX.channels[ch]->data.info != NULL) free(BOX.channels[ch]->data.info);
	if(BOX.channels[ch] != NULL) free(BOX.channels[ch]);
	vTaskDelete(NULL);
}

// Task that should compute FFT data from emasurements and send them via network
static void ProcessingTask(void* pvParam) {
	// Inner variables
	static CHANNEL_DATA_S channel_data;
	static WRITE_DATA_S write_data;
	static float* src = NULL;	// source array's pointer
	static bool doFFT = false;
	static int iter = 0,
			   ch = -1,
			   last_ch = -1,
			   window = 0;
	static size_t quantity = 0,
				  collected_quantity = 0,
				  fft_count = 0;
	static float capacitor[1024 * DEFAULT_WINDOW_SECS],
				 vReal[1024 * DEFAULT_WINDOW_SECS],
				 vImag[1024 * DEFAULT_WINDOW_SECS];

	while(true) {
        // Task awaits measures struct data from queue pipe for 5000ms
		if( !xQueueReceive(BOX.channelQueue, &channel_data, 10000) ) {
			systemlog_warn("No data in [channelqueue] for 10s!");
			continue;
		}
		if(channel_data.info == NULL) {
			systemlog_warn("Undefined data!");
			continue;
		}

		src = NULL;
		doFFT = false;
		quantity = 0;

		// Got data - process it
		ch = channel_data.info->name;
		window = channel_data.info->window;
		switch(channel_data.info->mtype) {
			case acc_fft_measure:
				src = channel_data.measures.accel.array_x;
				quantity = COUNT(channel_data.measures.accel.array_x);
				doFFT = true;
				fft_count = (size_t) (quantity * 1.024);
				break;
			case acc_measure:
				src = channel_data.measures.accel.array_x;
				quantity = COUNT(channel_data.measures.accel.array_x);
				break;
			default: break;
		}
		if( src == NULL || quantity == 0 ) continue;

		if(doFFT) {
			// TODO: Deal with diagonal from three axis - now it takes only 'x' dimension on that development stage
			// form_diagonal(acc_buffer[iter].x, acc_buffer[iter].y, acc_buffer[iter].z);
			fft_count = (size_t) (quantity * window * 1.024);// FFT-in count must be a power of two

			// No need in shifting
			if(window == 1) {
				for(iter = 0; iter < fft_count; iter++) {
					vReal[iter] = 0.0;
					vImag[iter] = 0.0;
				}
				memcpy(vReal, src, sizeof(src[0]) * quantity);
				for(iter = quantity; iter < fft_count; iter++) vReal[iter] = vReal[iter-1];	// HACK - fill the rest with last values
				calculateFFT(vReal, vImag, fft_count);
				vReal[0] = vReal[1];	// HACK - equal first to second because of zeroed end in the source array
				memcpy(write_data.values, vReal, sizeof(write_data.values[0]) * (quantity/2));

				write_data.av = calculateMean(write_data.values, quantity/2);
				write_data.ts = channel_data.ts;
				write_data.info = channel_data.info;
				// Send calculated data to writing task
				if(!xQueueSend(BOX.writeQueue, &write_data, 1000)) systemlog_warn("Failed to fill [writequeue] for 1s!");
			}
			// Shift the measures array if window is bigger than 1s
			else if( last_ch == ch && ch != -1 && collected_quantity > 0) {
				// Shift destination array and add new sensor part
				memmove(capacitor + quantity, capacitor, sizeof(capacitor[0]) * (COUNT(capacitor) - quantity));
				memmove(capacitor, src, sizeof(capacitor[0]) * quantity);
				if( collected_quantity >= quantity * (window-1) ) {
					memmove(
						capacitor + collected_quantity + quantity,
						capacitor + collected_quantity + quantity - 1,
						sizeof(capacitor[0]) * (COUNT(capacitor) - collected_quantity - quantity)
					);
					for(iter = 0; iter < COUNT(capacitor); iter++) {
						vReal[iter] = capacitor[iter];
						vImag[iter] = 0.0;
					}
					calculateFFT(vReal, vImag, fft_count);
					vReal[0] = vReal[1];
					memcpy(write_data.values, vReal, sizeof(write_data.values[0]) * (window*quantity/2));
					write_data.av = calculateMean(write_data.values, (window*quantity/2));
					write_data.ts = channel_data.ts;
					write_data.info = channel_data.info;
					if(!xQueueSend(BOX.writeQueue, &write_data, 1000)) systemlog_warn("Failed to fill [writequeue] for 1s!");
				} else {
					collected_quantity += quantity;
				}
			}
			// Fill new array from start
			else {
				for(iter = 0; iter < COUNT(capacitor); iter++) capacitor[iter] = 0.0;
				memmove(capacitor, src, sizeof(capacitor[0]) * quantity);
				last_ch = ch;
				collected_quantity = quantity;
			}
		} else {
			memcpy(write_data.values, src, sizeof(src[0]) * quantity);
			write_data.av = calculateMean(src, quantity);
			if(!xQueueSend(BOX.writeQueue, &write_data, 1000)) systemlog_warn("Failed to fill [writequeue] for 1s!");
		}
	}
	BOX.xProcessingTask = NULL;
	vTaskDelete(NULL);
}


//
static void WriteTask(void* pvParam) {
	// Inner variables
	static WRITE_DATA_S write_data;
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
		if( !xQueueReceive(BOX.writeQueue, &write_data, 10000) ) {
			systemlog_warn("No data in [writequeue] for 10s!");
			continue;
		}

		src = write_data.values;
		quantity = write_data.info->freq * write_data.info->window;

		// Check if file has been already opened - otherwise create a new one
		if( writing_file.stream == NULL ) {
			snprintf(writing_file.path, sizeof(writing_file.path), "%s/%lld", BOX.settings.measured_dir, (long long) write_data.ts.start );
			systemlog("Creating new [%s] ...", writing_file.path);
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
					"\"%d\":{\"type\":\"%s\",\"description\":\"%s\",\"mode\":\"%s\",\"device\":\"%s\",\"freqs\":[0.0",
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
				"},\"boot\":\"%s\",\"sd\":\"%humb/%humb\",\"ram\":\"%dkb\"},\r\n",
				BOX.settings.br_cpu0, BOX.sd.mbytes_free, BOX.sd.mbytes_total, esp_get_free_heap_size()/1024
			);
			sd_file_append(writing_file.stream, "\"data\":[\r\n");
		}

		// Add new data to file
		sd_file_append(
			writing_file.stream,
			"{\"ch\":\"%d\",\"ts\":%.3Lf,\"te\":%.3Lf,\"av\":%.2f,\"dt\":[%.2f",
			write_data.info->name, write_data.ts.start, write_data.ts.end, write_data.av, src[0]
		);

		for(iter = 1; iter < quantity / 2; iter++) // pick a half of FFT output
			sd_file_append(writing_file.stream, ",%.2f", src[iter]);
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
				snprintf(buffer, sizeof(buffer), "%s_%lld.json", writing_file.path, (long long) write_data.ts.end );
				sd_file_rename(writing_file.path, buffer);
				BOX.stats.created++;
				systemlog_success("Finished [%s]", buffer);
			} else systemlog_error("Cannot close [%s] !", writing_file.path);
		}
	}
	BOX.xWriteTask = NULL;
	vTaskDelete(NULL);
}

static void NetworkTask(void* pvParam) {
	static FILE_STRUCT sending_file;// ~ 1024 bytes
	static char bufpath[255],	// 1020 bytes
				filename[32],	// 128 bytes
				response[512];	// 2048 bytes
	static bool gotfile = false,
				gotwifi = false;

	while(true) {
		// Find first occurence file by ".json" extension
		gotfile = sd_find_file_by_extension(BOX.settings.measured_dir, ".json", sending_file.path);
		gotwifi = ((xEventGroupGetBits(BOX.system_events) & WIFI_CONNECTED_BIT ) != 0);

		// Search for finished file and check WiFi is connected
		if( gotfile && gotwifi ) {
			systemlog("Sending [%s] ...", sending_file.path);

			// Send that file to backend and rename it's extension if sending is successful
			if( HTTP_SendTextFile(&BOX.dest_server, &sending_file, response, sizeof(response) ) ) {
				if( strstr(response, "file received") != NULL ) {
					systemlog_success("Sent [%s]", sending_file.path);
					BOX.stats.sent++;
					sd_extract_filename(sending_file.path, filename);
					snprintf( bufpath, sizeof(bufpath), "%s/%s", BOX.settings.sent_dir, filename );
					sd_file_rename(sending_file.path, bufpath);
					vTaskDelay(HTTP_NEXT_DELAY / portTICK_PERIOD_MS);	// left some cpu window
				} else if( strstr(response, "dorestart") != NULL ) {
					systemlog_warn("Sent [%s], but server asked to restart!", sending_file.path);
					BOX.stats.sent++;
					sd_extract_filename(sending_file.path, filename);
					snprintf( bufpath, sizeof(bufpath), "%s/%s", BOX.settings.sent_dir, filename );
					sd_file_rename(sending_file.path, bufpath);
					rebootSystem();
				} else {
					systemlog_warn("Unexpected response:\n%s", response);
					vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
				}
			} else {
				systemlog_warn("Failed to send [%s], retry in [%d] s ...", sending_file.path, HTTP_RETRY_DELAY/1000);
				vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
			}
		} else {
			systemlog_warn(
				"FILE [%s], WIFI [%s], wait [%d] s ...",
				gotfile ? trueword : falseword, gotwifi ? trueword : falseword, HTTP_RETRY_DELAY/1000
			);
			vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
		}
	}
	BOX.xNetworkTask = NULL;
	vTaskDelete(NULL);
}


// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void* ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			systemlog_success("Wi-Fi connected");
			xEventGroupSetBits(BOX.system_events, WIFI_CONNECTED_BIT);
			if( (xEventGroupGetBits(BOX.system_events) & SNTP_PERFORM_BIT) == 0 ) {
				xEventGroupSetBits(BOX.system_events, SNTP_PERFORM_BIT);
				initTimeSystem( &(BOX.system_events) ); // start RTC with SNTP sync
			}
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

void initNVS() {
	NVSInit();
	// Obtain device's unique ID (from internal SPI flash or generate the new one)
	// Unique ID is meaningful for network and card writing purposes
	if ( NVSKeyValueRead("serial_number", BOX.settings.SN, sizeof(BOX.settings.SN)) != ESP_OK ) {
		// SN string: 4-symbol prefix + 36-symbol pseudo GUID + '\0' = 41 symbols
		snprintf(BOX.settings.SN, sizeof(BOX.settings.SN), "esp-%s", StringlibGeneratePseudoGUID());
		NVSKeyValueWrite("serial_number", BOX.settings.SN);	// write generated serial into flash
	}
	// systemlog("Device serial number is [%s]", BOX.settings.SN);
}

void initFS() {
	if( sd_init(&BOX.sd) ) {	// ! MICROSD LIB USES HSPI !
		// Mountpoint root of VFS is "/sdcard/"
		// Create subroot for current device based on it's GUID-made SN
		snprintf(BOX.settings.device_dir, sizeof(BOX.settings.device_dir), "%s/%s", SD_BASE_ROOT, BOX.settings.SN);
		if( !sd_directory_exist(BOX.settings.device_dir) ) sd_directory_create(BOX.settings.device_dir);
		// Create sensors directory inside device's subroot
		snprintf(BOX.settings.measured_dir, sizeof(BOX.settings.measured_dir), "%s/measured", BOX.settings.device_dir);
		if( !sd_directory_exist(BOX.settings.measured_dir) ) sd_directory_create(BOX.settings.measured_dir);
		// Create sent files directory
		snprintf(BOX.settings.sent_dir, sizeof(BOX.settings.sent_dir), "%s/sent", BOX.settings.device_dir);
		if( !sd_directory_exist(BOX.settings.sent_dir) ) sd_directory_create(BOX.settings.sent_dir);

	} else {
		systemlog_error("SD not found!");
	}
}


// Find config file at SD ROOT
void obtainSettings() {
	if( BOX.sd.mounted ) {
		char buffer[255];	// 4 * 255 bytes
		// If any settings file is present then parse it
		if( (BOX.settings.config_found = sd_find_file_by_extension(SD_BASE_ROOT, ".cfg", buffer)) == true ) {
			// Common
			sd_get_value_by_key(buffer, "description", BOX.settings.description);
			// Wi-Fi settings
			sd_get_value_by_key(buffer, "ssid", BOX.wifi.ssid);
			sd_get_value_by_key(buffer, "pass", BOX.wifi.pass);
			// HTTP posting settings
			sd_get_value_by_key(buffer, "http_domain", BOX.dest_server.domain);
			sd_get_value_by_key(buffer, "http_port",   BOX.dest_server.port);
			sd_get_value_by_key(buffer, "http_route",  BOX.dest_server.route);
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
	spi_bus_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);
	// Init first sensor, CS pin is 19
	BOX.MPUs[0] = mpu_init(VSPI_HOST, GPIO_NUM_19);
	// Init second sensor, CS pin is 23
	// box->MPUs[1] = mpu_init(VSPI_HOST, GPIO_NUM_23);
}

void tellMeAboutYourself() {
	systemlog_info("Info about that box:");
	systemlog_info("- Serial Number: [\"%s\"];", BOX.settings.SN);
	systemlog_info("- Card installed: [%s];", BOX.sd.mounted ? trueword : falseword);
	if(BOX.sd.mounted) systemlog_info("- Card memory: [%humb / %humb];", BOX.sd.mbytes_free, BOX.sd.mbytes_total);
	systemlog_info("- Config present: [%s];", BOX.settings.config_found ? trueword : falseword);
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
	BOX.channelQueue = xQueueCreate(2, sizeof(CHANNEL_DATA_S));
	BOX.writeQueue   = xQueueCreate(3, sizeof(WRITE_DATA_S));

	// Counters
	BOX.stats.created = 0;
	BOX.stats.deleted = 0;
	BOX.stats.sent = 0;

	// Init FreeRTOS task variables in backward order
	int kiloWORDsize = 1024 * 1;	// portSTACK_TYPE is uint8_t (1 byte) by default in freertos/portmacro.h

	// Task that are always enabled
	xTaskCreatePinnedToCore(&WatchTask, "WatchTask", 5 * kiloWORDsize, NULL, 2, BOX.xWatchTask, 0 );	// spawn on first core
	xTaskCreatePinnedToCore(&ProcessingTask, "ProcessingTask", 8 * kiloWORDsize, NULL, 5, BOX.xProcessingTask, 1);
	xTaskCreatePinnedToCore(&WriteTask, "WriteTask", 12 * kiloWORDsize, NULL, 5, BOX.xWriteTask, 1);
	xTaskCreatePinnedToCore(&NetworkTask, "NetworkTask", 10 * kiloWORDsize, NULL, 4, BOX.xNetworkTask, 0);
	// xTaskCreatePinnedToCore(&CompressTask, "CompressTask", 64 * kiloWORDsize, (void *) box, 4, BOX.xCompressTask, 0);

	// Spawn task for each attached MPU sensor
	for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
		if(BOX.MPUs[iter] == NULL) continue;	// skip if sensor isn't attached

		// Create new channel meta description
		BOX.channels_info[iter] = (CHANNEL_INFO_S*) malloc( sizeof(CHANNEL_INFO_S) );
		if(BOX.channels_info[iter] == NULL) {
			systemlog_error("Cannot allocate memory for [%d] channel meta!", iter);
			break;
		}
		BOX.channels_info[iter]->name = iter;
		BOX.channels_info[iter]->dtype = mpu9255_sensor;
		BOX.channels_info[iter]->mtype = acc_fft_measure;
		BOX.channels_info[iter]->mode = mode_nonstop;	// working mode
		BOX.channels_info[iter]->freq = MPU_ACC_FREQ;
		BOX.channels_info[iter]->window = DEFAULT_WINDOW_SECS;
		snprintf(BOX.channels_info[iter]->descr, sizeof(BOX.channels_info[iter]->descr), "FFT-processed acceleration from MPU9255_%d", iter);

		// Create new channel object
		BOX.channels[iter] = (CHANNEL_S*) malloc( sizeof(CHANNEL_S) );
		if(BOX.channels[iter] == NULL) {
			systemlog_error("Cannot allocate memory for [%d] channel object!", iter);
			break;
		}
		BOX.channels[iter]->data.info = BOX.channels_info[iter];
	}
	// Spawn a task for channel
	xTaskCreatePinnedToCore(&ChannelTask, "ChannelTask0", 4 * kiloWORDsize, (void *) NULL, 8, NULL, 1);	// spawn on second core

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
