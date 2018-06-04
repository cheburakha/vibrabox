#include "sdkconfig.h"
#include "esp_system.h"
#include "esp_spi_flash.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include <rom/rtc.h>

#include "helper.h"
#include "settings.h"


void deviceInfo() {
	// Print chip information
	esp_chip_info_t chip_info;
	esp_chip_info(&chip_info);
	systemlog(
		"This is ESP32 chip, CPU cores: [%d], Silicon revision: [%d]\nWireless is: WiFi%s%s",
		chip_info.cores,
		chip_info.revision,
		(chip_info.features & CHIP_FEATURE_BT) ? "/BT" : "",
		(chip_info.features & CHIP_FEATURE_BLE) ? "/BLE" : ""
	);
	systemlog(
		"ESP-IDF version: [%s]\nMemory: [%d] MB %s flash",
		esp_get_idf_version(),
		spi_flash_get_chip_size() / (1024 * 1024),
		(chip_info.features & CHIP_FEATURE_EMB_FLASH) ? "embedded" : "external"
	);
}

void deviceRestart() {
	systemlog_warn("Restarting now ...");
	fflush(stdout);
	esp_restart();
}

void deviceGetResetReason(const int CPU_CORE, char* dst_string) {
	dst_string[0] = '\0';	// clear string
	if(CPU_CORE != 0 && CPU_CORE != 1) return;
	switch( rtc_get_reset_reason(CPU_CORE) ) {
		case 1: strcpy(dst_string, "POWERON_RESET"); break;          /**<1, Vbat power on reset*/
		case 3: strcpy(dst_string, "SW_RESET"); break;               /**<3, Software reset digital core*/
		case 4: strcpy(dst_string, "OWDT_RESET"); break;             /**<4, Legacy watch dog reset digital core*/
		case 5: strcpy(dst_string, "DEEPSLEEP_RESET"); break;        /**<5, Deep Sleep reset digital core*/
		case 6: strcpy(dst_string, "SDIO_RESET"); break;             /**<6, Reset by SLC module, reset digital core*/
		case 7: strcpy(dst_string, "TG0WDT_SYS_RESET"); break;       /**<7, Timer Group0 Watch dog reset digital core*/
		case 8: strcpy(dst_string, "TG1WDT_SYS_RESET"); break;       /**<8, Timer Group1 Watch dog reset digital core*/
		case 9: strcpy(dst_string, "RTCWDT_SYS_RESET"); break;       /**<9, RTC Watch dog Reset digital core*/
		case 10: strcpy(dst_string, "INTRUSION_RESET"); break;       /**<10, Instrusion tested to reset CPU*/
		case 11: strcpy(dst_string, "TGWDT_CPU_RESET"); break;       /**<11, Time Group reset CPU*/
		case 12: strcpy(dst_string, "SW_CPU_RESET"); break;          /**<12, Software reset CPU*/
		case 13: strcpy(dst_string, "RTCWDT_CPU_RESET"); break;      /**<13, RTC Watch dog Reset CPU*/
		case 14: strcpy(dst_string, "EXT_CPU_RESET"); break;         /**<14, for APP CPU, reseted by PRO CPU*/
		case 15: strcpy(dst_string, "RTCWDT_BROWN_OUT_RESET"); break;/**<15, Reset when the vdd voltage is not stable*/
		case 16: strcpy(dst_string, "RTCWDT_RTC_RESET"); break;      /**<16, RTC Watch dog reset digital core and rtc module*/
		default: strcpy(dst_string, "NO_MEAN");
	}
}


// Pseudo-Globally Unique Identifier generation
char* Strings_GeneratePseudoGUID() {
	// Taken from:
	// https://stackoverflow.com/questions/7399069/how-to-generate-a-guid-in-c

	static char GUID[40];

	srand (clock());	// generate random numbers with seed based on cpu clocks

	char *szTemp = "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx";	// mask, 36 symbols
	char *szHex = "0123456789ABCDEF-";	// possible symbols vocabulary
	int nLen = strlen (szTemp);

	for (int t=0; t<nLen+1; t++) {
	    int r = rand () % 16;
	    char c = ' ';

	    switch (szTemp[t]) {
	        case 'x' : { c = szHex [r]; } break;
	        case 'y' : { c = szHex [(r & 0x03) | 0x08]; } break;
	        case '-' : { c = '-'; } break;
	        case '4' : { c = '4'; } break;
	    }

	    GUID[t] = ( t < nLen ) ? c : 0x00;
	}
	// printf ("Generated GUID is: %s\r\n", GUID);
	return GUID;
}

// Forms a json item string from array's items
int Strings_PackArrayIntoField(char* outstring, int buflen, float* array, int arrcount) {
	// value is bytes written
	int written = snprintf(outstring, buflen, "[");
	for(int iter = 0; iter <= arrcount - 1; iter++) {
		written += snprintf(
			outstring + written,// pointer where start to append
			buflen - written,	// length that remains available
			"%.2f,",			// append value and divider beside the last item
			array[iter]
		);
	}
	written += snprintf(outstring + written, buflen - written, "%.2f]", array[arrcount]);
    return written;
}

int Strings_ToInt(char* src) {
	int result = 0, puiss = 1;
	while (('-' == (*src)) || ((*src) == '+')) {
		if (*src == '-') puiss = puiss * -1;
		src++;
	}
	while ((*src >= '0') && (*src <= '9')) {
		result = (result * 10) + ((*src) - '0');
		src++;
	}
	return 0;
}

void printCompilerTypesInfo() {
	printf("Size of [int] is: %d\n", 	(int) sizeof(int) );
	printf("Size of [float] is: %d\n", 	(int) sizeof(float) );
	printf("Size of [char] is: %d\n", 	(int) sizeof(char) );
	printf("Size of [file stream pointer] is: %d\n", (int) sizeof(FILE*) );
}
