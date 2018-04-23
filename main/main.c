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
const char* sensors_typelist[] = { [mpu6050_sensor] = "mpu6050", [mpu9250_sensor] = "mpu9250", [mpu9255_sensor] = "mpu9255", [dht11_sensor] = "dht11", [dht22_sensor] = "dht22", [bmp280_sensor] = "bmp280", };
const char* measures_typelist[] = { [acc_measure] = "acc", [acc_fft_measure] = "accfft", [temp_measure] = "temp", [mag_measure] = "mag", [vel_measure] = "vel", [light_measure] = "light", };


const char* modes_list[] = { [mode_nonstop] = "nonstop", [mode_minuteman] = "minuteman", [mode_stopped] = "stopped", };


// Whole device's common object definition
typedef struct {
	SETTINGS_STRUCT settings;		// device's SN, description, toggles etc
	MPU_DEVICE_STRUCT* MPUs[2];		// attached sensors devices - up to two MPU sensors for now
	SD_STRUCT sd;
	WIFI_CONTROLS_STRUCT wifi;		// wireless network controls object
	HTTP_HOST_STRUCT send_server;	// backend HTTP server's object
	// FreeRTOS tasks and queue management
	QueueHandle_t measuresQueue,
				  packetQueue;
	TaskHandle_t xSensorTask,		// task for measurements
				 xProcessingTask,	// calculations
				 xSDTask,			// writing into storage
				 xMinuteManTask,
				 xCompressTask,		// compression over saved file
				 xHTTPTask;			// task for prepared file sending
	TimerHandle_t timer;
	int timer_id;
	// Connection handlers
	EventGroupHandle_t sntp_events;	// SNTP time getting
} VIBRABOX_STRUCT;

// Create device's global object
static VIBRABOX_STRUCT BOX;


void calculateFFT(float* vReal, float* vImag, size_t src_count) {

	arduinoFFT_Windowing(vReal, src_count, FFT_WIN_TYP_RECTANGLE, FFT_FORWARD);	/* Weigh data */
	arduinoFFT_Compute(vReal, vImag, src_count, FFT_FORWARD); 	/* Computed real values FFT */
	arduinoFFT_ComplexToMagnitude(vReal, vImag, src_count); 	/* Compute magnitudes */

	// HACK because of zeroed end in source array
	vReal[0] = vReal[1];
	// Form an appropriate output - take absolute values
	for(int iter = 0; iter < src_count; iter++) vReal[iter] = ABS(vReal[iter]);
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

	// Run task all the time
	while(true) {
		// Measure sensors data for 1000 samples (~1 second total) and mark timestamps
		memset( &sensors_data, 0, sizeof(SENSORS_DATA_STRUCT) );	// clear sensors data struct
		sensors_data.stamps.start = whatCurrentMilliTimeIs();
		for(int outer = 0; outer < MPU_ACC_FREQ; outer++) {
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++ ) {
				// If MPU is attached then ask for data
				if( BOX.MPUs[iter] != NULL ) mpu_read_data( BOX.MPUs[iter], &sensors_data.mpu[iter].accel.x_array[outer] );
			}
			vTaskDelay(1 / portTICK_PERIOD_MS); // delay for 1ms
		}
		sensors_data.stamps.end = whatCurrentMilliTimeIs();

        // Send measurement data for processing
		if(!xQueueSend(BOX.measuresQueue, &sensors_data, 1000)) systemlog_warn("Failed to put into [measuresqueue] for 1s!");
	}
	// Finish task
	BOX.xSensorTask = NULL;
	vTaskDelete(NULL);	// task closes itself
}

static bool checkSpaceLimit(VIBRABOX_STRUCT* box) {
	sd_card_getspace(&box->sd);
	return (box->sd.mbytes_free <= SD_FREESPACE_OFFSET);
}

