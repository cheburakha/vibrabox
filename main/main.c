// FreeRTOS and ESP-IDF system libs
#include "esp_system.h"
#include "esp_event_loop.h" // ESP_ERROR_CHECK etc
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"

// Application components
#include "helper.h"
#include "settings.h"

#include "timelib.h"		// UNIX real-time component with SNTP and timezones
#include "nvs_kv.h"			// Non-Volatile Storage wrapper  for key-value handling
#include "microsd.h"		// micro SD library wrapper over virtual file system
#include "extended_math.h"	// math macros
#include "arduinoFFT.h"
#include "http.h"
#include "zlib.h"

#include "sensors_typedefs.h"
#include "sensors_interfaces.h"
#include "sensors_mpu_9255.h"


// Production proof
#define YASHASAYS "LUCSHE BI DELALI NA RASPBERRY"

// C99 key-value style assignment
const char* sensors_typelist[] = { [mpu6050_sensor] = "mpu6050", [mpu9250_sensor] = "mpu9250", [mpu9255_sensor] = "mpu9255", [dht11_sensor] = "dht11", [dht22_sensor] = "dht22", [bmp280_sensor] = "bmp280", };
const char* measures_typelist[] = { [acc_measure] = "acc", [acc_fft_measure] = "accfft", [temp_measure] = "temp", [mag_measure] = "mag", [vel_measure] = "vel", [light_measure] = "light", };

// Whole device's common object definition
typedef struct {
	// Device's SN, WIFI SSID/PASS, description etc
	SETTINGS_STRUCT settings;
	// FreeRTOS tasks and queue management
	QueueHandle_t measuresQueue,
				  packetQueue;
	TaskHandle_t xSensorTask,		// task for measurements
				 xProcessingTask,	// task for calculations
				 xSDTask,			// task for writing into storage
				 xZIPTask,			// task for zip compression over saved file
				 xHTTPTask;			// task for prepared file sending
	// Connection handlers
	EventGroupHandle_t wifi_event_group,	// Wi-Fi stack handling
					   sntp_event_group;	// SNTP time getting
	// Backend send HTTP server's object
	HTTP_HOST_STRUCT send_server;
	// Attached sensors devices
	MPU_DEVICE_STRUCT* MPUs[2];	// up to two MPU sensors for now
} VIBRABOX_STRUCT;

// Create device's global object
static VIBRABOX_STRUCT BOX;


void calculateFFT(float* src_vReal, const size_t src_count) {
	static float vImag[1024];

	// Imaginary part must be zeroed in case of looping to avoid wrong calculations and overflows
	memset(vImag, 0.0, sizeof vImag);

	arduinoFFT_Windowing(src_vReal, src_count, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */
	arduinoFFT_Compute(src_vReal, vImag, src_count, FFT_FORWARD); 	/* Computed real values FFT */
	arduinoFFT_ComplexToMagnitude(src_vReal, vImag, src_count); 	/* Compute magnitudes */

	// HACK because of zeroed end in source array
	src_vReal[0] = src_vReal[src_count];
	// Form an appropriate output - take absolute values
	for(int iter = 0; iter < src_count; iter++) src_vReal[iter] = ABS(src_vReal[iter]);
}

// Form mean value of source data array
float calculateMean(float* data, const size_t count) {
	float mean = data[0];
	for(int iter = 1; iter < count - 1; iter++)
		mean = ((mean + data[iter]) / 2.0);
	return mean;
}

// Task that should grab measuring data from sensors
void SensorTask(void* pvParam) {
	static SENSORS_DATA_STRUCT sensors_data;
    // total must be allocated DOHUA for that task

	// Run task all the time
	while(true) {

		// Measure sensors data for 1000 samples (~1 second total) and mark timestamps
		memset(&sensors_data, 0, sizeof(sensors_data));	// clear sensors data struct
		sensors_data.stamps.start = whatCurrentMilliTimeIs();
		for(int outer = 0; outer < MPU_ACC_FREQ; outer++) {
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++ ) {
				// If MPU is attached then ask for data
				if( BOX.MPUs[iter] != NULL ) mpu_read_data( BOX.MPUs[iter], sensors_data.mpu[iter].accel.x_array );
			}
			vTaskDelay(1 / portTICK_PERIOD_MS); // delay for 1ms
		}
		sensors_data.stamps.end = whatCurrentMilliTimeIs();

        // Send measurement data for processing
		if(!xQueueSend(BOX.measuresQueue, &sensors_data, 1000)) systemlog_warn("Failed to insert data into [measuresqueue] for 1s!");
	}
	// Finish task
	BOX.xSensorTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}

