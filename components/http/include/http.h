#include "microsd.h"

#ifndef HTTP_H_
    #define HTTP_H_

	bool HTTP_SendTextFile(char* domain, char* upload_route, char* port, FILE_STRUCT* sending_file);

#endif
