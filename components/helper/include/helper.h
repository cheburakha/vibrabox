// Common UNIX-libs
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h> // or #include <types.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

// ESP-specific libs
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_spi_flash.h"
#include "esp_event_loop.h"
#include "esp_wifi.h"
#include "esp_attr.h"
#include "esp_sleep.h"
#include "nvs_flash.h"
#include "nvs.h"

// FreeRTOS libs
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"

// Lightweight IP stack
#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/dns.h"
#include "lwip/netdb.h"

#ifndef HELPER_H_
    #define HELPER_H_

	// MATH - MIN/MAX/ABS etc. macros
	#define MIN(a,b)			((a<b)?(a):(b))
	#define MAX(a,b)			((a>b)?(a):(b))
	#define ABS(x)				((x>0)?(x):(-x))
	#define sq(x) ((x)*(x))
	#define constrain(amt,low,high) ((amt)<(low)?(low):((amt)>(high)?(high):(amt)))

	// MATH - constants
    #define M_PI 	3.14159265358979323846
	#define PI		3.14159265359
	#define twoPi 	6.28318531
	#define fourPi 	12.56637061

	// System
    #define MS_IN_US 1000 // milliseconds in microseconds

	// Helpful functions
    void delay_in_ms(int amount);
    void deviceInfo();
    void deviceRestart();
    char* pseudo_guid_generator();

#endif
