#ifndef WIFI_H_
    #define WIFI_H_

	#include "freertos/FreeRTOS.h"
	#include "freertos/event_groups.h"

	typedef struct {
		char ssid[32];
    	char pass[64];
		EventGroupHandle_t events;	// stack events handling
	} WIFI_CONTROLS_STRUCT;

#endif
