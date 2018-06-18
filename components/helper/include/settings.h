#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// SNTP settings
	#define DEFAULT_SNTP_HOST "pool.ntp.org"
	#define RUSSIAN_SNTP_HOST "ntp2.stratum2.ru"
	#define DEFAULT_SNTP_RETRY_COUNT 60	// each is 2s
	// SD writing settings
	#define SETTINGS_FILESIZE_LIMIT 	2 * 1024 * 1024	// bytes
	#define SETTINGS_FREESPACE_OFFSET	1000		// in mBs, for 4gb full capacity is ~3839mb

	#define WATCH_TWDT_TO 	2 * 60		// seconds
	#define WATCH_DELAY 	30 * 1000	// ms

	#define HTTP_NEXT_DELAY	 2 * 1000
	#define HTTP_RETRY_DELAY 20 * 1000
	#define HTTP_UNSUCCESSFUL_LIMIT 100	// ~ 35min

	#define DEFAULT_WINDOW_SECS 4	// must be a power of two
	#define DEFAULT_DELAY_SECS 60

	typedef struct {
		unsigned int created;		// 4 bytes - total files created
		unsigned int sent;			// 4 bytes - total files sent
		unsigned int deleted;		// 4 bytes - total files deleted
		unsigned int unsuccessful;	// 4 bytes - attamps to try to send a file and can't complete that
	} STATS_S;

    typedef struct {
		// Strings for stats and settings
    	char SN[41];			// unique serial number string
		bool config_isfound;
		char description[64];	// description (place of device location etc)
		uint16_t sd_offset;
		char br_cpu0[32];		// bootreason on first CPU core
		char br_cpu1[32];		// on second CPU core
		char device_dir[64];
		char measured_dir[80];
		char sent_dir[80];
		// Toggles/switches
		bool is_compressing;// compression over files on/off switch
    } SETTINGS_S;

#endif
