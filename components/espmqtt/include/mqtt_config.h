#ifndef _MQTT_CONFIG_H_
	#define _MQTT_CONFIG_H_
	#include "sdkconfig.h"
	#include <stdio.h>

	#define CONFIG_MQTT_PROTOCOL_311 1
	#define CONFIG_MQTT_PRIORITY 5
	#define CONFIG_MQTT_LOG_ERROR_ON
	#define CONFIG_MQTT_LOG_WARN_ON
	#define CONFIG_MQTT_LOG_INFO_ON
	#define CONFIG_MQTT_RECONNECT_TIMEOUT 60

	#define CONFIG_MQTT_TASK_STACK_SIZE 6144
	#define CONFIG_MQTT_SENDING_TASK_STACK_SIZE 32768
	#define CONFIG_MQTT_QUEUE_BUFFER_SIZE_WORD 8192
	#define CONFIG_MQTT_BUFFER_SIZE_BYTE 8192

	#define CONFIG_MQTT_MAX_HOST_LEN 64
	#define CONFIG_MQTT_MAX_CLIENT_LEN 42
	#define CONFIG_MQTT_MAX_USERNAME_LEN 32
	#define CONFIG_MQTT_MAX_PASSWORD_LEN 32
	#define CONFIG_MQTT_MAX_LWT_TOPIC 32
	#define CONFIG_MQTT_MAX_LWT_MSG 32

	#define mqtt_error(format, ... ) printf( "[MQTT ERROR] " format "\n", ##__VA_ARGS__)
	#define mqtt_warn(format, ... ) printf( "[MQTT WARN] " format "\n", ##__VA_ARGS__)
	#define mqtt_info(format, ... ) printf( "[MQTT INFO] " format "\n", ##__VA_ARGS__)


#endif