// Task that should compute FFT data from emasurements and send them via network
static void ProcessingTask(void* pvParam) {
	static SENSORS_DATA_STRUCT sensors_data;
	static PACKET_STRUCT packet_out;
	static float* src_array = NULL;
	static size_t quantity = 0;

    // total must be allocated 21kb+ for that task
	while(true) {
        // Task awaits measures struct data from queue pipe for 5000ms
		if(xQueueReceive(BOX.measuresQueue, &sensors_data, 5000)) {

			// Parse data from various sensors
			// Parse MPU data
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter] == NULL) continue;

				// TODO: Shift the measures array first
				// TODO: Deal with diagonal from three axis - now it takes only 'x' dimension on that development stage
				// form_diagonal(acc_buffer[iter].x, acc_buffer[iter].y, acc_buffer[iter].z);

				// clear output data struct
				memset(&packet_out, 0, sizeof(packet_out));

				// Common variables of packet
				packet_out.stamps = sensors_data.stamps;
				packet_out.sensor_type = mpu9255_sensor;
				packet_out.index = iter;
				packet_out.measure_type = acc_fft_measure;
				packet_out.freq = MPU_ACC_FREQ;

				// Data part
				memcpy(
					packet_out.data.accel.x_array,
					sensors_data.mpu[iter].accel.x_array,
					sizeof(packet_out.data.accel.x_array)
				);
				src_array = packet_out.data.accel.x_array;
				quantity  = COUNT(packet_out.data.accel.x_array);
				calculateFFT(src_array, 1024);
				packet_out.average = calculateMean(src_array, quantity);

				// Send calculated data to writing task
				if(!xQueueSend(BOX.packetQueue, &packet_out, 1000)) systemlog_warn("Failed to insert data into [packet] queue for 1000 seconds!");
			}
		} else systemlog_warn("No data in [measuresqueue] for 5s!");
	}
	BOX.xProcessingTask = NULL;
	vTaskDelete(NULL);
}

