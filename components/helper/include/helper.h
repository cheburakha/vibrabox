#ifndef HELPER_H_
    #define HELPER_H_

	// Common UNIX and esp-idf libs
	#include <stdio.h>
	#include <stdlib.h>
	#include <stdint.h>		// or #include <types.h>
	#include <stddef.h>
	#include <string.h>
	#include <limits.h>
	#include "esp_heap_caps.h"	// heap memory allocation
	#include "esp_attr.h"		// IRAM/DRAM attributes

    #define SYSTEM_LOGGING true
	#define SYSTEM_TAG "[SYSTEM]  "

    // ANSI CONSOLE OUTPUT COLORS
    #define ANSI_COLOR_RED     "\x1b[31m"
    #define ANSI_COLOR_GREEN   "\x1b[32m"
    #define ANSI_COLOR_YELLOW  "\x1b[33m"
    #define ANSI_COLOR_BLUE    "\x1b[34m"
    #define ANSI_COLOR_MAGENTA "\x1b[35m"
    #define ANSI_COLOR_CYAN    "\x1b[36m"
    #define ANSI_COLOR_RESET   "\x1b[0m"

    #define systemlog(format, ... ) 		if(SYSTEM_LOGGING) printf(SYSTEM_TAG format "\n", ##__VA_ARGS__)
    #define systemlog_success(format, ... ) if(SYSTEM_LOGGING) printf(ANSI_COLOR_GREEN SYSTEM_TAG format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_warn(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_YELLOW SYSTEM_TAG format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_error(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_RED SYSTEM_TAG format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
	#define systemlog_info(format, ... ) 	if(SYSTEM_LOGGING) printf(ANSI_COLOR_CYAN SYSTEM_TAG format ANSI_COLOR_RESET "\n", ##__VA_ARGS__)
    #define systemlog_ramleft() 			if(SYSTEM_LOGGING) printf(ANSI_COLOR_MAGENTA SYSTEM_TAG "RAM free: %d bytes" ANSI_COLOR_RESET "\n", esp_get_free_heap_size())

	#define WIFI_CONNECTED_BIT ( 1 << 0 )	// BIT_0
	#define SNTP_PERFORM_BIT ( 1 << 1 )
	#define SNTP_GAIN_BIT ( 1 << 2 )
	#define SPACE_ENOUGH_BIT ( 1 << 3 )
	#define BIT_4 ( 1 << 4 )
	#define BIT_5 ( 1 << 5 )
	#define BIT_6 ( 1 << 6 )
	#define BIT_7 ( 1 << 7 )
	// #define CONNECTED_BIT BIT0

	#define TRUEWORD "\"YES\""
	#define FALSEWORD "\"NO\""
	#define RESPONSE_RECEIVED "file received"
	#define RESPONSE_RESTART "dorestart"
	#define RESPONSE_CLEAN "doclean"

	// System and functions
    void deviceInfo();
    void deviceRestart();
	void deviceGetResetReason(const int CPU_CORE, char* dst_string);

	void printCompilerTypesInfo();

    char* StringlibGeneratePseudoGUID();
    int StringlibPackArrayIntoField();

#endif
