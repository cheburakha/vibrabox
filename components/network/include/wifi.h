#ifndef WIFI_H_
    #define WIFI_H_

	#include "freertos/FreeRTOS.h"

	typedef struct {
		char ssid[32];
    	char pass[64];
	} WIFI_S;

#endif
