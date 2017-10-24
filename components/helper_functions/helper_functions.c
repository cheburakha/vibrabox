#include "helper_functions.h"
#include "mqtt.h"

mqtt_client *passed_mqtt_client_object;

void delay_in_ms(int amount) {
	ets_delay_us(amount*MS_IN_US);
}

void blankTask(void* arg) {
	// Blank cycle
	while(1) {
		printf("Hello world!\n");
		delay_in_ms(2000);
	}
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
	printf("Restarting now.\n");
	fflush(stdout);
	esp_restart();
}
