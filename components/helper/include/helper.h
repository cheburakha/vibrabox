#ifndef HELPER_H_
    #define HELPER_H_

	// Common UNIX and esp-idf libs
	#include <stdio.h>
	#include <stdlib.h>
	#include <stdint.h>		// or #include <types.h>
	#include <stddef.h>
	#include <string.h>
	#include <limits.h>
	#include "esp_attr.h"	// IRAM/DRAM attributes

    #define SYSTEM_LOGGING true

    // ANSI CONSOLE OUTPUT COLORS
    #define ANSI_COLOR_RED     "\x1b[31m"
    #define ANSI_COLOR_GREEN   "\x1b[32m"
    #define ANSI_COLOR_YELLOW  "\x1b[33m"
    #define ANSI_COLOR_BLUE    "\x1b[34m"
    #define ANSI_COLOR_MAGENTA "\x1b[35m"
    #define ANSI_COLOR_CYAN    "\x1b[36m"
    #define ANSI_COLOR_RESET   "\x1b[0m"

    #define systemlog(format, ... ) 		if(SYSTEM_LOGGING) printf("[SYSTEM] " format "\n", ##__VA_ARGS__)
    #define systemlog_success(format, ... ) if(SYSTEM_LOGGING) printf(ANSI_COLOR_GREEN "[SYSTEM] " format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_warn(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_YELLOW "[SYSTEM] " format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_error(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_RED "[SYSTEM] " format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_ramleft() 			if(SYSTEM_LOGGING) printf(ANSI_COLOR_MAGENTA "[SYSTEM] RAM free: %d bytes" ANSI_COLOR_RESET "\n", esp_get_free_heap_size())

	#define WIFI_CONNECTED_BIT ( 1 << 0 )	// BIT_0
	#define SNTP_GAIN_BIT ( 1 << 1 )
	#define SPACE_ENOUGH_BIT ( 1 << 2 )
	#define BIT_3 ( 1 << 3 )
	#define BIT_4 ( 1 << 4 )
	// #define CONNECTED_BIT BIT0

	#define trueword "\"YES\""
	#define falseword "\"NO\""

	// System and functions
    void deviceInfo();
    void deviceRestart();
	void deviceGetResetReason(const int CPU_CORE, char* dst_string);

	void printCompilerTypesInfo();

    char* StringlibGeneratePseudoGUID();
    int StringlibPackArrayIntoField();

#endif