static void SDTask(void* pvParam) {
	static PACKET_STRUCT packet_in;	// ~ 4348+ bytes
	static FILE_STRUCT writing_file;// ~ 1024 bytes
	static char bufpath[255];		// ~ 1020 bytes

	static int64_t current_filesize = 0;	// 8 bytes
	BOX.settings.files_created_count = 0;
	BOX.settings.files_deleted_count = 0;
	static int loopsafe = 10;	// loop safety
	// total must be allocated DOHUA for that task

	// Check SD card presence exlicitly
	if( sd_card_is_mounted() ) {

		while (true) {
			// Check if remaining space is not less than offset
			if( BOX.settings.sd_size_total - BOX.settings.sd_size_occupied <= SD_FREESPACE_OFFSET ) {
				systemlog_warn("Too few space on SD, clearing files ...");
				BOX.settings.files_deleted_count += sd_files_delete_by_match(BOX.settings.sensors_subdirectory, ".sent");
				systemlog_warn("Total deleted files [%d]", BOX.settings.files_deleted_count);
				BOX.settings.sd_size_occupied = sd_directory_size(SD_BASE_ROOT);
				vTaskDelay(1000 / portTICK_PERIOD_MS);
				continue;
			}
			// Creating current file
			snprintf(writing_file.path, sizeof(writing_file.path), "%s/%lld", BOX.settings.sensors_subdirectory, (long long) whatCurrentMilliTimeIs() );
			systemlog("Creating new file [%s] ...", writing_file.path);
			writing_file.stream = sd_file_open(writing_file.path, "a");	// open file with append mode

			// Add device meta info to file
			sd_file_append(writing_file.stream, "{\r\n\"meta\":{\"device_id\":\"%s\",\"device_description\":\"%s\",\"sensors\":[", BOX.settings.device_SN, BOX.settings.device_descr);
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter] == NULL) continue;
				if(iter > 0) { if(BOX.MPUs[iter-1] != NULL) sd_file_append(writing_file.stream, ","); }
				sd_file_append(writing_file.stream, "\"%s_%d_%s\"", sensors_typelist[mpu9255_sensor], iter, measures_typelist[acc_fft_measure]);
			}
			sd_file_append(writing_file.stream, "]},\r\n\"data\":[\r\n");

			// Start receiving data - put JSON's objects as array items
			current_filesize = 0;
			loopsafe = 10;
			while( writing_file.stream && loopsafe > 0 ) {

				memset(&packet_in, 0, sizeof(packet_in));	// clear input data struct
				if(xQueueReceive(BOX.packetQueue, &packet_in, 5000)) {
					loopsafe = 10;
					// ADD NEW DATA TO FILE
					sd_file_append(
						writing_file.stream,
						"{\"dv\":\"%s_%hu_%s\",\"ts\":%.3Lf,\"te\":%.3Lf,\"fr\":%d,\"av\":%.2f,\"dt\":[%.2f",
						sensors_typelist[packet_in.sensor_type], packet_in.index, measures_typelist[packet_in.measure_type],
						packet_in.stamps.start, packet_in.stamps.end,
						packet_in.freq, packet_in.average, packet_in.data.accel.x_array[0]
					);
					for(int iter = 1; iter < COUNT(packet_in.data.accel.x_array) / 2; iter++) {
						sd_file_append(writing_file.stream, ",%.2f", packet_in.data.accel.x_array[iter]);	// pick a half of FFT output
					}
					sd_file_append(writing_file.stream, "]}");
					// Calculate file's size
					current_filesize = sd_file_size_stream(writing_file.stream);
					systemlog("Appended, filesize is [%lld]", current_filesize);
					systemlog_ramleft();
					// Check if filesize exceeds limitation
					if( current_filesize < FILE_SIZE_LIMIT ) {	// continue to add
						sd_file_append(writing_file.stream, ",\r\n");
					} else {									// stop adding, close and switch to new file
						sd_file_append(writing_file.stream, "\r\n]\r\n}\r\n");
						break;
					}
				} else {
					loopsafe--;
					systemlog_warn("No data in [packetqueue] for 5s!");
				}
			}
			BOX.settings.sd_size_occupied = sd_file_size_stream(writing_file.stream);	// update directory size
			BOX.settings.files_created_count++;
			sd_file_close(writing_file.stream);
			systemlog_warn("Too big writing file, closed");

			// Add array's closing bracket
			snprintf(bufpath, sizeof(bufpath), "%s_%lld.json", writing_file.path, (long long) whatCurrentMilliTimeIs() );
			sd_file_rename(writing_file.path, bufpath);
		}
	} else {
		systemlog_error("SD is not mounted!");
	}
	BOX.xSDTask = NULL;
	vTaskDelete(NULL);
}

