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

// static void tcp_cycle_task(void *pvParam) {
// 	// Wait to be connected to wi-fi
// 	EventGroupHandle_t connect_event_group = (EventGroupHandle_t* ) pvParam;
//
// 	static char send_msg[1000];
// 	send_msg[0] = 0;
//
// 	struct sockaddr_in tcpServerAddr;
// 	tcpServerAddr.sin_addr.s_addr = inet_addr(SETTINGS_HOST_IP);
// 	tcpServerAddr.sin_family = AF_INET;
// 	tcpServerAddr.sin_port = htons(SETTINGS_SERVER_TCP_PORT);
// 	int s;
//
// 	// Receiving variables
// 	// int r;
// 	// char recv_buf[64];
//
// 	// Do connect and start sending while connecting - otherwise attemp connecting again
// 	while(true) {
// 		// Connecting
// 		while(true) {
// 			xEventGroupWaitBits(connect_event_group, CONNECTED_BIT, false, true, portMAX_DELAY);
//
// 			s = socket(AF_INET, SOCK_STREAM, 0);
// 			if(s < 0) {
// 				printf("... Failed to allocate socket!\n");
// 				vTaskDelay(1000 / portTICK_RATE_MS);
// 				continue;
// 			} else {
// 				printf("... socket allocated\n");
// 			}
// 			if(connect(s, (struct sockaddr *)&tcpServerAddr, sizeof(tcpServerAddr)) != 0) {
// 				printf("... socket connect failed errno=%d \n", errno);
// 				close(s);
// 				vTaskDelay(4000 / portTICK_RATE_MS);
// 				continue;
// 			} else {
// 				printf("... connected\n");
// 				break;
// 			}
// 		}
// 		// Connected
// 		while(true) {
// 			// Send ready message
// 			if( write(s , send_msg , strlen(send_msg)) < 0) {
// 				printf("... Send failed, awaiting ...\n");
// 				vTaskDelay(4000 / portTICK_RATE_MS);
// 				break;	// stop sending - reconnect
// 			} else {
// 				printf("... message send success!\n");
// 			}
// 			// Response awaiting from the server
// 			// do {
// 			//	 bzero(recv_buf, sizeof(recv_buf));
// 			//	 r = read(s, recv_buf, sizeof(recv_buf)-1);
// 			//	 for(int i = 0; i < r; i++) {
// 			//		 putchar(recv_buf[i]);
// 			//	 }
// 			// } while(r > 0);
// 			// printf("... done reading from socket. Last read return=%d errno=%d\r\n", r, errno);
// 		}
// 		// Close connection
// 		close(s);
// 	}
// 	vTaskDelete(NULL);
// }
