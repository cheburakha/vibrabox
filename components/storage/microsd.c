/*
	This lib is a basic wrapper over POSIX and C standard functions plus the VFS
	part of ESP32 IDF SDK for FAT filesystems
*/

#include <string.h>

#include <sys/unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <dirent.h>
#include <regex.h>

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>

#include "esp_vfs_fat.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"

#include "microsd.h"

#define sdliblog(format, ... ) if(SD_LOGGING) printf( "[SD] " format "\n", ##__VA_ARGS__)

static sdmmc_card_t* attached_card;
static bool card_mounted = false;

#define MAXPATH 255

bool sd_init() {
	bool sd_inited = false;
	sdliblog("[SD] Initializing SD card using SPI peripheral...\n");

	sdmmc_host_t host = SDSPI_HOST_DEFAULT();
	sdspi_slot_config_t slot_config = SDSPI_SLOT_CONFIG_DEFAULT();
	slot_config.gpio_miso = PIN_NUM_MISO;
	slot_config.gpio_mosi = PIN_NUM_MOSI;
	slot_config.gpio_sck  = PIN_NUM_CLK;
	slot_config.gpio_cs   = PIN_NUM_CS;
	// This code initializes the slot without card detect (CD) and write protect (WP) signals.
	// Modify the slot_config.gpio_cd and slot_config.gpio_wp if your board has these signals.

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
	esp_err_t ret = esp_vfs_fat_sdmmc_mount(SD_BASE_ROOT, &host, &slot_config, &mount_config, &attached_card);
	if(ret != ESP_OK) {
		if(ret == ESP_FAIL) {
			sdliblog("Failed to mount filesystem!\nIf you want the card to be formatted, set format_if_mount_failed = true.");
		} else {
			sdliblog("Failed to initialize the card (%d)!\nMake sure SD card lines have pull-up resistors in place.", ret);
		}
	} else {
		sdliblog("SD card succesfully mounted at [%s] root", SD_BASE_ROOT);
		// Card has been initialized, print its properties
		sdmmc_card_print_info(stdout, attached_card);
		sd_inited = true;
		card_mounted = true;
	}
	return sd_inited;
}

// Unmount partition and disable SDMMC or SPI peripheral
bool sd_uninit() {
	if(esp_vfs_fat_sdmmc_unmount() == ESP_OK) {
		sdliblog("Card unmounted");
		card_mounted = false;
		return true;
	} else {
		sdliblog("Card unmounting failure!");
		return false;
	}
}

bool sd_card_is_mounted() {
	return card_mounted;
}

int64_t sd_card_total_size() {
	if(!card_mounted) {
		return -1;
	} else {
		return ((int64_t) attached_card->csd.capacity) * ((int64_t) attached_card->csd.sector_size);
	}
}

void sd_path_validate(char* path) {
	// path
	return;
}

bool sd_path_exist(char* path) {
	struct stat st;
	bool exist = (stat(path, &st) == 0);
	if(!exist) sdliblog("Path [%s] does not exist !", path);
	return exist;
}

// Check if destination directory exist
// - args: path string
// -- return: bool status - exist or its path is not a directory
bool sd_directory_exist(char* path) {
	if( !sd_path_exist(path) ) return false;
	struct stat st;
	stat(path, &st);
	bool isdir = S_ISDIR(st.st_mode);
	if(!isdir) sdliblog("Path [%s] is not a directory !", path);
	return isdir;
}

// Check if destination file exist
// - args: path string
// -- return: bool status - exist or its path is a directory
bool sd_file_exist(char* path) {
	if( !sd_path_exist(path) ) return false;
	struct stat st;
	stat(path, &st);
	bool isfile = !S_ISDIR(st.st_mode);
	if(!isfile) sdliblog("Path [%s] is a directory !", path);
	return isfile;
}

FILE* sd_check_filestream(FILE* stream) {
	if(stream == NULL) sdliblog("Cannot open file stream!");
	return stream;
}
DIR* sd_check_dirstream(DIR *dir) {
	if(dir == NULL) sdliblog("Cannot open directory stream!");
	return dir;
}

// Creates blank directory by given path
// - args: path string
// -- return: bool status - created or already exist
bool sd_directory_create(char* path) {
	// 0 for success and -1 for fail, second is permission bits: read/write/execute for owner user/group + read/execute for others
	bool created = (mkdir( path, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH /* or 0777 as number */ ) == 0);
	if(!created) sdliblog("Failed to create directory [%s] !", path);
	return created;
}

