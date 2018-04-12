#ifndef HTTP_H_
    #define HTTP_H_

	#include "microsd.h"

	typedef struct {
		char domain[64];
		char port[6];
		char route[64];
	} HTTP_HOST_STRUCT;

	bool HTTP_SendTextFile(HTTP_HOST_STRUCT* server, FILE_STRUCT* sending_file);

#endif
