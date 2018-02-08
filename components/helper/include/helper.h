// Common UNIX-libs
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h> // or #include <types.h>
#include <stddef.h>
#include <string.h>

// ESP-specific libs
#include "esp_log.h"
#include "esp_event_loop.h" // ESP_ERROR_CHECK etc
#include "esp_attr.h"       // IRAM/DRAM attributes

#ifndef HELPER_H_
    #define HELPER_H_

    #define SYSTEM_LOGGING true

    // ANSI CONSOLE OUTPUT COLORS
    #define ANSI_COLOR_RED     "\x1b[31m"
    #define ANSI_COLOR_GREEN   "\x1b[32m"
    #define ANSI_COLOR_YELLOW  "\x1b[33m"
    #define ANSI_COLOR_BLUE    "\x1b[34m"
    #define ANSI_COLOR_MAGENTA "\x1b[35m"
    #define ANSI_COLOR_CYAN    "\x1b[36m"
    #define ANSI_COLOR_RESET   "\x1b[0m"

    #define systemlog(format, ... ) 		if(SYSTEM_LOGGING) printf( "[SYSTEM] " format "\n", ##__VA_ARGS__)
    #define systemlog_success(format, ... ) if(SYSTEM_LOGGING) printf(ANSI_COLOR_GREEN "[SYSTEM] " format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_warn(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_YELLOW "[SYSTEM] " format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_error(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_RED "[SYSTEM] " format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_ramleft() 			if(SYSTEM_LOGGING) printf(ANSI_COLOR_MAGENTA "[SYSTEM] Free memory: %d bytes" ANSI_COLOR_RESET "\n", esp_get_free_heap_size())

    #define COUNT(x) (int) (sizeof(x) / sizeof((x)[0]))

	// System
    #define MS_IN_US 1000 // milliseconds in microseconds
	#define CONNECTED_BIT BIT0

	// Helpful functions
    void delay_in_ms(int amount);
    void deviceInfo();
    void deviceRestart();

    char* StringlibGeneratePseudoGUID();
    int StringlibPackArrayIntoField();

#endif
