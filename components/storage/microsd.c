/*
	This library component is a basic wrapper over POSIX and C standard functions plus the VFS
	part of ESP32 IDF SDK for FAT filesystems
*/

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <dirent.h>
#include <regex.h>

#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"

#include "freertos/task.h"
#include "helper.h"

#include "microsd.h"


bool sd_init(SD_S* card) {
	if(card->mounted) {
		systemlog_warn("SD is already mounted!");
		return true;
	}
	// systemlog("Initializing SD using SPI ...");
	memset( card, 0, sizeof(SD_S) );

	sdmmc_host_t host = SDSPI_HOST_DEFAULT();
	host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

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
		.max_files = 5,
		// .allocation_unit_size = 8 * 1024
	};

	// Use settings defined above to initialize SD card and mount FAT filesystem.
	// Note: esp_vfs_fat_sdmmc_mount is an all-in-one convenience function.
	// Please check its source code and implement error recovery when developing
	// production applications.
	esp_err_t ret = esp_vfs_fat_sdmmc_mount(SD_BASE_ROOT, &host, &slot_config, &mount_config, &card->device);
	if(ret != ESP_OK) {
		if(ret == ESP_FAIL) {
			systemlog_error("Failed to mount FS! To format, set format_if_mount_failed = true");
		} else {
			systemlog_error("Failed to init card [%d]! Make sure SD lines have pull-up resistors", ret);
		}
	} else {
		// Card has been initialized, print its properties
		// sdmmc_card_print_info(stdout, card->device);
		// And calculate sizes
		card->mounted = true;
		card->sector_size = (uint16_t) card->device->csd.sector_size;
		card->sectors_total = (uint64_t) card->device->csd.capacity;
		card->bytes_total = card->sectors_total * card->sector_size;
		card->mbytes_total = card->bytes_total / 1024 / 1024;

		// Get volume information and free clusters of drive 0
		if( f_getfree("0:", &card->clusters_free, &card->fs) == FR_OK ) {
			card->cluster_size = (uint16_t) card->fs->csize;
			card->clusters_total = (DWORD) (card->fs->n_fatent - 2);	// n_fatent is a number of FAT entries (== Number of clusters + 2)
			card->sectors_free = card->clusters_free * card->cluster_size;
			card->bytes_free = card->sectors_free * card->sector_size;
			card->mbytes_free = card->bytes_free / 1024 / 1024;
			// systemlog_warn("Card mounted at [%s], free/total [%hu/%hu] MB", SD_BASE_ROOT, card->mbytes_free, card->mbytes_total);
		} else {
			systemlog_error("Couldn't get free size of card!");
		}
	}
	return card->mounted;
}

// Unmount partition and disable SDMMC or SPI peripheral
bool sd_uninit(SD_S* card) {
	if(card->mounted) {
		if(esp_vfs_fat_sdmmc_unmount() == ESP_OK) {
			systemlog_success("Card unmounted");
			memset( card, 0, sizeof(SD_S) );
			card->mounted = false;
			return true;
		} else {
			systemlog_error("Card unmounting failure!");
			return false;
		}
	} else {
		systemlog_error("Card is not mounted!");
		return false;
	}
}

void sd_card_getspace(SD_S* card) {
	if(card->mounted) {
		if( f_getfree("0:", &card->clusters_free, &card->fs) == FR_OK ) {
			card->sectors_free = card->clusters_free * card->cluster_size;
			card->bytes_free = card->sectors_free * card->sector_size;
			card->mbytes_free = card->bytes_free / 1024 / 1024;
		} else {
			systemlog_error("Couldn't get free size of card!");
		}
	}
}

void sd_path_validate(char* path) {
	// path
	return;
}

bool sd_path_exist(char* path) {
	struct stat st;
	bool exist = (stat(path, &st) == 0);
	if(!exist) systemlog_warn("Path [%s] does not exist !", path);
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
	if(!isdir) systemlog_warn("Path [%s] is not a directory !", path);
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
	if(!isfile) systemlog_warn("Path [%s] is a directory !", path);
	return isfile;
}

