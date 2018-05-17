#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// SNTP settings
	#define DEFAULT_SNTP_HOST "ntp2.stratum2.ru" // "pool.ntp.org"
	#define DEFAULT_SNTP_RETRY_COUNT 120
	// SD writing settings
	#define SETTINGS_FILESIZE_LIMIT 	256 * 1024	// 0.25 megabytes
	#define SETTINGS_FREESPACE_OFFSET	3 * 1024	// in megabytes

	#define HTTP_RETRY_DELAY 20 * 1000	// ms

	#define SECS_WINDOW 4	// must be a power of two
	#define SECS_DELAY 55

	typedef struct {
		unsigned int created;	// 4 bytes - total files created
		unsigned int sent;		// 4 bytes - total files sent
		unsigned int deleted;	// 4 bytes - total files deleted
	} STATS_S;

    typedef struct {
		// Strings for stats and settings
    	char SN[41];			// unique serial number string
		bool config_found;
		char description[64];	// description (place of device location etc)
		char br_cpu0[32];		// bootreason on first CPU core
		char br_cpu1[32];		// on second CPU core
		char device_dir[64];
		char measured_dir[80];
		char sent_dir[80];
		// Toggles/switches
		bool is_compressing;// compression over files on/off switch
    } SETTINGS_S;

#endif