static void deleteBlankFiles(VIBRABOX_STRUCT* box) {
	int deleted = 0;
	if( (deleted += sd_files_delete_blanks(box->settings.measured_dir)) > 0 ) {
		box->settings.deleted_count += deleted;
		systemlog_warn("Deleted [%d] blank files", deleted);
	}
}

static void cardFreeSpace(VIBRABOX_STRUCT* box) {
	int deleted = 0;
	if( checkSpaceLimit(box) ) {
		systemlog_warn("Card left space [%d] is less than [%d], clearing ...", box->sd.mbytes_free, SD_FREESPACE_OFFSET);
		// Clear files that already sent
		if( (deleted = sd_directory_clear(box->settings.sent_dir)) > 0 ) {
			box->settings.deleted_count += deleted;
			systemlog_warn("Deleted [%d] files in [%s]", deleted, box->settings.sent_dir);
		}
		// If there is still not enough space then attempt to clear finished but not sent files
		if( checkSpaceLimit(box) ) {
			if( (deleted = sd_directory_clear(box->settings.measured_dir)) > 0 ) {
				box->settings.deleted_count += deleted;
				systemlog_warn("Deleted [%d] files in [%s]", deleted, box->settings.measured_dir);
			}
		}
		systemlog_warn("Total cleared files: [%d]", box->settings.deleted_count);
	}
}

#define SECS_WINDOW 4	// must be a power of two
#define SECS_DELAY 55
typedef struct {
	int ch;		// channel
	SensorType_t type;
	MeasureType_t device;
	STAMPS_SUBSTRUCT ts;	// timestamps
	float freqs[SECS_WINDOW*1024/2];
	float av;					// average value
	FILE_STRUCT writing_file;	// opened file
	int64_t currentsize ;		// opened file's size
	char buffer[255];
} MINUTE_DATA_STRUCT;

static MINUTE_DATA_STRUCT minutedata = {0};

