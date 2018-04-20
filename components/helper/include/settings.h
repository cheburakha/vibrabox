#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// Connection settings
	#define DEFAULT_WIFI_SSID "TheCisco3000"
	#define DEFAULT_WIFI_PASS "k034782k"
	// SNTP settings
	#define DEFAULT_SNTP_HOST "ntp2.stratum2.ru" // "pool.ntp.org"
	#define DEFAULT_SNTP_RETRY_COUNT 120
	// SD writing settings
	#define FILE_SIZE_LIMIT 	128 * 1024	// 0.25 megabytes
	#define SD_FREESPACE_OFFSET	2 * 1024	// 3 GB

	#define HTTP_RETRY_DELAY 20 * 1000	// ms

	// Box working modes
	typedef enum {
		mode_nonstop = 0,	// non-stopping sensor polling
		mode_minuteman = 1,	// ask sensor for 5s window every minute
		mode_stopped = 2,	// measuring take off
	} WorkMode_t;

    typedef struct {
		// Strings for stats and settings
    	char SN[41];		// unique serial number string
		char description[64];	// description (place of device location etc)
		char br_cpu0[32];	// first CPU core
		char br_cpu1[32];	// second CPU core
		char device_dir[64];
		char measured_dir[80];
		char sent_dir[80];
		// Toggles/switches
		WorkMode_t mode;
		bool is_compressing;// compression over files on/off switch
		int created_count;	// 4 bytes - total files created since boot
		int sent_count;		// 4 bytes - total files sent since boot
		int deleted_count;	// 4 bytes - total files deleted since boot
    } SETTINGS_STRUCT;

#endif
