#ifndef MICROSD_H_
    #define MICROSD_H_

	#include "sdmmc_cmd.h"
	#include "esp_vfs_fat.h"

	// Pin mapping when using microSD in SPI mode
	// Note that a pull-up on CS line is required in SD mode.
	#define PIN_NUM_MISO 2
	#define PIN_NUM_MOSI 15
	#define PIN_NUM_CLK  14
	#define PIN_NUM_CS   13

	#define SD_BASE_ROOT 		"/sdcard"
	#define SD_MEASURED_DIRNAME "measured"
	#define SD_SENT_DIRNAME 	"sent"
	#define SD_MAXPATH 255

	// Struct for file description that have both stream pointer, it's name and FULL path
	typedef struct {
		FILE* stream;	// 4 bytes
		char path[SD_MAXPATH];	// 4 * 255 bytes
	} FILE_OBJ_S;		// ~ 1024 bytes

	// Struct for storage card object (physical device, filesystem, blocks/sectors size etc)
	typedef struct {
		bool mounted;
		sdmmc_card_t* device;
		FATFS*  fs;
		uint16_t cluster_size,	// cluster size in sectors
				 sector_size;	// sector size in bytes
		DWORD clusters_total,	// long unsigned int
			  clusters_free;
		uint64_t sectors_total,
				 sectors_free;
		uint64_t bytes_total,	// capacity of card
				 bytes_free;	// free capacity
		uint16_t mbytes_total,
				 mbytes_free;
	} SD_S;

	bool sd_init(SD_S* card);
	bool sd_uninit(SD_S* card);
	void sd_card_getspace(SD_S* card);

	bool sd_directory_exist(char* path);
	bool sd_directory_create(char* path);
	bool sd_directory_rename(char* old_path, char* new_path);

	int64_t sd_directory_size(char* path);
	void sd_directory_list_log(char* path);
	int sd_files_delete_by_match(char* dirpath, char* mask);
	int sd_files_delete_blanks(char* dirpath);
	int sd_directory_clear(char* dirpath);

	char* sd_extract_filename(char* fullpath);
	void sd_copy_filename(char* fullpath, char* dst_name);
	bool sd_find_file_by_extension(char* dirpath, char* extension, char* dst_name);
	void sd_get_value_by_key(char* path, const char* key, char* valueholder);

	bool sd_file_exist(char* path);
	int64_t sd_file_size(char* path);
	int64_t sd_file_size_stream(FILE* filestream);
	int64_t sd_file_size_fseek(FILE* filestream);
	FILE* sd_file_open(char* filepath_name, char* mode);
	bool sd_file_close(FILE* file);
	bool sd_file_create(char* filepath_name);
	bool sd_file_rename(char* old_filepath_name, char* new_filepath_name);
	int sd_file_append(FILE* file, char* format, ...);
	bool sd_file_delete(char* filepath_name);

#endif
