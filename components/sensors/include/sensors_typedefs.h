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

	// Strings representations for files
	extern const char* sensors_typelist[];
	extern const char* measures_typelist[];

	// Acceleration data substructure
	typedef struct {
		float array_x[1000];	// 1000 * 4 bytes
		// float array_y[1000];
		// float array_z[1000];
	} ACCELERATION_S;

	// Gyroscope data substructure
	typedef struct {
		float array_x[1000];	// 1000 * 4 bytes
		// float array_y[1024];
		// float array_z[1024];
	} GYROSCOPE_S;

	typedef struct {
		float array_x[100];	// 100 * 4 bytes
		// float array_y[100];	// 100 * 4 bytes
		// float array_z[100];	// 100 * 4 bytes
	} COMPASS_S;

	typedef struct {
		float array[10];	// 10 * 4 bytes
	} TEMPERATURE_S;

	typedef struct {
		float array[100];	// 100 * 4 bytes
	} PRESSURE_S;

	// Stamps are FreeRTOS ticks since whole device started, one tick is 1ms (configured in Make SDK via menuconfig)
	typedef struct {
		long double start,	// 10 bytes - measurement start UNIX time, ms precision, UTC+0 (default) - start
					end;	// 10 bytes - end
	} STAMPS_SUBSTRUCT;	// ~20+ bytes

	// Channel working modes
	typedef enum {
		mode_nonstop = 0,	// non-stopping sensor polling
		mode_minuteman = 1,	// ask sensor for window in seconds per every minute
		mode_stopped = 2,	// measuring take off
	} WorkMode_t;

	typedef struct {
		int name;		// 4 byte - channel number on that box
		int freq;	// 2 bytes - frequency of that channel
		int window;		// 4 byte - channel window size in seconds
		WorkMode_t mode;
		SensorType_t dtype;	// >= 4 bytes - device type
		MeasureType_t mtype;// >= 4 bytes - measure type
		char descr[64];		// 256 bytes - description
	} CHANNEL_INFO_S;

	typedef struct {
		CHANNEL_INFO_S* info;	// 4 bytes - meta header reference
		STAMPS_SUBSTRUCT ts;	// ~ 20+ bytes - timestamps
		union {	// variating data parts
			ACCELERATION_S 	accel;
			GYROSCOPE_S		gyro;
			PRESSURE_S 		press;
			TEMPERATURE_S 	temp;
			COMPASS_S		comp;
		} measures;	// bytesize is a biggest possible union member's field size
	} CHANNEL_DATA_S;

	typedef struct {
		CHANNEL_INFO_S* info;	// 4 bytes - meta header reference
		STAMPS_SUBSTRUCT ts;	// ~ 20+ bytes - timestamps
		float av;				// 4 bytes - average data value
		float values[2000];		// big enough to carry 4s FFT of 1kHz sensor
	} WRITE_DATA_S;

#endif
