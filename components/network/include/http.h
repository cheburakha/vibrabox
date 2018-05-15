#ifndef HTTP_H_
    #define HTTP_H_

	#include "microsd.h"

	typedef struct {
		char domain[64];
		char port[6];
		char route[64];
	} HTTP_HOST_S;

	bool HTTP_SendTextFile(HTTP_HOST_S* server, FILE_OBJ_S* sending_file, char* response_dest, size_t response_dest_size);

#endif