static void HTTPTask(void* pvParam) {
	static FILE_STRUCT sending_file;// ~ 1024 bytes
	static char bufpath[255];		// 1020 bytes
	static char filename[32];		// 128 bytes

	while (true) {
		// Find first occurence file by ".json" extension
		if( sd_find_file_by_extension(BOX.settings.sensors_subdirectory, ".json", sending_file.path) ) {
			systemlog("Starting to send file [%s] ...", sending_file.path);

			// Wait for the WiFi to be connected
			xEventGroupWaitBits( BOX.wifi_event_group, CONNECTED_BIT, false, true, portMAX_DELAY );

			// Send that file to backend and rename it's extension if sending is successful
			if( HTTP_SendTextFile(&BOX.send_server, &sending_file) ) {
				systemlog("File [%s] is sent!", sending_file.path);
				sd_extract_filename(sending_file.path, filename);
				snprintf( bufpath, sizeof(bufpath), "%s/sent/%s", BOX.settings.sensors_subdirectory, filename );
				sd_file_rename(sending_file.path, bufpath);
				vTaskDelay(2000 / portTICK_PERIOD_MS);	// left some cpu window
			} else {
				systemlog_warn("Failed to send file [%s], retry in 10s ...", sending_file.path);
				vTaskDelay(10000 / portTICK_PERIOD_MS);
			}
		} else {
			systemlog_warn("No saved files - awaiting for 20s ...");
			vTaskDelay(20000 / portTICK_PERIOD_MS);
		}
	}
	BOX.xHTTPTask = NULL;
	vTaskDelete(NULL);
}


#define CHUNKSIZE 16384

bool compressFile(FILE_STRUCT* src_file, FILE_STRUCT* dst_file, int compressionLevel) {
	// Variables
	bool success = false;
	unsigned char inbuf[CHUNKSIZE], outbuf[CHUNKSIZE];
	int64_t infile_totalsize;
	unsigned int have;
	int ret, flush;
	z_stream compression_stream;

	// Open source file
	if( (src_file->stream = sd_file_open(src_file->path, "rb")) == NULL ) {
		systemlog_error("compressFile: unable to open input file [%s] !", src_file->path);
		return success;	// false
	}
	// Calculate source file size
	infile_totalsize = sd_file_size_fseek(src_file->stream);
	systemlog("compressFile: input filesize is [%lld]", infile_totalsize);
	// Check if source file size is correct
	if( infile_totalsize <= 0 || infile_totalsize > INT_MAX ) {
		systemlog_error("compressFile: incorrect input file size for [%s] !", src_file->path);
		sd_file_close(src_file->stream);
		return success;	// false
	}
	// Open destination file
	if( (dst_file->stream = sd_file_open(dst_file->path, "wb")) == NULL ) {
		systemlog_error("compressFile: unable to open output file [%s] !", dst_file->path);
		sd_file_close(src_file->stream);
		return success;	// false
	}
	// Init the z_stream - allocate deflate state
	compression_stream.zalloc = Z_NULL;
	compression_stream.zfree = Z_NULL;
	compression_stream.opaque = Z_NULL;
	// Compression init
	ret = deflateInit(&compression_stream, compressionLevel);
	if(ret != Z_OK) {
		systemlog_error("compressFile: deflateInit() failed!");
		sd_file_close(src_file->stream);
		sd_file_close(dst_file->stream);

		if(ret == Z_MEM_ERROR) systemlog_warn("compressFile: memory error");
		if(ret == Z_STREAM_ERROR) systemlog_warn("compressFile: stream error");
		return success;	// false
	}
	// Compression cycle until the end of source file
	bool nested_broken = false;
	do {
		compression_stream.avail_in = fread(inbuf, 1, CHUNKSIZE, src_file->stream);
		if( ferror(src_file->stream) ) {
			systemlog_error("compressFile: Failed reading from input file!");
			break;
		}
		flush = feof(src_file->stream) ? Z_FINISH : Z_NO_FLUSH;
		compression_stream.next_in = inbuf;

		/* run deflate() on input until output buffer not full, finish
		compression if all of source has been read in */
		do {
			compression_stream.avail_out = CHUNKSIZE;
			compression_stream.next_out = outbuf;
			ret = deflate(&compression_stream, flush);		// no bad return value
			assert(ret != Z_STREAM_ERROR);  				// state not clobbered
			have = CHUNKSIZE - compression_stream.avail_out;
			if( fwrite(outbuf, 1, have, dst_file->stream) != have || ferror(dst_file->stream) ) {
				systemlog_error("compressFile: Failed writing to output file!");
				nested_broken = true;
				break;
			}
		} while (compression_stream.avail_out == 0);
		assert(compression_stream.avail_in == 0);     // all input will be used

	// Done when last data in file processed
	} while (flush != Z_FINISH && !nested_broken);
	assert(ret == Z_STREAM_END);        // stream will be complete

	// Compression stop
	if ( deflateEnd(&compression_stream) != Z_OK ) {
		systemlog_error("compressFile: deflateEnd() failed!");
	}
	// Close files
	sd_file_close(src_file->stream);
	sd_file_close(dst_file->stream);
	return success;
}

