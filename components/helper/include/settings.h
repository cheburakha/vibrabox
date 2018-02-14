#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// Connection settings
	#define DEFAULT_WIFI_SSID "TheCisco3000"
	#define DEFAULT_WIFI_PASS "k034782k"

	#define DEFAULT_SNTP_HOST "pool.ntp.org"
	#define DEFAULT_SNTP_RETRY_COUNT 20

	// Sending settings
	#define SETTINGS_HOST_IP "5.9.57.162"
    #define SETTINGS_POST_URL "http://10.66.80.150:80"
	#define SETTINGS_MQTT_PORT 1883    // unencrypted, 8883 for encrypted
	#define SETTINGS_MQTT_ROOM_PREFIX "/neuroautomatica/"
	#define SETTINGS_SERVER_TCP_PORT 8080
	#define HTTP_ADDRESS "cheburakha.ru"
	#define HTTP_PORT "80"

    typedef struct {
    	char SN[41];			// device's unique serial number string
    	char WIFI_SSID[64];
    	char WIFI_PASS[64];
    	char SERVER_URL[255];
    } SETTINGS_STRUCT;

#endif
