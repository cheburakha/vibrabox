// Commons are here
#include "helper_functions.h"

#include "FFT.h"
#include "MPU6050.h"
// #include "MPU9150.h"
// #include "MPU9250.h"


/* FreeRTOS event group to signal when we are connected & ready to make a request */
static EventGroupHandle_t wifi_event_group;
mqtt_client *esp32_mqtt_client_object;

/* The event group allows multiple bits for each event,
   but we only care about one event - are we connected
   to the AP with an IP? */
const static int CONNECTED_BIT = BIT0;
static esp_err_t wifi_event_handler(void *ctx, system_event_t *event);

// Start sensor and pass MQTT client object into it
static void sensor_task(void* arg) {
	printf("Starting sensor stack task..\n");
	sensorStart(esp32_mqtt_client_object);
}

void connected_cb(void *self, void *params) {
	printf("connected to mosquitto!\n");

	esp32_mqtt_client_object = (mqtt_client *)self;
	mqtt_subscribe(esp32_mqtt_client_object, MQTT_ROOM, 0);

	mqtt_publish(esp32_mqtt_client_object, MQTT_ROOM, "esp32 online", 14, 0, 0);
	// args: client object, topic, message, lenngth of message, QOS-flasg, retain-flag

	// Spawn task that should handle sensor driving with 8kb of stack
	xTaskCreate(sensor_task, "sensor_task_1", 1024 * 16, (void* ) 1, 10, NULL);
}

void disconnected_cb(void *self, void *params) {
	printf("disconnected from mosquitto D:\n");
}

void reconnect_cb(void *self, void *params) {}

void subscribe_cb(void *self, void *params) {
	printf("Subscribe ok, test publish msg");
	esp32_mqtt_client_object = (mqtt_client *)self;
	// mqtt_publish(esp32_mqtt_client_object, MQTT_ROOM, "abcde", 5, 0, 0);
}

void publish_cb(void *self, void *params) {}

void data_cb(void *self, void *params) {
	// mqtt_client *client = (mqtt_client *)self;
	// esp32_mqtt_client_object = (mqtt_client *)self;
	// mqtt_event_data_t *event_data = (mqtt_event_data_t *)params;
	// if(event_data->data_offset == 0) {
	// 	char *topic = malloc(event_data->topic_length + 1);
	// 	memcpy(topic, event_data->topic, event_data->topic_length);
	// 	topic[event_data->topic_length] = 0;
	// 	// printf("Publish topic: %s", topic);
	// 	free(topic);
	// }
	// char *data = malloc(event_data->data_length + 1);
	// memcpy(data, event_data->data, event_data->data_length);
	// data[event_data->data_length] = 0;
	// printf(
	// 	"Publish data[%d/%d bytes]",
	// 	event_data->data_length + event_data->data_offset,
	// 	event_data->data_total_length
	// );
	// data);
	// free(data);
}

mqtt_settings settings = {
	.host = MQTT_HOST, // or hostname like "test.mosquitto.org",
	.port = MQTT_PORT,
	.client_id = "esp32_sensor",
	.username = "",
	.password = "",
	.clean_session = 0,
	.keepalive = 120,
	.lwt_topic = "/lwt",   // last will and testament - do something in case of accident disconnect
	.lwt_msg = "esp32 is offline",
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
            printf("wi-fi started\n");
            esp_wifi_connect();
            break;
        case SYSTEM_EVENT_STA_GOT_IP:
            printf("connected to wi-fi network\n");
            xEventGroupSetBits(wifi_event_group, CONNECTED_BIT);

            printf("starting mqtt..\n");
            mqtt_start(&settings);

            // printf("Stopping the Wi-Fi..\n");
        	// ESP_ERROR_CHECK( esp_wifi_stop() );
            break;
        case SYSTEM_EVENT_STA_DISCONNECTED:
            /* This is a workaround as ESP32 WiFi libs don't currently
        	   auto-reassociate. */
        	printf("wi-fi disconnected!\n");
            esp_wifi_connect();
            mqtt_stop();
            xEventGroupClearBits(wifi_event_group, CONNECTED_BIT);
            break;
        default:
            break;
    }
    return ESP_OK;
}

void app_main() {

	printf("Vibrabox\n");

	printf("Initializing flash\n");
	ESP_ERROR_CHECK( nvs_flash_init() );

	printf("TCP/IP stack\n");
	tcpip_adapter_init();

	printf("Initializing wi-fi\n");
    wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK( esp_event_loop_init(wifi_event_handler, NULL) );
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK( esp_wifi_init(&cfg) );
    ESP_ERROR_CHECK( esp_wifi_set_storage(WIFI_STORAGE_RAM) );
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = CONFIG_WIFI_SSID,
            .password = CONFIG_WIFI_PASSWORD,
        },
    };

    printf("Setting WiFi configuration SSID %s...\n", wifi_config.sta.ssid);
    ESP_ERROR_CHECK( esp_wifi_set_mode(WIFI_MODE_STA) );
    ESP_ERROR_CHECK( esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config) );
    ESP_ERROR_CHECK( esp_wifi_start() );
}
