#include "freertos/event_groups.h"

#ifndef APPTIME_H_
    #define APPTIME_H_

	long long whatTicksSinceStart();
	void applyTimezone();

	time_t whatCurrentUnixTimeIs();
	long double whatCurrentMilliTimeIs();

	char* getDateByMask(/* char* mask */);
	void initTimeSystem(EventGroupHandle_t* wifi_events, EventGroupHandle_t* sntp_events);

#endif