FILE* sd_check_filestream(FILE* stream) {
	if(stream == NULL) systemlog_error("Cannot open file stream!");
	return stream;
}
DIR* sd_check_dirstream(DIR *dir) {
	if(dir == NULL) systemlog_error("Cannot open directory stream!");
	return dir;
}

// Creates blank directory by given path
// - args: path string
// -- return: bool status - created or already exist
bool sd_directory_create(char* path) {
	// 0 for success and -1 for fail, second is permission bits: read/write/execute for owner user/group + read/execute for others
	bool created = (mkdir( path, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH /* or 0777 as number */ ) == 0);
	if(!created) systemlog_error("Failed to create directory [%s] !", path);
	return created;
}

int64_t sd_directory_size(char* pathname) {
	DIR* directory = opendir(pathname);
    if( !sd_check_dirstream(directory) ) return -1;

	int64_t currentsize = 0;

	struct dirent *entry;	// pointer for directory entry
	char currentpath[SD_MAXPATH];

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
	char currentpath[SD_MAXPATH];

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

bool sd_find_file_by_extension(char* dirpath, char* extension, char* dst_name) {
	bool isfound = false;
	dst_name[0] = 0; // clear string
	DIR* directory = opendir(dirpath);
    if( !sd_check_dirstream(directory) ) return isfound;// false

	struct dirent* entry;	// pointer for directory entry
	char currentpath[SD_MAXPATH];

	while( (entry = readdir(directory)) != NULL ) {
		vTaskDelay(1 / portTICK_PERIOD_MS);
		// Skip symlinks
		if( strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ) continue;
		// Skip dirs
		if( entry->d_type == DT_DIR ) continue;
		// Find first occurence and stop if found
		if( sd_path_ends_with(entry->d_name, extension) ) {
			snprintf(currentpath, sizeof(currentpath), "%s/%s", dirpath, entry->d_name);
			strcpy(dst_name, currentpath);
			isfound = true;
			break;
		}
    }
    closedir(directory);
	return isfound;
}

//
bool sd_get_value_by_key(char* path, const char* key, char* valueholder) {
	bool found = false;
	// Open file by it's passed path
	FILE* filestream = sd_file_open(path, "r");
	if(filestream == NULL) return found; // false
	valueholder[0] = '\0';	// clear passed string holder
	// Read file line-by-line until the end of a file
	char readvalue[64];
	while ( EOF != fscanf(filestream, "%64s[^\n]\n", readvalue) ) {
		// Observe line and find if it consists of needed key
		char* key_pos 	  = strstr(readvalue, key);
		char* divider_pos = strstr(readvalue, "$");
		// If line string starts with key and string has divider symbol
		if( key_pos == readvalue && divider_pos != NULL ) {
			// Delete carriage return symbol if present
			char* clrf_pos = strstr(readvalue, "\r");
			if(clrf_pos != NULL) *clrf_pos = '\0';
			strcpy(valueholder, divider_pos+1);
			// systemlog("Found setting: [%s] as [%s]", key, readvalue);
			found = true;
			break;
		}
    }
	// Close opened filestream
	sd_file_close(filestream);
	return found;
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
	return ((int64_t) st.st_size);	// cast off_t to int64_t
}

// Calculates the size of an opened file
// - args: filestream pointer
// -- return: bytes size
int64_t sd_file_size_stream(FILE* filestream) {
	if( !sd_check_filestream(filestream) ) return 0;
	struct stat st;
	fstat( fileno(filestream), &st );
	return ((int64_t) st.st_size);	// cast off_t to int64_t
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
	if(ret < 0) systemlog_error("Failed to write into given file!");
	return ret;
}

// Rename given path to another one
// - args: old path string, new path string
// -- returns: bool status
bool sd_path_rename(char* old_path, char* new_path) {
	if( !sd_path_exist(old_path) ) return false;		// check if destination exist before renaming
	bool renamed = (rename(old_path, new_path) == 0);	// returns 0 for ok
	if(!renamed) systemlog_error("Cannot rename path [%s] !", old_path);
	return renamed;
}



bool sd_file_rename(char* old_path, char* new_path) {
	bool renamed = (rename(old_path, new_path) == 0);
	if(!renamed) systemlog_error("Cannot rename file [%s] !", old_path);
	return renamed;
}

char* sd_extract_filename(char* fullpath) {
	// search for last occurence of slash symbol in string
	char* lastslash = strrchr(fullpath, '/');
    return (!lastslash || lastslash == fullpath) ? NULL : (lastslash+1);
}

void sd_copy_filename(char* fullpath, char* dst_name) {
	// search for filename in string
	dst_name[0] = 0;
	char* fn = sd_extract_filename(fullpath);
    if(fn != NULL) {
		strcpy(dst_name, fn);
	} else return;
}

bool sd_directory_rename(char* old_path, char* new_path) {
	bool renamed = (rename(old_path, new_path) == 0);
	if(!renamed) systemlog_error("Cannot rename directory [%s] !", old_path);
	return renamed;
}

// Deletes a path by its passed name
// - args: path string
// -- return: deletion bool status
bool sd_path_delete(char* path) {
	if( !sd_path_exist(path) ) return false;// check if destination exist before deleting
	bool deleted = (unlink(path) == 0);		// returns 0 for ok
	if(!deleted) systemlog_error("Cannot delete path [%s] !", path);
	return deleted;
}

bool sd_file_delete(char* path) {
	bool deleted = (unlink(path) == 0);
	if(!deleted) {
		systemlog_error("Cannot delete file [%s] !", path);
		perror("");
	}
	return deleted;
}

bool sd_directory_delete(char* path) {
	bool deleted = (unlink(path) == 0);
	if(!deleted) {
		systemlog_error("Cannot delete directory [%s] !", path);
		perror("");
	}
	return deleted;
}

// Iterate through opened directory by path and delete matched by mask files
int sd_files_delete_by_match(char* dirpath, char* mask) {
	int deleted_count = 0;
	DIR* directory = opendir(dirpath);
    if( !sd_check_dirstream(directory) ) return deleted_count;	// 0
	struct dirent *entry;
	char path[SD_MAXPATH];
    while( (entry = readdir(directory)) != NULL ) {
		vTaskDelay(5 / portTICK_PERIOD_MS);
		// Skip symlinks and dirs
		if( strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ) continue;
		if( entry->d_type == DT_DIR ) continue;
		// Find mask substring in every found file entity name
        if( strstr(entry->d_name, mask) != NULL ) {	// strstr returns pointer
			snprintf(path, sizeof(path), "%s/%s", dirpath, entry->d_name);
			if( sd_file_delete(path) ) deleted_count++;
		}
    }
	return deleted_count;
}

// Iterate through opened directory by path and delete files with zero size
int sd_files_delete_blanks(char* dirpath) {
	int deleted_count = 0;
	DIR* directory = opendir(dirpath);
	if( !sd_check_dirstream(directory) ) return deleted_count;	// 0
	struct dirent *entry;
	char path[SD_MAXPATH];
	struct stat st;

	while( (entry = readdir(directory)) != NULL ) {
		vTaskDelay(5 / portTICK_PERIOD_MS);
		// Skip symlinks and dirs
		if( strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ) continue;
		if( entry->d_type == DT_DIR ) continue;
		// Make full path to file and count it's size
		snprintf(path, sizeof(path), "%s/%s", dirpath, entry->d_name);
		if( stat(path, &st) != 0 ) {
			systemlog_warn("Cannot measure file size!");
			continue;
		}
		if(st.st_size != 0) continue;
		if( sd_file_delete(path) ) deleted_count++;
    }
	return deleted_count;
}

// Iterate through opened directory by path and clear files and dirs there
int sd_directory_clear(char* dirpath) {
	int deleted_count = 0;
	DIR* directory = opendir(dirpath);
	if( !sd_check_dirstream(directory) ) return deleted_count;	// 0
	struct dirent *entry;
	char path[SD_MAXPATH];
	while( (entry = readdir(directory)) != NULL ) {
		vTaskDelay(5 / portTICK_PERIOD_MS);
		// Skip symlinks and dirs
		if( strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ) continue;
		snprintf(path, sizeof(path), "%s/%s", dirpath, entry->d_name);
		if( entry->d_type == DT_DIR ) continue;
		if( sd_file_delete(path) ) deleted_count++;
    }
	return deleted_count;
}