static void MinuteManTask(void* pvParam) {
	minutedata.ch = 0;
	minutedata.device = mpu9255_sensor;
	minutedata.type = acc_fft_measure;
	while(true) {
		static float vReal[SECS_WINDOW*1024];
		static float vImag[SECS_WINDOW*1024];
		memset(vReal, 0, sizeof(float) * COUNT(vReal));
		memset(vImag, 0, sizeof(float) * COUNT(vImag));

		// Check mpu presence
		if( !BOX.MPUs[0] ) {
			systemlog_error("Minuteman - no MPU attached!");
			vTaskDelay(SECS_DELAY*1000 / portTICK_PERIOD_MS);
			continue;
		}

		// Measure window in seconds
		systemlog_warn("Time before measure: %.3Lf s", whatCurrentMilliTimeIs());
		minutedata.ts.start = whatCurrentMilliTimeIs();
		for(int iter = 0; iter < SECS_WINDOW*MPU_ACC_FREQ; iter++ ) {
			mpu_read_data( BOX.MPUs[0], &vReal[iter] );
			vTaskDelay(1 / portTICK_PERIOD_MS); // delay for 1ms
		}
		minutedata.ts.end = whatCurrentMilliTimeIs();
		systemlog_warn("Time after measure: %.3Lf s", whatCurrentMilliTimeIs());

		// Do FFT for measured windows
		systemlog_warn("Time before FFT: %.3Lf s", whatCurrentMilliTimeIs());

		// HACK
		for(int iter = SECS_WINDOW*MPU_ACC_FREQ; iter < SECS_WINDOW*1024; iter++) vReal[iter] = vReal[iter-1];

		for(int iter = 0; iter < SECS_WINDOW*1024; iter++) {
			vImag[iter] = 0;
			if(iter%2 == 0) minutedata.freqs[iter/2] = (((float) iter)/2.0)/((float) SECS_WINDOW);
		}
		calculateFFT(vReal, vImag, SECS_WINDOW*1024);
		systemlog_warn("Time after FFT: %.3Lf s", whatCurrentMilliTimeIs());
		minutedata.av = calculateMean(vReal, SECS_WINDOW*1024 / 2);

		// Check card presence
		if( !BOX.sd.mounted ) {
			systemlog_error("Minuteman - no card installed!");
			vTaskDelay(SECS_DELAY*1000 / portTICK_PERIOD_MS);
			continue;
		}

		// Check if file has been already opened - otherwise create new
		if( minutedata.writing_file.stream == NULL ) {
			// Check free space left
			// cardFreeSpace(&BOX);
			// Create current file
			snprintf(minutedata.writing_file.path, sizeof(minutedata.writing_file.path), "%s/%lld", BOX.settings.measured_dir, (long long) minutedata.ts.start );
			systemlog("Creating new file [%s] ...", minutedata.writing_file.path);
			minutedata.writing_file.stream = sd_file_open(minutedata.writing_file.path, "a");	// open file with append mode

			// Add device meta into file
			sd_file_append(
				minutedata.writing_file.stream,
				"{\r\n\"meta\":{\"id\":\"%s\",\"description\":\"%s\",",
				BOX.settings.SN, BOX.settings.description
			);
			sd_file_append(
				minutedata.writing_file.stream,
				"\"channels\":{\"%d\":{\"type\":\"%s\",\"description\":\"test mpu\",\"freqs\":[%.2f",
				minutedata.ch, measures_typelist[acc_fft_measure], minutedata.freqs[0]
			);
			for(int iter = 1; iter < SECS_WINDOW*(1000/2); iter++) // pick a half of FFT output
				sd_file_append(minutedata.writing_file.stream, ",%.2f", minutedata.freqs[iter]);
			sd_file_append(
				minutedata.writing_file.stream,
				"]}},\"sd\":\"%humb/%humb\",\"ram\":\"%dkb\"},\r\n\"data\":[\r\n",
				BOX.sd.mbytes_free, BOX.sd.mbytes_total, esp_get_free_heap_size()/1024
			);
		}

		// Add new data to file
		sd_file_append(
			minutedata.writing_file.stream,
			"{\"ch\":\"%d\",\"ts\":%.3Lf,\"te\":%.3Lf,\"av\":%.2f,\"dt\":[%.2f",
			minutedata.ch, minutedata.ts.start, minutedata.ts.end, minutedata.av, vReal[0]
		);
		for(int iter = 1; iter < SECS_WINDOW*(1000/2); iter++) // pick a half of FFT output
			sd_file_append(minutedata.writing_file.stream, ",%.2f", vReal[iter]);
		sd_file_append(minutedata.writing_file.stream, "]}");
		// Calculate file's size
		minutedata.currentsize = sd_file_size_stream(minutedata.writing_file.stream);
		systemlog("Added, filesize is [%lld] b", minutedata.currentsize);
		systemlog_ramleft();
		// Check if filesize exceeds limitation
		if( minutedata.currentsize < FILE_SIZE_LIMIT ) {	// continue to add
			sd_file_append(minutedata.writing_file.stream, ",\r\n");
		} else {								// stop adding, close, rename and switch to new file
			// Close file and rename it
			sd_file_append(minutedata.writing_file.stream, "\r\n]\r\n}\r\n");
			minutedata.currentsize = sd_file_size_stream(minutedata.writing_file.stream);
			if(minutedata.writing_file.stream) {
				if( sd_file_close(minutedata.writing_file.stream) ) {
					minutedata.writing_file.stream = NULL;
					snprintf(minutedata.buffer, sizeof(minutedata.buffer), "%s_%lld.json", minutedata.writing_file.path, (long long) minutedata.ts.end );
					sd_file_rename(minutedata.writing_file.path, minutedata.buffer);
					systemlog_success("Finished [%s], total [%d] files", minutedata.buffer, ++BOX.settings.created_count);
				}
			}
		}
		vTaskDelay(SECS_DELAY*1000 / portTICK_PERIOD_MS);
	}

	BOX.xMinuteManTask = NULL;
	vTaskDelete(NULL);
}

