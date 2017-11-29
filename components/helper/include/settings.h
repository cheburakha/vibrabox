#ifndef SETTINGS_H_
    #define SETTINGS_H_

	// Connection settings
	// #define CONFIG_WIFI_SSID "jet"
	// #define CONFIG_WIFI_PASSWORD "87654jet"
	#define CONFIG_WIFI_SSID "TheCisco3000"
	#define CONFIG_WIFI_PASSWORD "k034782k"
	
	#define SNTP_HOST "pool.ntp.org"
	#define SNTP_RETRY_COUNT 20

	// Sending settings
	#define USE_MQTT true
	#define HOST_IP "5.9.57.162" 	// or "10.66.81.250"
	#define MQTT_PORT 1883  		// unencrypted, 8883 for encrypted
	#define MQTT_ROOM_PREFIX "/neuroautomatica/"
	#define TCPServerPort 8080

#endif
