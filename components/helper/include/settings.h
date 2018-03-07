#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// Connection settings
	#define DEFAULT_WIFI_SSID "mr3020"
	#define DEFAULT_WIFI_PASS "k034782k"
	// SNTP settings
	#define DEFAULT_SNTP_HOST "pool.ntp.org"
	#define DEFAULT_SNTP_RETRY_COUNT 30
	// SD writing settings
	#define SENSORS_DIRNAME 	"sensors"
	#define FILE_SIZE_LIMIT 	256 * 1024			// 0.25 megabytes
	#define SD_FREESPACE_OFFSET	500 * 1024 * 1024	// 500 megabytes

    typedef struct {
    	char SN[41];			// device's unique serial number string
    	char WIFI_SSID[32];
    	char WIFI_PASS[64];
    	char HTTP_DOMAIN[64];
		char HTTP_ROUTE[64];
		char HTTP_PORT[6];
		char DESCRIPTION[64];
		char SENSORS_SUBDIRECTORY[255];
    } SETTINGS_STRUCT;

#endif
