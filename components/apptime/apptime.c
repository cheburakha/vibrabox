// Real-time libs
#include <time.h>
#include <sys/time.h>
#include "apps/sntp/sntp.h"

#include "apptime.h"
#include "helper.h"
#include "settings.h"

// Variables for system time handling
time_t  unixtime_now = 0,
		unixtime_synced = 0;

struct tm timeinfo = { 0 };
char strftime_buf[64];
long long ticks_when_synced = 0; 


long long whatTicksSinceStart() {
	long long start_ticks = xTaskGetTickCount();
	return start_ticks;
}

// Switch timezone and gain localtime structure
void applyTimezone() {
	// Set timezone to Yekaterinburg
	setenv("TZ", "Asia/Yekaterinburg", 1);
	tzset();

	time(&unixtime_now);
	localtime_r(&unixtime_now, &timeinfo);
	unixtime_synced = unixtime_now;
	ticks_when_synced = whatTicksSinceStart();

	strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
	printf("The current date/time in Yekaterinburg is: %s\n", strftime_buf);
}


// Load current time from SNTP server when connected to wi-fi network
void initTimeSystem() {
	int sntp_retry = 0;

	// EventGroupHandle_t connect_event_group = (EventGroupHandle_t *) wifi_events;
	// xEventGroupWaitBits(connect_event_group, CONNECTED_BIT, false, true, portMAX_DELAY);

	printf("Initializing SNTP..\n");
	sntp_setoperatingmode(SNTP_OPMODE_POLL);
	sntp_setservername(0, SNTP_HOST);
	sntp_init();

	// HACK: KOSTYL TM, not mine - wait for time to be set
	while(timeinfo.tm_year < (2016 - 1900) && ++sntp_retry < SNTP_RETRY_COUNT) {
		printf("Waiting for system time to be set... (%d/%d)\n", sntp_retry, SNTP_RETRY_COUNT);
		
		time(&unixtime_now);
		ticks_when_synced = whatTicksSinceStart();
		unixtime_synced = unixtime_now;
		localtime_r(&unixtime_now, &timeinfo);
		
		vTaskDelay(2000 / portTICK_RATE_MS);
	}
}


// Receive calculated current unix time + milliseconds from ticks
long double whatCurrentMilliTimeIs() {
	// Check if we did synced with SNTP
	if(!ticks_when_synced) {
		time(&unixtime_synced);					// gain current unix time in seconds
		ticks_when_synced = xTaskGetTickCount();// gain system uptime in milliseconds
	}

	// HACK - doesn't work properly
	// struct timeval tv_now;
	// gettimeofday(&tv_now, NULL);
	// long ms = tv_now.tv_usec * 1000;

	return (unixtime_synced + (whatTicksSinceStart() - ticks_when_synced) / 1000.0);
}