// Task that should compute FFT data from emasurements and send them via network
static void ProcessingTask(void* pvParam) {
	static SENSORS_DATA_STRUCT sensors_data;
	static PACKET_STRUCT packet_out;
	static float* src_array = NULL;
	static size_t quantity = 0;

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
				memset( &packet_out, 0, sizeof(PACKET_STRUCT) );

				// Common variables of packet
				packet_out.stamps = sensors_data.stamps;
				packet_out.sensor_type = mpu9255_sensor;
				packet_out.index = iter;
				packet_out.measure_type = acc_fft_measure;
				packet_out.freq = MPU_ACC_FREQ;

				// Data part
				memcpy( packet_out.data.accel.x_array, sensors_data.mpu[iter].accel.x_array, sizeof(packet_out.data.accel.x_array) );
				src_array = packet_out.data.accel.x_array;
				quantity = COUNT(packet_out.data.accel.x_array);
				static float vImag[1024];
				for(int iter = 0; iter < 1024; iter++) vImag[iter] = 0;
				calculateFFT(src_array, vImag, 1024);
				packet_out.average = calculateMean(src_array, quantity/2);

				// Send calculated data to writing task
				if(!xQueueSend(BOX.packetQueue, &packet_out, 1000)) systemlog_warn("Failed to put into [packetqueue] for 1s!");
			}
		} else systemlog_warn("No data in [measuresqueue] for 5s!");
	}
	BOX.xProcessingTask = NULL;
	vTaskDelete(NULL);
}

