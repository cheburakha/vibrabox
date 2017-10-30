// // Common UNIX-libs
// #include <stdio.h>
// #include <stdint.h>
// #include <stddef.h>
// #include <string.h>
// #include <math.h>

// // ESP-specific libs
// #include "sdkconfig.h"
// #include "esp_log.h"
// #include "esp_system.h"
// #include "esp_spi_flash.h"
// #include "esp_event_loop.h"
// #include "esp_wifi.h"
// #include "esp_attr.h"
// #include "esp_sleep.h"
// #include "nvs_flash.h"

// // FreeRTOS libs
// #include "freertos/FreeRTOS.h"
// #include "freertos/task.h"
// #include "freertos/semphr.h"
// #include "freertos/queue.h"
// #include "freertos/event_groups.h"

// // Lightweight ip-stack
// #include "lwip/err.h"
// #include "lwip/sockets.h"
// #include "lwip/dns.h"
// #include "lwip/netdb.h"

// // Real-time libs
// #include <time.h>
// #include <sys/time.h>
// #include "apps/sntp/sntp.h"

// // Other libs
// #include <driver/i2c.h>
// #include "mqtt.h"
// // #include "ccan_json.h"


#ifndef APP_HELPER_H_
    #define APP_HELPER_H_

    #define M_PI 3.14159265358979323846
    #define MS_IN_US 1000 // milliseconds in microseconds

    #define CONFIG_WIFI_SSID "jet"
    #define CONFIG_WIFI_PASSWORD "87654jet"

    #define SNTP_HOST "pool.ntp.org"

    #define MQTT_HOST "10.66.80.178"
    #define MQTT_PORT 1883  // unencrypted, 8883 for encrypted
    #define MQTT_ROOM "/sensoroom"


    void delay_in_ms(int amount);

    void deviceInfo();
    void deviceRestart();

#endif