static void ZIPTask(void* pvParam) {
	static FILE_STRUCT src_file, dst_file;	// ~ 2048 bytes

	// Check SD card presence exlicitly
	if( sd_card_is_mounted() ) {
		while (true) {
			// Find if source file is present
			if( sd_find_file_by_extension(BOX.settings.sensors_subdirectory, ".sent", src_file.path) ) {
				// Create destination file by it's source name + extension
				systemlog("ZIPTask: got file available [%s]", src_file.path);
				snprintf(dst_file.path, sizeof(dst_file.path), "%s.zip", src_file.path );
				if( !sd_file_create(dst_file.path) ) {
					systemlog_error("ZIPTask: unable to create file [%s] !", dst_file.path);
					vTaskDelay(2000 / portTICK_PERIOD_MS);
					continue;
				}
				systemlog("ZIPTask: output file [%s] created", dst_file.path);
				// Do compression
				compressFile(&src_file, &dst_file, Z_DEFAULT_COMPRESSION);	// Z_BEST_COMPRESSION
				vTaskDelay(2000 / portTICK_PERIOD_MS);
			}
		}
	}
	BOX.xZIPTask = NULL;
	vTaskDelete(NULL);
}

// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void* ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(BOX.wifi_event_group, CONNECTED_BIT);
			systemlog_success("Wi-Fi connected");
			initTimeSystem(&BOX.wifi_event_group, &BOX.sntp_event_group); // start RTC with SNTP sync - will be performed only after Wi-Fi connection
			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			xEventGroupClearBits(BOX.wifi_event_group, CONNECTED_BIT);
			systemlog_warn("Wi-Fi unconnected!");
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
		BOX.settings.sd_size_total 	  = sd_card_total_size();
		BOX.settings.sd_size_occupied = sd_directory_size(SD_BASE_ROOT);
		systemlog_success("SD installed, size [%lld] kb, occupied [%lld]", BOX.settings.sd_size_total/1024, BOX.settings.sd_size_occupied/1024);

		char bufpath[255];	// 4 * 255 bytes - buffer
		// Mountpoint root of VFS is "/sdcard/"
		// Create subroot for current device based on it's GUID-made SN
		snprintf(bufpath, sizeof(bufpath), "%s/%s", SD_BASE_ROOT, BOX.settings.device_SN);
		if( !sd_directory_exist(bufpath) ) sd_directory_create(bufpath);
		// Create sensors directory inside device's subroot
		snprintf(BOX.settings.sensors_subdirectory, sizeof(BOX.settings.sensors_subdirectory), "%s/%s/sensors", SD_BASE_ROOT, BOX.settings.device_SN);
		if( !sd_directory_exist(BOX.settings.sensors_subdirectory) ) sd_directory_create(BOX.settings.sensors_subdirectory);
		// Create sent files directory
		snprintf(bufpath, sizeof(bufpath), "%s/%s/sensors/sent", SD_BASE_ROOT, BOX.settings.device_SN );
		if( !sd_directory_exist(bufpath) ) sd_directory_create(bufpath);

	} else {
		systemlog_error("SD not found!");
	}
}