int64_t sd_directory_size(char* pathname) {
	DIR* directory = opendir(pathname);
    if( !sd_check_dirstream(directory) ) return -1;

	int64_t currentsize = 0;

	struct dirent *entry;	// pointer for directory entry
	char currentpath[MAXPATH];

    while( (entry = readdir(directory)) != NULL ) {
		// Skip symlinks
		if( strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ) continue;
		// Create full path for current entity (directory or file)
		snprintf(currentpath, sizeof(currentpath), "%s/%s", pathname, entry->d_name);
        if( entry->d_type == DT_DIR ) {	// directory
			currentsize += sd_directory_size(currentpath);	// recursive iteration over found directory
        } else {	// file
			currentsize += (int64_t) sd_file_size(currentpath);
        }
    }
    closedir(directory);
	return currentsize;
}

void sd_directory_list_log(char* pathname) {
	DIR* directory = opendir(pathname);
    if( !sd_check_dirstream(directory) ) return;

	struct dirent *entry;	// pointer for directory entry
	char currentpath[MAXPATH];

    while( (entry = readdir(directory)) != NULL ) {
		snprintf(currentpath, sizeof(currentpath), "%s/%s", pathname, entry->d_name);
        if(entry->d_type == DT_DIR ) {	// directory
            if( strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ) continue;
            printf("%s/ [dir]\n", currentpath);
			sd_directory_list_log(currentpath);
        }
		else printf("%s\n", currentpath);	// file
    }
    closedir(directory);
}

bool sd_path_ends_with(char* path, char * suffix) {
	int path_len 	= strlen(path);
	int suffix_len 	= strlen(suffix);
	return (path_len >= suffix_len) && (0 == strcmp(path + (path_len - suffix_len), suffix) );
}

void sd_find_file_by_extension(char* dirpath, char* extension, char* dst_name) {
	dst_name[0] = 0; // clear string

	DIR* directory = opendir(dirpath);
    if( !sd_check_dirstream(directory) ) return;

	struct dirent *entry;	// pointer for directory entry
	char currentpath[MAXPATH];

	while( (entry = readdir(directory)) != NULL ) {
		if(entry->d_type != DT_DIR ) {
			// Find first occurence and stop if found
			if( sd_path_ends_with(entry->d_name, extension) ) {
				snprintf(currentpath, sizeof(currentpath), "%s/%s", dirpath, entry->d_name);
				strcpy(dst_name, currentpath);
				break;
			}
        }
    }
    closedir(directory);
}

//
void sd_get_value_by_key(char* path, const char* key, char* valueholder) {
	// Open file by it's passed path
	FILE* filestream = sd_file_open(path, "r");
	if(filestream == NULL) return;
	valueholder[0] = '\0';	// clear passed string holder
	// Read file line-by-line until the end of a file
	char readvalue[64];
	while ( EOF != fscanf(filestream, "%64s[^\n]\n", readvalue) ) {
		// Observe line and find if it consists of needed key
		char* key_pos 	  = strstr(readvalue, key);
		char* divider_pos = strstr(readvalue, ":");	// or "$" as most uncommon symbol
		// If line string starts with key and string has divider symbol
		if( key_pos == readvalue && divider_pos != NULL ) {
			// Delete carriage return symbol if present
			char* clrf_pos = strstr(readvalue, "\r");
			if(clrf_pos != NULL) *clrf_pos = '\0';
			strcpy(valueholder, divider_pos+1);
			break;
		}
    }
	// Close opened filestream
	sd_file_close(filestream);
}
//
int sd_directory_files_count(char* path) {
	int count = 0;
	DIR* directory = opendir(path);
    if( !sd_check_dirstream(directory) ) return -1;
	struct dirent *entry;	// pointer for directory entry
    while( (entry = readdir(directory)) != NULL ) {
        if( entry->d_type != DT_DIR ) count++;
    }
    closedir(directory);
	return count;
}

//
char* sd_directory_get_list(char* path) {
	int files_in_dir = sd_directory_files_count(path);

	if(files_in_dir > 0) {
		char** listoffiles = NULL;
		char* orderedIds = NULL;
		orderedIds = malloc(MAXPATH);
		if(orderedIds != NULL) {
			orderedIds[0] = '\0';
			free(orderedIds);
		}
	}
	return "";
}

bool sd_directory_free_list(char** list) {
	if(list != NULL) free(list);
	return false;
}

//
char* sd_directory_firstfile(char* path) {
	return "";
}

// Opens the file i/o stream by it's path and given mode (r/w/a etc)
// - args: filepath string, file access mode
// -- return: an opened filestream or NULL pointer if failed
FILE* sd_file_open(char* filepath_name, char* mode) {
	return sd_check_filestream( fopen( filepath_name, mode ) );	// warn if NULL
}

// Closes the i/o stream by its given file stream
// - args: filestream meant to be closed
// -- return: bool status (true = closed, false = error)
bool sd_file_close(FILE* filestream) {
	if( !sd_check_filestream(filestream) ) return false;
	// close i/o stream, 0 for success, -1 for failure
	return (fclose(filestream) == 0);
}

