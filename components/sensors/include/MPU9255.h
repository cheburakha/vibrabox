#ifndef MPU9255_H_
	#define MPU9255_H_

	#include "driver/spi_master.h"
	#include "soc/gpio_struct.h"
	#include "driver/gpio.h"
	#include "freertos/task.h"

	typedef enum {
	    // 4 kHz
	    ACCEL_LPF_1046HZ = 0x00,
	    // 1 kHz
	    ACCEL_LPF_218HZ = 0x00,
	    ACCEL_LPF_99HZ = 0x02,
	    ACCEL_LPF_45HZ = 0x03,
	    ACCEL_LPF_21HZ = 0x04,
	    ACCEL_LPF_10HZ = 0x05,
	    ACCEL_LPF_5HZ = 0x06,
	    // do not use - outputs strange values
	    ACCEL_LPF_420HZ = 0x07,
	    ACCEL_LPF_NOT_SET = 0xFF
	} accel_lpf;

	typedef enum {
	    GYRO_FSR_250 = 0x00,
	    GYRO_FSR_500 = 0x08,
	    GYRO_FSR_1000 = 0x10,
	    GYRO_FSR_2000 = 0x18,
	    GYRO_FSR_NOT_SET = 0xFF
	} gyro_fsr;

	typedef enum {
	    // 32 kHz
	    GYRO_LPF_8800HZ = 0x00,
	    // 32 kHz
	    GYRO_LPF_3600Hz = 0x00,
	    // should be 8 kHz, measured 32 kHz
	    GYRO_LPF_250HZ = 0x00,
	    // 1 kHz
	    GYRO_LPF_184HZ = 0x01,
	    GYRO_LPF_92HZ = 0x02,
	    GYRO_LPF_41HZ = 0x03,
	    GYRO_LPF_20HZ = 0x04,
	    GYRO_LPF_10HZ = 0x05,
	    GYRO_LPF_5HZ = 0x06,
	    GYRO_LPF_NOT_SET = 0xFF
	} gyro_lpf;

	typedef struct {
	    uint8_t SMPLRT_DIV;
	    uint8_t CONFIG;
	    uint8_t GYRO_CONFIG;
	    uint8_t ACCEL_CONFIG;
	    uint8_t ACCEL_CONFIG2;
	    uint8_t INT_PIN_CFG;
	    uint8_t INT_ENABLE;
	    uint8_t ACCEL_XOUT_H;
	    uint8_t SIGNAL_PATH_RESET;
	    uint8_t USER_CTRL;
	    uint8_t PWR_MGMT_1;
	    uint8_t PWR_MGMT_2;
	    uint8_t WHO_AM_I;
	} MPU_REGISTERS;

	typedef enum {
	    MPU9250 = 0x71,
	    MPU9255 = 0x73
	} MPU_VERSIONS;

	typedef struct { int16_t x, y, z; } raw_data_s;
	typedef struct { float x, y, z; } sensor_data_s;

	// Struct object definition for 10DOF MPU sensor devices
	typedef struct {
		// Connection variables
	    spi_host_device_t spi_bus;
		spi_device_interface_config_t devcfg;
		bool found;
	    bool ready;

	    spi_device_handle_t spi_device;
	    MPU_VERSIONS version;	// mpu9250 or mpu9255
	    char name[10];			// endpoint device's name for MQTT publishing and SD logging

	    raw_data_s raw_measures;
	    sensor_data_s acc_milligs;

	    // Calibration purposes
	    float accel_offsets[3];	// 3 * 4 bytes
	    float gyro_offsets[3];	// 3 * 4 bytes
	} MPU_DEVICE_STRUCT;

	typedef struct {
    	FILE* filestream;
    	char path[255];
    } MPU_FILE_STRUCT;

	typedef struct {
        // Object for hardware device
		MPU_DEVICE_STRUCT device;
        // Object for file handling
		MPU_FILE_STRUCT file;
		// String that contains full mqtt room path for current sensor
		char room_path[250];	// 250 * 1 bytes
	} MPU_STRUCT;

	// Struct object definition for BMP280 sensor devices
	typedef struct {
		spi_host_device_t spi_bus;
		spi_device_interface_config_t devcfg;
		spi_device_handle_t spi_device;
		bool found;
		bool ready;
	} BMP_DEVICE_STRUCT;

	esp_err_t spi_init(spi_host_device_t spi_bus, int MOSI_PIN, int MISO_PIN, int SCLK_PIN);
	esp_err_t spi_uninit(spi_host_device_t spi_bus);

	MPU_DEVICE_STRUCT mpu_init(spi_host_device_t spi_host, int cs_pin);
	esp_err_t mpu_uninit(MPU_DEVICE_STRUCT* mpu);

	// Returns pointer to struct of acceleration's x/y/z
	void mpu_read_data(MPU_STRUCT* MPUs, float* dest_array_1, float* dest_array_2);
#endif
