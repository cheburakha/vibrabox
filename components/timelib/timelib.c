// Real-time libs
#include <time.h>
#include <sys/time.h>
#include "apps/sntp/sntp.h"

#include "helper.h"
#include "settings.h"
#include "timelib.h"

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

// Updates current time and returns in unix time format
time_t whatCurrentUnixTimeIs() {
	time(&unixtime_now);
	localtime_r(&unixtime_now, &timeinfo);
	return unixtime_now;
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

// Outputs current UTC date in yyyymmdd format
char* getDateByMask(/* char* mask */) {
	static char output_string[16];
	snprintf(output_string, sizeof(output_string), "%02d%02d%ld", (int) (timeinfo.tm_mday), (int) (timeinfo.tm_mon+1), (long) (timeinfo.tm_year + 1900));
	return output_string;
}

// Load current time from SNTP server when connected to wi-fi network
void initTimeSystem(EventGroupHandle_t* system_events) {
	if( (xEventGroupGetBits(*system_events) & SNTP_GAIN_BIT) != 0 ) return;

	systemlog_warn("Initializing SNTP ...");
	sntp_setoperatingmode(SNTP_OPMODE_POLL);
	sntp_setservername(0, DEFAULT_SNTP_HOST);
	sntp_init();

	// HACK: KOSTYL TM, not mine - wait for time to be set
	int sntp_attemp = 0;
	while(timeinfo.tm_year < (2016 - 1900) && ++sntp_attemp < DEFAULT_SNTP_RETRY_COUNT) {
		systemlog("Waiting for time to be set... [%d/%d]", sntp_attemp, DEFAULT_SNTP_RETRY_COUNT);
		// Update global UNIX time, update global local time and assign to synced UNIX time
		unixtime_synced = whatCurrentUnixTimeIs();
		ticks_when_synced = whatTicksSinceStart();
		vTaskDelay(1000 / portTICK_RATE_MS);
	}
	// No TZ specified for now
	// applyTimezone();
	systemlog_success("Time gained, today is: [%s]", getDateByMask());
	xEventGroupSetBits(*system_events, SNTP_GAIN_BIT);
}
