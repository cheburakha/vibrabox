#ifndef SENSORS_TYPEDEFS_H_
    #define SENSORS_TYPEDEFS_H_

	#include <stdint.h>
	#include <string.h>

	#define SPI_BUS_SPEED 	20*1000*1000 // total in MHz
	#define I2C_PIN_SDA 	21
	#define I2C_PIN_CLK 	22
	#define I2C_FREQ_HZ 	1000         // I2C master clock frequency

	#define MPU_ACC_FREQ 1000

	#define SENSORS_LOGGING true
	#define senslog(format, ... ) if(SENSORS_LOGGING) printf( "[SENSOR] " format "\n", ##__VA_ARGS__)


	// Enumeration and corresponding strings list for sensor types
	typedef enum {	// the raw values are int and are 0, 1, ... , nth
		mpu6050_sensor,
		mpu9250_sensor,
		mpu9255_sensor,
		dht11_sensor,
		dht22_sensor,
		bmp280_sensor,
	} SensorType_t;

	// Enumeration and corresponding strings list for measure types
	typedef enum {
		acc_measure,
		acc_fft_measure,
		temp_measure,
		mag_measure,
		vel_measure,
		light_measure,
	} MeasureType_t;

	// Gyroscope data substructure
	typedef struct {
		uint16_t freq;	// 2 bytes - measure frequency
	} GYRO_SUBSTRUCT;
	// Acceleration data substructure
	typedef struct {
		uint16_t freq;	// 2 bytes - measure frequency
		float x_array[1024];	// 1024 * 4 bytes
		// float y_array[1024];
		// float z_array[1024];
	} ACC_SUBSTRUCT;

	typedef struct {
		uint16_t freq;	// 2 bytes - measure frequency
	} COMPASS_SUBSTRUCT;

	typedef struct {
		uint16_t freq;	// 2 bytes - measure frequency
	} TEMP_SUBSTRUCT;

	typedef struct {
		uint16_t freq;	// 2 bytes - measure frequency
	} PRESSURE_SUBSTRUCT;

	typedef struct {
		GYRO_SUBSTRUCT gyro;
		ACC_SUBSTRUCT accel;
		COMPASS_SUBSTRUCT comp;
		TEMP_SUBSTRUCT temp;
	} MPU_DATA_STRUCT;

	typedef struct {
		PRESSURE_SUBSTRUCT press;
	} BMP_DATA_STRUCT;

	typedef struct {
		TEMP_SUBSTRUCT temp;
	} DHT_DATA_STRUCT;

	// Stamps are FreeRTOS ticks since whole device started, one tick is 1ms (configured in Make SDK via menuconfig)
	typedef struct {
		long double start,	// 10 bytes - measurement start UNIX time, ms precision, UTC+0 (default) - start
					end;	// 10 bytes - end
	} STAMPS_SUBSTRUCT;	// ~20+ bytes

	typedef struct {
		STAMPS_SUBSTRUCT stamps;
		MPU_DATA_STRUCT mpu[2];
		// BMP_DATA_STRUCT bmp[1];
		// DHT_DATA_STRUCT dht[1];
	} SENSORS_DATA_STRUCT;

	typedef struct {
		// Common fields
		SensorType_t  sensor_type;
		MeasureType_t measure_type;
		uint8_t index;	// 1 byte
		uint16_t freq;	// 2 bytes - measure frequency

		STAMPS_SUBSTRUCT stamps;// ~20+ bytes
		float average;			// 4 bytes - mean value across data array
		// Variating bulks
		union {
			ACC_SUBSTRUCT accel;
			TEMP_SUBSTRUCT temp;
			PRESSURE_SUBSTRUCT press;
		} data;
	} PACKET_STRUCT;

	extern const char* sensors_typelist[];
	extern const char* measures_typelist[];

#endif
