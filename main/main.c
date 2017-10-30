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

#include <time.h>
#include <sys/time.h>
#include "apps/sntp/sntp.h"
#include "app_helper.h"
#include "mqtt.h"
#include "MPU6050.h"
#include "FFT.h"


// Variables for system time handling
time_t rawtime_now = 0;
char strftime_buf[64];
struct tm timeinfo = { 0 };
int retry = 0;
const int retry_count = 10;

float FFT_buffer[5000];

// Variables for Wi-Fi stack handling
static EventGroupHandle_t wifi_event_group;
const static int CONNECTED_BIT = BIT0;

BaseType_t xReturned;
static TaskHandle_t xTickerTask = NULL;
static TaskHandle_t xCycleTask = NULL;

char send_msg[4000];
char buffer[12];
const char divider_string[] = ","; // or ';'
unsigned char iterator = 0,
	amount = 100;

int16_t acceleration_raw[3];

static float ax_buffer[100],
			 ay_buffer[100],
			 az_buffer[100];


int inner_amount = 0;

void append_and_shift_FFT() {
	int inner_iter;
	// Shift array to right at 100
	if(inner_amount >= 100) {
		for(inner_iter = 0; inner_iter < inner_amount; inner_iter++) {
			if(inner_iter <= 4900) FFT_buffer[inner_iter + 100] = FFT_buffer[inner_iter];
		}
	}
	// Append new values
	for(inner_iter = 0; inner_iter < 100; inner_iter++) {
		FFT_buffer[inner_iter] = ax_buffer[inner_iter];
	}
	if(inner_amount <= 4900) inner_amount += 100;
}

// 'static' for inner linkage during compilation
static void send_cycle(void *pvParameters) {
	printf("Cycle task started!\n");
	// Receive MQTT sending object
	mqtt_client *client = (mqtt_client *)pvParameters;
	while(true) {
		printf("\n");
		printf("Free memory is: %d\n", esp_get_free_heap_size());

		// Append time and gain accelerations
		printf("Creating message..\n");
		send_msg[0] = 0;// clear string
		strcat(send_msg, "{\"data_t\":[");
		for(iterator = 0; iterator < 100; iterator++) {
			// Print acceleration values in milligs
			readAccelData(acceleration_raw);
			time(&rawtime_now);
			
			ax_buffer[iterator] = (float) (acceleration_raw[0] * (2.0/32768.0));
			ay_buffer[iterator] = (float) (acceleration_raw[1] * (2.0/32768.0));
			az_buffer[iterator] = (float) (acceleration_raw[2] * (2.0/32768.0));

			snprintf(buffer, 12, "%ld", rawtime_now);
			strcat(send_msg, buffer);
			if(iterator != amount-1) strcat(send_msg, divider_string);
		}
		strcat(send_msg, "],");

		// Append acceleration_x
		strcat(send_msg, "\"data_x\":[");
		for(iterator = 0; iterator < 100; iterator++) {
			// printf("iter: %d ", iterator);
			snprintf(buffer, 9, "%f", ax_buffer[iterator]);
			strcat(send_msg, buffer);
			if(iterator != amount-1) strcat(send_msg, divider_string);
		}
		strcat(send_msg, "],");

		// Append acceleration_y
		strcat(send_msg, "\"data_y\":[");
		for(iterator = 0; iterator < 100; iterator++) {
			// printf("iter: %d ", iterator);
			snprintf(buffer, 9, "%f", ay_buffer[iterator]);
			strcat(send_msg, buffer);
			if(iterator != amount-1) strcat(send_msg, divider_string);
		}
		strcat(send_msg, "],");

		// Append acceleration_y
		strcat(send_msg, "\"data_z\":[");
		for(iterator = 0; iterator < 100; iterator++) {
			// printf("iter: %d ", iterator);
			snprintf(buffer, 9, "%f", az_buffer[iterator]);
			strcat(send_msg, buffer);
			if(iterator != amount-1) strcat(send_msg, divider_string);
		}
		strcat(send_msg, "]}");

		// Calculate FFT
		append_and_shift_FFT();

		mqtt_publish(client, MQTT_ROOM, send_msg, strlen(send_msg), 0, 0);

		// printf("Waiting a half second..\n");
		// vTaskDelay(500 / portTICK_PERIOD_MS);
	}
}


