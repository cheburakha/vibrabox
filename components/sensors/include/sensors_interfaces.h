#ifndef SENSORS_INTERFACES_H_
    #define SENSORS_INTERFACES_H_

	#include "driver/spi_master.h"
	#include "sensors_typedefs.h"

	esp_err_t spi_bus_init(spi_host_device_t spi_bus, int MOSI_PIN, int MISO_PIN, int SCLK_PIN);
	esp_err_t spi_bus_uninit(spi_host_device_t spi_bus);

	void i2c_master_init();

	void adc_init();
	int adc_test();

#endif
