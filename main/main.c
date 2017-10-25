// Commons are here
// #include "helper_functions.h"

// #include "FFT.h"
// #include "MPU9150.h"
// #include "MPU9250.h"

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "esp_wifi.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "esp_event_loop.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"

#include "lwip/sockets.h"
#include "lwip/dns.h"
#include "lwip/netdb.h"

#include "mqtt.h"
#include "MPU6050.h"

#define CONFIG_WIFI_SSID "jet"
#define CONFIG_WIFI_PASSWORD "87654jet"

#define SNTP_HOST "pool.ntp.org"

// #define MQTT_HOST "10.66.80.159"
#define MQTT_HOST "10.66.81.210"
#define MQTT_PORT 1883  // unencrypted, 8883 for encrypted
#define MQTT_ROOM "/sensoroom"

// length is 200
#define MQTT_BLANK_MSG "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"

static EventGroupHandle_t wifi_event_group;
const static int CONNECTED_BIT = BIT0;

mqtt_client *esp_mqtt_client;
bool mqtt_connected = false;
int iterator;

void connected_cb(void *self, void *params) {
	mqtt_connected = true;

	esp_mqtt_client = (mqtt_client *)self;
	mqtt_subscribe(esp_mqtt_client, MQTT_ROOM, 0);
	mqtt_publish(esp_mqtt_client, MQTT_ROOM, "howdy!", 6, 0, 0);

	for(iterator = 0; iterator < 1000; iterator++) {
		printf("\niteration %d\n", iterator);
		printf("RAM free: %d\n", esp_get_free_heap_size());

		if(mqtt_connected) {
			printf("Sending via MQTT...\n");
			mqtt_publish(esp_mqtt_client, MQTT_ROOM, MQTT_BLANK_MSG, 200, 0, 0);
		} else {
			printf("MQTT is not connected! Escaping..\n");
			break;
		}

		printf("sleeping for a three seconds..\n");
		vTaskDelay(3*1000 / portTICK_PERIOD_MS);
	}
}

void disconnected_cb(void *self, void *params) {
	mqtt_connected = false;
	printf("Disconnected from broker!\n");
	printf("Waiting..\n");
	vTaskDelay(5*1000 / portTICK_PERIOD_MS);


}

void reconnect_cb(void *self, void *params) {}

void subscribe_cb(void *self, void *params) {
	printf("[APP] Subscribe ok, test publish msg\n");
	esp_mqtt_client = (mqtt_client *)self;
	mqtt_publish(esp_mqtt_client, MQTT_ROOM, "abcde", 5, 0, 0);
}

void publish_cb(void *self, void *params) {}

void data_cb(void *self, void *params) {
	esp_mqtt_client = (mqtt_client *)self;
	mqtt_event_data_t *event_data = (mqtt_event_data_t *)params;

	// if(event_data->data_offset == 0) {
	//     char *topic = malloc(event_data->topic_length + 1);
	//     memcpy(topic, event_data->topic, event_data->topic_length);
	//     topic[event_data->topic_length] = 0;
	//     printf("[APP] Publish topic: %s\n", topic);
	//     free(topic);
	// }

	// char *data = malloc(event_data->data_length + 1);
	// memcpy(data, event_data->data, event_data->data_length);
	// data[event_data->data_length] = 0;
	printf(
		"[APP] Publish data[%d/%d bytes]\n",
		event_data->data_length + event_data->data_offset,
		event_data->data_total_length
	);
	// data);
	// free(data);
}

mqtt_settings settings = {
	.host = MQTT_HOST,
#if defined(CONFIG_MQTT_SECURITY_ON)
	.port = 8883, // encrypted
#else
	.port = 1883, // unencrypted
#endif
	.client_id = "mqtt_client_id",
	.username = "esp32login",
	.password = "esp32pass",
	.clean_session = 0,
	.keepalive = 60,
	.lwt_topic = "/lwt",
	.lwt_msg = "offline",
	.lwt_qos = 0,
	.lwt_retain = 0,
	.connected_cb = connected_cb,
	.disconnected_cb = disconnected_cb,
	// .reconnect_cb = reconnect_cb,
	.subscribe_cb = subscribe_cb,
	.publish_cb = publish_cb,
	.data_cb = data_cb
};



static esp_err_t wifi_event_handler(void *ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(wifi_event_group, CONNECTED_BIT);

			// Init buffer strings
			char id_buffer_str[12];
			char id_string[5];
			// Empty buffer strings
			id_buffer_str[0] = 0;
			id_string[0] = 0;
			// Create new unique id
			strcat(id_buffer_str, "esp32-");
			snprintf(id_string, 6, "%d", (int)esp_random() );
			strcat(id_buffer_str, id_string);
			// Assign client id to generated one
			// settings.client_id = id_buffer_str;
			printf("New client id is: %s\n", id_buffer_str);

			// Start MQTT server
			mqtt_start(&settings);

			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			/* This is a workaround as ESP32 WiFi libs don't currently
			   auto-reassociate. */
			esp_wifi_connect();
			mqtt_stop();
			xEventGroupClearBits(wifi_event_group, CONNECTED_BIT);
			break;
		default:
			break;
	}
	return ESP_OK;
}

static void wifi_conn_init(void) {
	wifi_event_group = xEventGroupCreate();
	ESP_ERROR_CHECK(esp_event_loop_init(wifi_event_handler, NULL));
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
	wifi_config_t wifi_config = {
		.sta = {
			.ssid = CONFIG_WIFI_SSID,
			.password = CONFIG_WIFI_PASSWORD,
		},
	};
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	printf("start the WIFI SSID:[%s] password:[%s]\n", CONFIG_WIFI_SSID, "******");
	ESP_ERROR_CHECK(esp_wifi_start());
}

void app_main() {
	printf("[APP] Startup..\n");
	printf("[APP] Free memory: %d bytes\n", esp_get_free_heap_size());

	nvs_flash_init();
	tcpip_adapter_init();
	wifi_conn_init();
}
