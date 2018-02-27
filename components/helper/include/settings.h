#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// Connection settings
	#define DEFAULT_WIFI_SSID "TheCisco3000"
	#define DEFAULT_WIFI_PASS "k034782k"
	// SNTP settings
	#define DEFAULT_SNTP_HOST "pool.ntp.org"
	#define DEFAULT_SNTP_RETRY_COUNT 30
	// SD writing settings
	#define SENSORS_DIRNAME 	"sensors"
	#define FILE_EXTENSION 		".txt"
	#define FILE_SIZE_LIMIT 	1 * 1024 * 1024		// 1 megabyte
	#define SD_FREESPACE_OFFSET	500 * 1024 * 1024	// 500 megabytes
	// Sending settings
	#define HTTP_ADDRESS "cheburakha.ru"
	#define HTTP_PORT 	 "80"

    typedef struct {
    	char SN[41];			// device's unique serial number string
    	char WIFI_SSID[64];
    	char WIFI_PASS[64];
    	char SERVER_URL[255];
    } SETTINGS_STRUCT;

#endif
