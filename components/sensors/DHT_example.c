// #include <stdio.h>
// #include <stdint.h>
// #include <stddef.h>
// #include <string.h>
// #include <math.h>

// #include "esp_system.h"
// #include "esp_spi_flash.h"
// #include "esp_event_loop.h"
// #include "esp_wifi.h"
// #include "esp_system.h"
// #include "nvs_flash.h"

// #include "DHT11.h"


// void DHT_task() {
// 	setDHTPin(25);
// 	printf("Starting DHT measurement!\n");

// 	// mpu_setup();

// 	while(true) {
// 		printf("Temperature reading %d\n", getTemp());
// 		printf("F temperature is %d\n", getFtemp());
// 		printf("Humidity reading %d\n", getHumidity());
// 		vTaskDelay(3000 / portTICK_RATE_MS);
// 	}
// }

// DHT_task();