// Calculates the size of a file by it's path
// - args: filepath string
// -- return: bytes size
int64_t sd_file_size(char* path) {
	struct stat st;
	stat(path, &st);
	return ((int64_t) st.st_size);	// cast off_t to int
}

// Calculates the size of an opened file
// - args: filestream pointer
// -- return: bytes size
int64_t sd_file_size_stream(FILE* filestream) {
	if( !sd_check_filestream(filestream) ) return 0;
	struct stat st;
	fstat( fileno(filestream), &st );
	return ((int64_t) st.st_size);	// cast off_t to int
}

// Calculates the size of an opened file using fseek method
int64_t sd_file_size_fseek(FILE* filestream) {
	if( !sd_check_filestream(filestream) ) return 0;
	fseek(filestream, 0, SEEK_END);
	int64_t filesize = ftell(filestream);
	fseek(filestream, 0, SEEK_SET);
	return filesize;
}

// Create an empty file if doesn't exist - otherwise just opens/closes
// - args: filepath string
// -- return: bool status
bool sd_file_create(char* filepath_name) {
	FILE* filestream = sd_file_open(filepath_name, "w");
	if( !sd_check_filestream(filestream) ) return false;
	return sd_file_close(filestream);
}

// Add a string to already opened file
// - args: filestream where to append, format string with content
// -- return: int bytes written (ret>=0 = success, -1 = error)
int sd_file_append(FILE* filestream, char* format, ...) {// uses variadic version of vfprintf
	if( !sd_check_filestream(filestream) ) return -1;
	int ret;
	va_list args;
	va_start (args, format);
	ret = vfprintf(filestream, format, args);	// return is number of characters written, -1 if failed
	va_end (args);
	if(ret < 0) sdliblog("Failed to write into given file!");
	return ret;
}

// Rename given path to another one
// - args: old path string, new path string
// -- returns: bool status
bool sd_path_rename(char* old_path, char* new_path) {
	if( !sd_path_exist(old_path) ) return false;		// check if destination exist before renaming
	bool renamed = (rename(old_path, new_path) == 0);	// returns 0 for ok
	if(!renamed) sdliblog("Cannot rename path [%s] !", old_path);
	return renamed;
}



bool sd_file_rename(char* old_path, char* new_path) {
	bool renamed = (rename(old_path, new_path) == 0);
	if(!renamed) sdliblog("Cannot rename file [%s] !", old_path);
	return renamed;
}

void sd_extract_filename(char* fullpath, char* dst_name) {
	char *lastslash = strrchr(fullpath, '/');	// search for last occurence of slash symbol in string
    if(!lastslash || lastslash == fullpath) {
		dst_name = NULL;
		return;
	} else strcpy(dst_name, lastslash + 1);
}

bool sd_directory_rename(char* old_path, char* new_path) {
	bool renamed = (rename(old_path, new_path) == 0);
	if(!renamed) sdliblog("Cannot rename directory [%s] !", old_path);
	return renamed;
}

// Deletes a path by its passed name
// - args: path string
// -- return: deletion bool status
bool sd_path_delete(char* path) {
	if( !sd_path_exist(path) ) return false;// check if destination exist before deleting
	bool deleted = (unlink(path) == 0);		// returns 0 for ok
	if(!deleted) sdliblog("Cannot delete path [%s] !", path);
	return deleted;
}

bool sd_file_delete(char* path) {
	bool deleted = (unlink(path) == 0);
	if(!deleted) {
		sdliblog("Cannot delete file [%s] !", path);
		perror("");
	}
	return deleted;
}

bool sd_directory_delete(char* path) {
	bool deleted = (unlink(path) == 0);
	if(!deleted) {
		sdliblog("Cannot delete directory [%s] !", path);
		perror("");
	}
	return deleted;
}

int sd_files_delete_by_mask(char* dirpath, char* mask) {
	int deleted = 0;

	DIR* directory = opendir(dirpath);
    if( !sd_check_dirstream(directory) ) return -1;
	struct dirent *entry;
	char currentpath[MAXPATH];
	// Iterate through opened directory and delete match files
    while( (entry = readdir(directory)) != NULL ) {
		// Find mask substring in every found file entity name and check if enity is not a dir
        if( entry->d_type != DT_DIR && strstr(entry->d_name, mask) != NULL ) {	// strstr returns pointer
			snprintf(currentpath, sizeof(currentpath), "%s/%s", dirpath, entry->d_name);
			if( sd_file_delete(currentpath) == true ) {
				sdliblog("File [%s] deleted ...", currentpath);
				deleted++;
			}
		}
    }
	return deleted;
}