static void SDTask(void* pvParam) {
	static PACKET_STRUCT packet_in;	// ~ 4348+ bytes
	static FILE_STRUCT writing_file;// ~ 1024 bytes

	// Check SD card presence exlicitly
	if( BOX.sd.mounted ) {
		static char buffer[255];		// 1020 bytes
		static int64_t currentsize = 0;	// 8 bytes - opened file's size
		static int loopsafe = 10;		// 4 bytes - loop safety

		while (true) {
			// Check if remaining space is not less than offset
			cardFreeSpace(&BOX);

			// Create current file
			snprintf(writing_file.path, sizeof(writing_file.path), "%s/%lld", BOX.settings.measured_dir, (long long) whatCurrentMilliTimeIs() );
			systemlog("Creating new file [%s] ...", writing_file.path);
			writing_file.stream = sd_file_open(writing_file.path, "a");	// open file with append mode

			// Add device meta into file
			sd_file_append(writing_file.stream, "{\r\n\"meta\":{\"id\":\"%s\",\"description\":\"%s\",\"sensors\":[", BOX.settings.SN, BOX.settings.description);
			for(int iter = 0; iter < COUNT(BOX.MPUs); iter++) {
				if(BOX.MPUs[iter] == NULL) continue;
				if(iter > 0) { if(BOX.MPUs[iter-1] != NULL) sd_file_append(writing_file.stream, ","); }
				sd_file_append(writing_file.stream, "\"%s_%d_%s\"", sensors_typelist[mpu9255_sensor], iter, measures_typelist[acc_fft_measure]);
			}
			sd_file_append(
				writing_file.stream,
				"],\"mode\":\"%s\",\"br0\":\"%s\",\"br1\":\"%s\",\"sd\":\"%humb/%humb\",\"ram\":\"%dkb\"},\r\n",
				modes_list[BOX.settings.mode], BOX.settings.br_cpu0, BOX.settings.br_cpu1, BOX.sd.mbytes_free, BOX.sd.mbytes_total, esp_get_free_heap_size()/1024
			);
			sd_file_append(writing_file.stream, "\"data\":[\r\n");

			// Start receiving data - put JSON's objects as array items
			currentsize = 0;
			loopsafe = 10;
			while( writing_file.stream && loopsafe > 0 ) {

				memset( &packet_in, 0, sizeof(PACKET_STRUCT) );	// clear input data struct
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
					for(int iter = 1; iter < COUNT(packet_in.data.accel.x_array) / 2; iter++) // pick a half of FFT output
						sd_file_append(writing_file.stream, ",%.2f", packet_in.data.accel.x_array[iter]);
					sd_file_append(writing_file.stream, "]}");

					// Calculate file's size
					currentsize = sd_file_size_stream(writing_file.stream);
					systemlog("Added, filesize is [%lld] b", currentsize);
					systemlog_ramleft();
					// Check if filesize exceeds limitation
					if( currentsize < FILE_SIZE_LIMIT ) {	// continue to add
						sd_file_append(writing_file.stream, ",\r\n");
					} else {								// stop adding, close, rename and switch to new file
						sd_file_append(writing_file.stream, "\r\n]\r\n}\r\n");
						break;
					}
				} else {
					loopsafe--;
					systemlog_warn("No data in [packetqueue] for 5s!");
				}
			}
			// Close file and rename it
			currentsize = sd_file_size_stream(writing_file.stream);
			sd_file_close(writing_file.stream);
			snprintf(buffer, sizeof(buffer), "%s_%lld.json", writing_file.path, (long long) whatCurrentMilliTimeIs() );
			sd_file_rename(writing_file.path, buffer);
			systemlog_success("Finished [%s], total [%d] files", buffer, ++BOX.settings.created_count);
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
		if( sd_find_file_by_extension(BOX.settings.measured_dir, ".json", sending_file.path) ) {
			systemlog("Starting to send file [%s] ...", sending_file.path);

			// Wait for the WiFi to be connected
			xEventGroupWaitBits( BOX.wifi.events, CONNECTED_BIT, false, true, portMAX_DELAY );

			// Send that file to backend and rename it's extension if sending is successful
			if( HTTP_SendTextFile(&BOX.send_server, &sending_file) ) {
				systemlog_success("Sent [%s], total [%d] files", sending_file.path, ++BOX.settings.sent_count);
				sd_extract_filename(sending_file.path, filename);
				snprintf( bufpath, sizeof(bufpath), "%s/%s", BOX.settings.sent_dir, filename );
				sd_file_rename(sending_file.path, bufpath);
				vTaskDelay(2000 / portTICK_PERIOD_MS);	// left some cpu window
			} else {
				systemlog_warn("Failed to send [%s], retry in [%d] s ...", sending_file.path, HTTP_RETRY_DELAY/1000);
				vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
			}
		} else {
			systemlog_warn("No files ready, await [%d] s ...", HTTP_RETRY_DELAY/1000);
			vTaskDelay(HTTP_RETRY_DELAY / portTICK_PERIOD_MS);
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

static void CompressTask(void* pvParam) {
	static FILE_STRUCT src_file, dst_file;	// ~ 2048 bytes

	// Check SD card presence exlicitly
	if( BOX.sd.mounted ) {
		while (true) {
			// Find if source file is present
			if( sd_find_file_by_extension(BOX.settings.measured_dir, ".json", src_file.path) ) {
				// Create destination file by it's source name + extension
				systemlog("CompressTask: got file available [%s]", src_file.path);
				snprintf(dst_file.path, sizeof(dst_file.path), "%s.zip", src_file.path );
				if( !sd_file_create(dst_file.path) ) {
					systemlog_error("CompressTask: unable to create file [%s] !", dst_file.path);
					vTaskDelay(2000 / portTICK_PERIOD_MS);
					continue;
				}
				systemlog("CompressTask: output file [%s] created", dst_file.path);
				// Do compression
				compressFile(&src_file, &dst_file, Z_DEFAULT_COMPRESSION);	// Z_BEST_COMPRESSION
				vTaskDelay(2000 / portTICK_PERIOD_MS);
			}
		}
	}
	BOX.xCompressTask = NULL;
	vTaskDelete(NULL);
}

// Wi-Fi stack connection events handler
static esp_err_t wifi_event_handler(void* ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(BOX.wifi.events, CONNECTED_BIT);
			systemlog_success("Wi-Fi connected");
			initTimeSystem(&BOX.wifi.events, &BOX.sntp_events); // start RTC with SNTP sync - will be performed only after Wi-Fi connection
			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			xEventGroupClearBits(BOX.wifi.events, CONNECTED_BIT);
			systemlog_warn("Wi-Fi unconnected!");
			/* This is a workaround as ESP32 WiFi libs don't currently auto-reassociate. */
			esp_wifi_connect();
			break;
		default:
			break;
	}
	return ESP_OK;
}

void initNVS(VIBRABOX_STRUCT *box) {
	NVSInit();
	// Unique ID is meaningful for network and card writing purposes
	if ( NVSKeyValueRead("serial_number", box->settings.SN, sizeof(box->settings.SN)) != ESP_OK ) {
		// SN string: 4-symbol prefix + 36-symbol pseudo GUID + '\0' = 41 symbols
		snprintf(box->settings.SN, sizeof(box->settings.SN), "esp-%s", StringlibGeneratePseudoGUID());
		NVSKeyValueWrite("serial_number", box->settings.SN);	// write generated serial into flash
	}
	systemlog("Device serial number is [%s]", box->settings.SN);
}

void initFS(VIBRABOX_STRUCT *box) {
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

		// cardFreeSpace(box);
		// deleteBlankFiles(box);	// VERY SLOW because of stat

	} else {
		systemlog_error("SD not found!");
	}
}

// Obtain device's unique ID (from internal SPI flash or generate the new one)
void obtainSettings(VIBRABOX_STRUCT *box) {
	// Find config file at SD ROOT
	if( box->sd.mounted ) {
		char buffer[255];	// 4 * 255 bytes
		// If any settings file is present then parse it
		if( sd_find_file_by_extension(SD_BASE_ROOT, ".cfg", buffer) ) {
			systemlog_success("Config is present: [%s]", buffer);
			// Wi-Fi settings
			sd_get_value_by_key(buffer, "ssid", box->wifi.ssid);
			sd_get_value_by_key(buffer, "pass", box->wifi.pass);
			// HTTP posting settings
			sd_get_value_by_key(buffer, "http_domain", box->send_server.domain);
			sd_get_value_by_key(buffer, "http_port",   box->send_server.port);
			sd_get_value_by_key(buffer, "http_route",  box->send_server.route);
			// Other
			sd_get_value_by_key(buffer, "description", box->settings.description);
		} else {
			systemlog_error("No config file on SD!");
		}
	} else {
		systemlog_error("No config file - SD is not mounted!");
	}
}


// Start SPI buses and sensors accordingly
// ! USE HSPI ONLY WHEN SD IS NOT BEING USED: MOSI/GPIO_NUM_17, MISO/GPIO_NUM_5, SCLK/GPIO_NUM_16 !
void startSensors(VIBRABOX_STRUCT *box) {
	// Start VSPI bus - MOSI is 21, MISO is 22, SCLK is 18
	spi_bus_init(VSPI_HOST, GPIO_NUM_21, GPIO_NUM_22, GPIO_NUM_18);
	// Init first sensor, CS pin is 19
	box->MPUs[0] = mpu_init(VSPI_HOST, GPIO_NUM_19);
	// Init second sensor, CS pin is 23
	box->MPUs[1] = mpu_init(VSPI_HOST, GPIO_NUM_23);
}

void initSystem(VIBRABOX_STRUCT *box) {
	// Boot reasons for both cores
	deviceGetResetReason(0, box->settings.br_cpu0);
	deviceGetResetReason(1, box->settings.br_cpu1);
	// Start Non-Volatile Storage stack
	initNVS(box);	// ! Call NVS flash init before TCP/IP stack init - TCP testing needs NVS for some purposes !
	// SD card detection and initialization
	initFS(box);
	// Set device serial number, WiFi credentials etc
	obtainSettings(box);
    // Obtain connected sensors and preinit them if they are present
	startSensors(box);
}

void rebootSystem(VIBRABOX_STRUCT *box) {
	systemlog_warn("Attempting to reboot a system!");
	sd_uninit(&box->sd); // Uninit the SD card
	deviceRestart();
}

// Create TCP stack and attemp to start wi-fi and connect to AP
void initNetwork(VIBRABOX_STRUCT *box) {
	tcpip_adapter_init();
	box->wifi.events = xEventGroupCreate();
	box->sntp_events = xEventGroupCreate();
	ESP_ERROR_CHECK(esp_event_loop_init(wifi_event_handler, NULL));
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

	wifi_config_t wifi_config = { .sta = { .ssid = "", .password = "", }, };
	memcpy(
		wifi_config.sta.ssid,
		strlen(box->wifi.ssid) > 0 ? (uint8_t*) box->wifi.ssid : (uint8_t*) DEFAULT_WIFI_SSID,	// cast char array to uint8_t array
		sizeof(wifi_config.sta.ssid)
	);
	memcpy(
		wifi_config.sta.password,
		strlen(box->wifi.pass) > 0 ? (uint8_t*) box->wifi.pass : (uint8_t*) DEFAULT_WIFI_PASS,
		sizeof(wifi_config.sta.password)
	);
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	systemlog_warn("Starting Wi-Fi, SSID [%s] PASS [%s]", wifi_config.sta.ssid, wifi_config.sta.password);
	ESP_ERROR_CHECK(esp_wifi_start());
}

// Create FreeRTOS tasks and stack em at system schelduler
void initApp(VIBRABOX_STRUCT *box) {
	// Create queues with 1 almost always free place for buffering (while CPU is being overheaded for specific task)
	// box->measuresQueue = xQueueCreate(1, sizeof(SENSORS_DATA_STRUCT));
	// box->packetQueue   = xQueueCreate(1, sizeof(PACKET_STRUCT));

	// Working mode
	box->settings.mode = mode_minuteman;

	// Counters
	box->settings.created_count = 0;
	box->settings.deleted_count = 0;
	box->settings.sent_count = 0;

	// Wait for SNTP to obtain time - otherwise timestamps would be taken from two last centuries
	xEventGroupWaitBits(box->sntp_events, CONNECTED_BIT, false, true, portMAX_DELAY);

	// Init FreeRTOS task variables in backward order
	int kiloWORDsize = 1024 * 1;	// portSTACK_TYPE is uint8_t (1 byte) by default in freertos/portmacro.h
	// xTaskCreatePinnedToCore(&SensorTask, "SensorTask", 10 * kiloWORDsize, NULL, 9, box->xSensorTask, 1);	// spawn on second core
	// xTaskCreatePinnedToCore(&ProcessingTask, "ProcessingTask", 22 * kiloWORDsize, NULL, 5, box->xProcessingTask, 1);
	// xTaskCreatePinnedToCore(&SDTask, "SDTask", 9 * kiloWORDsize, NULL, 5, box->xSDTask, 1);
	xTaskCreatePinnedToCore(&MinuteManTask, "MinuteManTask", 22 * kiloWORDsize, NULL, 5, box->xMinuteManTask, 1);
	xTaskCreatePinnedToCore(&HTTPTask, "HTTPTask", 22 * kiloWORDsize, NULL, 4, box->xHTTPTask, 0);
	//// xTaskCreatePinnedToCore(&CompressTask, "CompressTask", 64 * kiloWORDsize, NULL, 4, box->xCompressTask, 0);
	// box->timer_id = 1;
	// box->timer = xTimerCreate("MinuteManTimer", pdMS_TO_TICKS(SECS_DELAY * 1000), pdTRUE, ( void * )box->minuteman_timer_id, &MinuteManTimer);
	// if( xTimerStart( box->minuteman_timer, 10 ) != pdPASS ) systemlog_error("Minuteman timer start error!");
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
