#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_spi_flash.h"
#include "helper.h"

#include "settings.h"

// Lightweight IP stack
#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/dns.h"
#include "lwip/netdb.h"

void delay_in_ms(int amount) {
	ets_delay_us(amount*MS_IN_US);
}

void deviceInfo() {
	/* Print chip information */
	esp_chip_info_t chip_info;
	esp_chip_info(&chip_info);
	printf("This is ESP32 chip with %d CPU cores, WiFi%s%s, ",
	chip_info.cores,
	(chip_info.features & CHIP_FEATURE_BT) ? "/BT" : "",
	(chip_info.features & CHIP_FEATURE_BLE) ? "/BLE" : "");
	printf("silicon revision %d, ", chip_info.revision);
	printf("%dMB %s flash\n", spi_flash_get_chip_size() / (1024 * 1024),
	(chip_info.features & CHIP_FEATURE_EMB_FLASH) ? "embedded" : "external");
	// printf("Free memory: %d bytes", system_get_free_heap_size());
	// printf("SDK version: %s, Build time: %s", system_get_sdk_version(), BUID_TIME);
}

void deviceRestart() {
	printf("Restarting now ...\n");
	fflush(stdout);
	esp_restart();
}

// Pseudo-Globally Unique Identifier generation
char* StringlibGeneratePseudoGUID() {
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
int StringlibPackArrayIntoField(char* outstring, int buflen, float* array, int arrcount) {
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

void printCompilerTypesInfo() {
	printf("Size of [int] is: %d\n", 	(int) sizeof(int) );
	printf("Size of [float] is: %d\n", 	(int) sizeof(float) );
	printf("Size of [char] is: %d\n", 	(int) sizeof(char) );
	printf("Size of [file stream pointer] is: %d\n", (int) sizeof(FILE*) );
}