// Obtain device's unique ID (from internal SPI flash or generate the new one)
void obtainSettings() {
	// Unique ID is meaningful for network and SD writing purposes
	if ( NVSKeyValueRead("serial_number", BOX.settings.device_SN, sizeof(BOX.settings.device_SN)) != ESP_OK ) {
		snprintf(BOX.settings.device_SN, sizeof(BOX.settings.device_SN), "esp-%s", StringlibGeneratePseudoGUID());// SN string: 4-symbol prefix + 36-symbol pseudo GUID + '\0' = 41 symbols
		NVSKeyValueWrite("serial_number", BOX.settings.device_SN);	// write generated serial into flash
	}
	systemlog("Device serial number is: %s", BOX.settings.device_SN);

	// Find config file at SD ROOT
	if( sd_card_is_mounted() ) {
		char configpath[255];	// 4 * 255 bytes - buffer
		// If any settings file is present then parse it
		if( sd_find_file_by_extension(SD_BASE_ROOT, ".cfg", configpath) ) {
			systemlog_success("Config is present: [%s]", configpath);
			// Wi-Fi settings
			sd_get_value_by_key(configpath, "ssid", BOX.settings.wifi_ssid);
			sd_get_value_by_key(configpath, "pass", BOX.settings.wifi_pass);
			// HTTP posting settings
			sd_get_value_by_key(configpath, "http_domain", BOX.send_server.domain);
			sd_get_value_by_key(configpath, "http_port",   BOX.send_server.port);
			sd_get_value_by_key(configpath, "http_route",  BOX.send_server.route);
			// Other
			sd_get_value_by_key(configpath, "description", BOX.settings.device_descr);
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
	BOX.MPUs[1] = mpu_init(VSPI_HOST, GPIO_NUM_23);
}

void initSystem() {
	// Boot reasons for both cores
	deviceGetResetReason(0, BOX.settings.bootreason_cpu0);
	deviceGetResetReason(1, BOX.settings.bootreason_cpu1);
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
	systemlog_warn("Attempting to reboot a system!");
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
		strlen(BOX.settings.wifi_ssid) > 0 ? (uint8_t*) BOX.settings.wifi_ssid : (uint8_t*) DEFAULT_WIFI_SSID,	// cast char array to uint8_t array
		sizeof(wifi_config.sta.ssid)
	);
	memcpy(
		wifi_config.sta.password,
		strlen(BOX.settings.wifi_pass) > 0 ? (uint8_t*) BOX.settings.wifi_pass : (uint8_t*) DEFAULT_WIFI_PASS,
		sizeof(wifi_config.sta.password)
	);
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	systemlog_warn("Starting the Wi-Fi with given SSID [%s] and password [%s]", wifi_config.sta.ssid, wifi_config.sta.password);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Create FreeRTOS tasks and stack em at system schelduler
void initApp() {
	// Create queues with 1 almost always free place for buffering (while CPU is being overheaded for specific task)
	BOX.measuresQueue = xQueueCreate(1, sizeof(SENSORS_DATA_STRUCT));
	BOX.packetQueue   = xQueueCreate(1, sizeof(PACKET_STRUCT));

	// Wait for SNTP to obtain time - otherwise timestamps would be taken from two last centuries
	xEventGroupWaitBits(BOX.sntp_event_group, CONNECTED_BIT, false, true, portMAX_DELAY);

	// Init FreeRTOS task variables in backward order
	int kiloWORDsize = 1024 * 1;	// portSTACK_TYPE is uint8_t (1 byte) by default in freertos/portmacro.h
	xTaskCreatePinnedToCore(&SensorTask, "SensorTask", 10 * kiloWORDsize, NULL, 9, BOX.xSensorTask, 1);	// spawn on second core
	xTaskCreatePinnedToCore(&ProcessingTask, "ProcessingTask", 22 * kiloWORDsize, NULL, 5, BOX.xProcessingTask, 1);
	xTaskCreatePinnedToCore(&SDTask, "SDTask", 9 * kiloWORDsize, NULL, 5, BOX.xSDTask, 1);
	xTaskCreatePinnedToCore(&HTTPTask, "HTTPTask", 22 * kiloWORDsize, NULL, 4, BOX.xHTTPTask, 0);
	// xTaskCreatePinnedToCore(&ZIPTask, "ZIPTask", 64 * kiloWORDsize, NULL, 4, BOX.xZIPTask, 0);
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
