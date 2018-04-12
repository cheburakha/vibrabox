#ifndef SENSORS_BMP280_H_
	#define SENSORS_BMP280_H_

	#include "driver/spi_master.h"
	#include "soc/gpio_struct.h"
	#include "driver/gpio.h"

	#include "sensors_typedefs.h"

	// Struct object definition for BMP280 sensor devices
	typedef struct {
		spi_host_device_t spi_bus;
		spi_device_interface_config_t devcfg;
		spi_device_handle_t spi_device;
		bool ready;
	} BMP_DEVICE_STRUCT;

#endif