void connected_cb(void *self, void *params) {
    // mqtt_subscribe(client, MQTT_ROOM, 0);
    // mqtt_publish(client, MQTT_ROOM, "howdy!", 6, 0, 0);
    printf("Connected to MQTT broker!\n");
	if(xCycleTask == NULL) {
    	printf("Creating main cycle task..\n");
		xReturned = xTaskCreatePinnedToCore(&send_cycle, "send_cycle_0", 1024 * 2, self, 4, &xCycleTask, 1);
	} else {
		printf("Resuming a cycle task..\n");
		vTaskResume(xCycleTask);
	}
}

void disconnect_cb(void *self, void *params) {
	printf("Disconnecting..\n");
	if(xCycleTask != NULL) {
		printf("Pausing a cycle task..\n");
		vTaskSuspend(xCycleTask);
		vTaskDelay(1000 / portTICK_RATE_MS);
	}
}


void subscribe_cb(void *self, void *params) {
	// printf("[APP] Subscribe ok, test publish msg\n");
	// mqtt_client *client = (mqtt_client *)self;
	// mqtt_publish(client, MQTT_ROOM, "abcde", 5, 0, 0);
}

void reconnect_cb(void *self, void *params) {}
void publish_cb(void *self, void *params) {}

void data_cb(void *self, void *params) {
	// mqtt_client *client = (mqtt_client *)self;
	// mqtt_event_data_t *event_data = (mqtt_event_data_t *)params;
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
	// printf(
	// 	"[APP] Publish data[%d/%d bytes]\n",
	// 	event_data->data_length + event_data->data_offset,
	// 	event_data->data_total_length
	// );
	// data);
	// free(data);
}

mqtt_settings mqtt_client_settings = {
	.host = MQTT_HOST,
	.port = MQTT_PORT, // unencrypted
	.client_id = "mqtt_client_id",
	.username = "esp32login",
	.password = "esp32pass",
	.clean_session = 0,
	.keepalive = 60,
	.auto_reconnect = true,
	.lwt_topic = "/lwt",
	.lwt_msg = "offline",
	.lwt_qos = 0,
	.lwt_retain = 0,
	.connected_cb = connected_cb,
	.disconnect_cb = disconnect_cb,
	// .reconnect_cb = reconnect_cb,
	.subscribe_cb = subscribe_cb,
	.publish_cb = publish_cb,
	.data_cb = data_cb
};


static void init_time_system() {
    printf("Initializing SNTP..\n");
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, SNTP_HOST);
    sntp_init();
    // wait for time to be set
    while(timeinfo.tm_year < (2016 - 1900) && ++retry < retry_count) {
        printf("Waiting for system time to be set... (%d/%d)\n", retry, retry_count);
        vTaskDelay(2000 / portTICK_PERIOD_MS);
        time(&rawtime_now);
        localtime_r(&rawtime_now, &timeinfo);
    }
    // Set timezone to Yekaterinburg
    setenv("TZ", "Asia/Yekaterinburg", 1);
    tzset();
	// time(&rawtime_now);
	// localtime_r(&rawtime_now, &timeinfo);
	// strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
	// printf("The current date/time in Yekaterinburg is: %s\n", strftime_buf);
}

static esp_err_t wifi_event_handler(void *ctx, system_event_t *event) {
	switch(event->event_id) {
		case SYSTEM_EVENT_STA_START:
			esp_wifi_connect();
			break;
		case SYSTEM_EVENT_STA_GOT_IP:
			xEventGroupSetBits(wifi_event_group, CONNECTED_BIT);

			init_time_system();
			sensorStart();

			// Start MQTT server
			mqtt_start(&mqtt_client_settings);
			break;
		case SYSTEM_EVENT_STA_DISCONNECTED:
			/* This is a workaround as ESP32 WiFi libs don't currently
			   auto-reassociate. */
			esp_wifi_connect();
			// mqtt_stop();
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
