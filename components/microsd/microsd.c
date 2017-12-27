#include <string.h>

#include <sys/unistd.h>
#include <sys/stat.h>
#include <errno.h>

#include "esp_vfs_fat.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"

#include "microsd.h"

#define sdliblog(format, ... ) if(SD_LOGGING) printf( "[SD] " format "\n", ##__VA_ARGS__)

static sdmmc_card_t* card;
static bool card_mounted = false;

bool sd_init() {
	bool sd_inited = false;

	if(SD_LOGGING) sdliblog("[SD] Initializing SD card using SPI peripheral...\n");

	sdmmc_host_t host = SDSPI_HOST_DEFAULT();
	sdspi_slot_config_t slot_config = SDSPI_SLOT_CONFIG_DEFAULT();
	slot_config.gpio_miso = PIN_NUM_MISO;
	slot_config.gpio_mosi = PIN_NUM_MOSI;
	slot_config.gpio_sck  = PIN_NUM_CLK;
	slot_config.gpio_cs   = PIN_NUM_CS;
	// This initializes the slot without card detect (CD) and write protect (WP) signals.
	// Modify slot_config.gpio_cd and slot_config.gpio_wp if your board has these signals.

	// Options for mounting the filesystem.
	// If format_if_mount_failed is set to true, SD card will be partitioned and
	// formatted in case when mounting fails.
	esp_vfs_fat_sdmmc_mount_config_t mount_config = {
		.format_if_mount_failed = false,
		.max_files = 5
	};

	// Use settings defined above to initialize SD card and mount FAT filesystem.
	// Note: esp_vfs_fat_sdmmc_mount is an all-in-one convenience function.
	// Please check its source code and implement error recovery when developing
	// production applications.
	esp_err_t ret = esp_vfs_fat_sdmmc_mount(SD_BASE_ROOT, &host, &slot_config, &mount_config, &card);
	if (ret != ESP_OK) {
		if (ret == ESP_FAIL) {
			sdliblog("Failed to mount filesystem!\nIf you want the card to be formatted, set format_if_mount_failed = true.");
		} else {
			sdliblog("Failed to initialize the card (%d)!\nMake sure SD card lines have pull-up resistors in place.", ret);
		}
	} else {
		sdliblog("SD card succesfully mounted at '%s' root", SD_BASE_ROOT);
		// Card has been initialized, print its properties
		sdmmc_card_print_info(stdout, card);
		sd_inited = true;
		card_mounted = true;
	}
	return sd_inited;
}

// Unmount partition and disable SDMMC or SPI peripheral
bool sd_uninit() {
	bool sd_uninited = false;
	if(esp_vfs_fat_sdmmc_unmount() == ESP_OK) {
		sdliblog("Card unmounted");
		sd_uninited = true;
		card_mounted = false;
	} else {
		sdliblog("Card unmounting failure!");
	}
	return sd_uninited;
}

bool sd_is_card_mounted() {
	return card_mounted;
}

//
// POSIX and C standard files libraries wrapper functions
//

// File path wrapper to form a full path in VFS FAT
static char* form_full_filepath(char* filepath_name) {
	static char fullpath[255];
	snprintf(fullpath, sizeof(fullpath), "%s/%s", SD_BASE_ROOT, filepath_name);
	return fullpath;
}

// Check if destination directory exists
// - args: filepath string
// -- return: bool status (true = directory/file exists, false = path doesn't exist)
bool sd_directory_exists(char* directorypath) {
	bool exists = false;
	struct stat st;

	if(stat(directorypath, &st) == -1) {
	    if(ENOENT == errno) {
	    	sdliblog("Directory '%s' doesn't exists!\n", directorypath);
	    } else {
	    	sdliblog("Path '%s' is errored!\n", directorypath);
	        perror("stat");
	    }
	} else {
	    if(S_ISDIR(st.st_mode)) {
	        sdliblog("Directory '%s' exists", directorypath);
	        exists = true;
	    } else {
	        sdliblog("Path '%s' is not a directory!", directorypath);
	        exists = true;
	    }
	}
	return exists;
}

// Check if destination file exists
// - args: filepath string
// -- return: bool status
bool sd_file_exists(char* filepath_name) {
	bool exists;
	struct stat st;
	exists = (stat(form_full_filepath(filepath_name), &st) == 0);
	return exists;
}

// Calculates the size of an opened file
// - args: filestream where to calculate
// -- return: signed integer size
off_t sd_file_size(FILE* filestream) {
	struct stat st;
	// get filestream from file descriptor
	fstat( fileno(filestream) , &st);
	return st.st_size;
}

// Creates blank directory by given path
// - args: directorypath string
// -- return: directorypath string
bool sd_directory_create(char* directorypath) {
	bool created = false;
	if( !sd_directory_exists(directorypath) ) {
		int ret = mkdir(	// 0 for success and -1 for unsuccess
			form_full_filepath(directorypath),
			S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH // permission bits: owner user/group read/write/execute + others read/execute
		);
		if(ret == 0) {
			sdliblog("Successfully created directory '%s'", directorypath);
			created = true;
		} else {
			sdliblog("Failed to create directory '%s'", directorypath);
		}
	} else {
		sdliblog("Failed to create directory '%s' - already exists", directorypath);
	}
	return created;
}

