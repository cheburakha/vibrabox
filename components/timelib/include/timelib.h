#include "freertos/event_groups.h"

#ifndef TIMELIB_H_
    #define TIMELIB_H_

	long long TicksSinceStart();
	void applyTimezone();

	time_t CurrentUnixTime();
	long double CurrentMSTime();

	char* getDateByMask(/* char* mask */);
	void initTimeSystem(EventGroupHandle_t* system_events);

#endif
