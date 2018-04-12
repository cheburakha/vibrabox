#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// Connection settings
	#define DEFAULT_WIFI_SSID "TheCisco3000"
	#define DEFAULT_WIFI_PASS "k034782k"
	// SNTP settings
	#define DEFAULT_SNTP_HOST "ntp2.stratum2.ru" // "pool.ntp.org"
	#define DEFAULT_SNTP_RETRY_COUNT 120
	// SD writing settings
	#define FILE_SIZE_LIMIT 	256 * 1024			// 0.25 megabytes
	#define SD_FREESPACE_OFFSET	500 * 1024 * 1024	// 500 megabytes

    typedef struct {
    	char device_SN[41];		// device's unique serial number string
		char device_descr[64];	// device's description (place of location etc)
		// Toggles/switches
		bool is_sd_mounted;		// sd inserted and successfully mounted
		bool is_measuring;		// measuring take on/off switch
		bool is_wifi_connected;	// network connection status
    	char wifi_ssid[32];
    	char wifi_pass[64];
		char sensors_subdirectory[255];
		char bootreason_cpu0[32];	// first CPU core
		char bootreason_cpu1[32];	// second CPU core
		// Counters and stats
		int64_t sd_size_total;
		int64_t sd_size_occupied;
		int files_created_count;	// 4 bytes - total files created since boot
		int files_sent_count;		// 4 bytes - total files sent since boot
		int files_deleted_count;	// 4 bytes - total files deleted since boot
    } SETTINGS_STRUCT;

#endif