// Opens the file i/o stream by it's path and given mode (r/w/a etc)
// - args:
// -- return: an opened filestream
FILE* sd_file_open(char* filepath_name, char* mode) {
	FILE* filestream = fopen( form_full_filepath(filepath_name), mode );
	if (filestream == NULL) {
		sdliblog("Failed to open file '%s!'", filepath_name);
		return filestream; // NULL
	}
	return filestream;
}

// Closes the i/o stream by its given file stream
// - args: filestream what to close
// -- return: bool status (true = closed, false = error)
bool sd_file_close(FILE* filestream) {
	bool file_closed = false;
	if(filestream == NULL) {
		sdliblog("No file given!");
		return -1;
	}
	// close i/o stream, 0 for success, -1 for unsuccess
	if( fclose(filestream) == 0 ) file_closed = true;
	return file_closed;
}


// Create an empty file if doesn't exists - otherwise just opens/closes
// - args: filepath string
// -- return: bool status
bool sd_file_create(char* filepath_name) {
	bool created = false;
	FILE* filestream = sd_file_open(filepath_name, "w");
	if (filestream == NULL) {
		sdliblog("Failed to create file '%s'!", filepath_name);
	} else {
		sdliblog("Successfully created file '%s'", filepath_name);
		created = sd_file_close(filestream);
	}
	return created;
}

// Binary writing example
int sd_rewrite_binary_example(char* filepath_name) {
	int ret;
	FILE* filestream = sd_file_open(filepath_name, "wb");// rewrite binary mode
	if (filestream == NULL) {
		sdliblog("Failed to open file for binary rewriting!");
		return -1;
	}
	long long_numbers[25] = {
		12.23, 12.23, 12.23, 12.23, 12.23,
		12.23, 12.23, 12.23, 12.23, 12.23,
		12.23, 12.23, 12.23, 12.23, 12.23,
		12.23, 12.23, 12.23, 12.23, 12.23,
		12.23, 12.23, 12.23, 12.23, 12.23
	};
	ret = fwrite(long_numbers, sizeof(long_numbers), 1, filestream);
	sd_file_close(filestream);
	return ret;
}

// Add a string to already opened file
// - args: filestream where to append, content string
// -- return: int status (ret>=0 = success, -1 = error)
int sd_file_append(FILE* filestream, char* content) {
	int ret;
	ret = fprintf(filestream, content);	// return is number of characters written
	if(ret < 0) {
		sdliblog("Failed to write into given file!");
		return -1;
	}
	return ret;
}


// Open file for rewriting, rewrite all inner contents with given content and close file
// - args: filepath string, content string to append
// -- return: int status
int sd_file_rewrite(char* filepath_name, char* content) {
	int ret;
	FILE* filestream = sd_file_open(filepath_name, "w");// write mode passed
	if (filestream == NULL) {
		sdliblog("Failed to open file for rewriting!");
		return -1;
	}
	sd_file_append(filestream, content);
	ret = sd_file_close(filestream);
	return ret;
}

// Rename given file with filepath to another one
// - args: old filepath string, new filepath string
// -- returns: an int status (0 = success, -1 = unsuccess)
bool sd_file_rename(char* old_filepath_name, char* new_filepath_name) {
	bool renamed = false;
	// Check if destination file exists before renaming
	if( !sd_file_exists(old_filepath_name) ) {
		sdliblog("File '%s' does not exist!", old_filepath_name);
	} else {
		// Rename file
		int ret = rename(	// 0 for ok
			form_full_filepath(old_filepath_name),
			form_full_filepath(new_filepath_name)
		);
		if(ret != 0) {
			sdliblog("Cannot rename file '%s'!", old_filepath_name);
		} else {
			sdliblog("File '%s' succesfully renamed", old_filepath_name);
			renamed = true;
		}
	}
	return renamed;
}

// Rename given directory with path to another one
// - args: old directorypath string, new directorypath string
// -- returns: an bool status
bool sd_directory_rename(char* old_directorypath, char* new_directorypath) {
	bool renamed = false;
	// Rename directory
	int ret = rename(	// returns 0 for ok
		form_full_filepath(old_directorypath),
		form_full_filepath(new_directorypath)
	);
	if(ret != 0) {
		sdliblog("Cannot rename directory '%s'!", old_directorypath);
	} else {
		sdliblog("Directory '%s' succesfully renamed", old_directorypath);
		renamed = true;
	}
	return renamed;
}

// Open a file for reading
char* sd_file_read(char* filepath_name) {
	static char line[64];
	line[0] = 0;

	FILE* filestream = fopen( form_full_filepath(filepath_name), "r" );
	if(filestream == NULL) {
		sdliblog("Failed to open file '%s' for reading", filepath_name);
		return NULL;
	}
	fgets(line, sizeof(line), filestream);
	sd_file_close(filestream);

	// strip newline
	char* pos = strchr(line, '\n');
	if (pos) *pos = '\0';
	sdliblog("Read from file: '%s'", line);

	return line;
}

// Deletes a file by its passed path
// - args: filepath string
// -- return:
bool sd_file_delete(char* filepath_name) {
	bool deleted = false;
	// Check if destination file exists before deleting
	if( sd_file_exists(filepath_name) ) {
		// Delete file
		int ret = unlink(form_full_filepath(filepath_name));// 0 for ok or less 0 for error
		if(ret != 0) {
			sdliblog("Cannot delete file '%s'!", filepath_name);
		} else {
			sdliblog("File '%s' deleted", filepath_name);
			deleted = true;
		}
	} else {
		sdliblog("File '%s' does not exist!", filepath_name);
	}
	return deleted;
}
