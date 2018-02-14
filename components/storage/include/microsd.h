#ifndef MICROSD_H_
    #define MICROSD_H_

	// Pin mapping when using microSD in SPI mode
	// Note that a pull-up on CS line is required in SD mode.
	#define PIN_NUM_MISO 2
	#define PIN_NUM_MOSI 15
	#define PIN_NUM_CLK  14
	#define PIN_NUM_CS   13

	#define SD_BASE_ROOT "/sdcard"
	#define SD_LOGGING true

	typedef struct {
		FILE* stream;	// 4 bytes
		char path[255];	// 4 * 255 bytes
		char name[64];	// 4 * 64
	} FILE_STRUCT;	// ~ 1280 bytes

	bool sd_init();
	bool sd_uninit();
	bool sd_card_is_mounted();

	bool sd_directory_exists(char* directorypath);
	bool sd_directory_create(char* directorypath);
	bool sd_directory_rename(char* old_directorypath, char* new_directorypath);

	bool sd_file_exists(char* filepath_name);
	int sd_file_size_fp(char* filepath_name);
	int sd_file_size_fs(FILE* filestream);
	FILE* sd_file_open(char* filepath_name, char* mode);
	bool sd_file_close(FILE* file);
	bool sd_file_create(char* filepath_name);
	bool sd_file_rename(char* old_filepath_name, char* new_filepath_name);
	int sd_file_append(FILE* file, char* format, ...);
	int sd_file_rewrite(char* filepath_name, char* content);
	bool sd_file_delete(char* filepath_name);

#endif
