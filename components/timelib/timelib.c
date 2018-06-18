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
long long ticks_when_synced = 0;


long long TicksSinceStart() {
	long long start_ticks = xTaskGetTickCount();
	return start_ticks;
}

// Switch timezone and gain localtime structure
void applyTimezone() {
	char strftime_buf[64];
	// Set timezone to Yekaterinburg
	setenv("TZ", "UTC+3", 1);
	tzset();

	time(&unixtime_now);
	localtime_r(&unixtime_now, &timeinfo);
	unixtime_synced = unixtime_now;
	ticks_when_synced = TicksSinceStart();

	strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
	systemlog("The current date/time in Russia is: %s", strftime_buf);
}

// Updates current time and returns in unix time format
time_t CurrentUnixTime() {
	time(&unixtime_now);
	localtime_r(&unixtime_now, &timeinfo);
	return unixtime_now;
}

// Receive calculated current unix time + milliseconds from ticks
long double CurrentMSTime() {
	// Check if we did synced with SNTP
	if(!ticks_when_synced) {
		time(&unixtime_synced);					// gain current unix time in seconds
		ticks_when_synced = xTaskGetTickCount();// gain system uptime in milliseconds
	}
	return (unixtime_synced + (TicksSinceStart() - ticks_when_synced) / 1000.0);
}

// Outputs current UTC date in yyyymmdd format
char* getDateByMask(const char* mask) {
	static char output_string[16];
	snprintf(output_string, sizeof(output_string), mask, (int) (timeinfo.tm_mday), (int) (timeinfo.tm_mon+1), (long) (timeinfo.tm_year + 1900));
	return output_string;
}

// Load current time from SNTP server when connected to wi-fi network
// Also, synced SNTP persists between reloads after it synced and powered on (not between power-offs)
void initTimeSystem(EventGroupHandle_t* system_events) {
	EventBits_t current_bits = xEventGroupGetBits(*system_events);
	if( (current_bits & SNTP_GAIN_BIT) != 0 || (current_bits & SNTP_PERFORMING_BIT) != 0 ) return;
	else xEventGroupSetBits(*system_events, SNTP_PERFORMING_BIT);

	systemlog_warn("Initializing SNTP ...");
	sntp_setoperatingmode(SNTP_OPMODE_POLL);
	sntp_setservername(0, DEFAULT_SNTP_HOST);
	sntp_setservername(1, RUSSIAN_SNTP_HOST);
	sntp_init();

	// HACK: KOSTYL TM, not mine - wait for time to be set
	int sntp_attemp = 0;
	while(timeinfo.tm_year < (2016 - 1900) && ++sntp_attemp < DEFAULT_SNTP_RETRY_COUNT) {
		systemlog("Waiting for time to be set... [%d/%d]", sntp_attemp, DEFAULT_SNTP_RETRY_COUNT);
		// Update global UNIX time, update global local time and assign to synced UNIX time
		unixtime_synced = CurrentUnixTime();
		ticks_when_synced = TicksSinceStart();
		vTaskDelay(2000 / portTICK_RATE_MS);
		xEventGroupWaitBits(*system_events, WIFI_CONNECTED_BIT, false, true, portMAX_DELAY);
	}
	// No TZ specified for now
	// applyTimezone();
	systemlog_success("Time gained, today is: [%s]", getDateByMask("%02d/%02d/%ld"));
	xEventGroupSetBits(*system_events, SNTP_GAIN_BIT);
	xEventGroupClearBits(*system_events, SNTP_PERFORMING_BIT);
}
