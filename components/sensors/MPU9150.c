// #include <sdkconfig.h>
// #include <driver/i2c.h>
// #include <stdio.h>
// #include <string.h>
// #include <math.h>
// #include "esp_system.h"

// #include "app_helper.h"
// #include "MPU9150.h"

// // I2C initialization
// #define I2C_FREQ_HZ 1000   // I2C master clock frequency
// #define PIN_SDA 21
// #define PIN_CLK 22
// #define WRITE_BIT  I2C_MASTER_WRITE /*!< I2C master write */
// #define READ_BIT   I2C_MASTER_READ  /*!< I2C master read */
// #define ACK_CHECK_EN   0x1     /*!< I2C master will check ack from slave*/
// #define ACK_CHECK_DIS  0x0     /*!< I2C master will not check ack from slave */
// #define ACK_VAL    0x0         /*!< I2C ack value */
// #define NACK_VAL   0x1         /*!< I2C nack value */

// // Define registers per MPU6050, Register Map and Descriptions, Rev 4.2, 08/19/2013 6 DOF Motion sensor fusion device
// // Invensense Inc., www.invensense.com
// // See also MPU-9150 Register Map and Descriptions, Revision 4.0, RM-MPU-9150A-00, 9/12/2012 for registers not listed in
// // above document; the MPU6050 and MPU 9150 are virtually identical but the latter has an on-board magnetic sensor

// // Magnetometer Registers
// #define WHO_AM_I_AK8975A 0x00 // should return 0x48
// #define INFO             0x01
// #define AK8975A_ST1      0x02  // data ready status bit 0
// #define AK8975A_ADDRESS  0x0C
// #define AK8975A_XOUT_L	 0x03  // data
// #define AK8975A_XOUT_H	 0x04
// #define AK8975A_YOUT_L	 0x05
// #define AK8975A_YOUT_H	 0x06
// #define AK8975A_ZOUT_L	 0x07
// #define AK8975A_ZOUT_H	 0x08
// #define AK8975A_ST2      0x09  // Data overflow bit 3 and data read error status bit 2
// #define AK8975A_CNTL     0x0A  // Power down (0000), single-measurement (0001), self-test (1000) and Fuse ROM (1111) modes on bits 3:0
// #define AK8975A_ASTC     0x0C  // Self test control
// #define AK8975A_ASAX     0x10  // Fuse ROM x-axis sensitivity adjustment value
// #define AK8975A_ASAY     0x11  // Fuse ROM y-axis sensitivity adjustment value
// #define AK8975A_ASAZ     0x12  // Fuse ROM z-axis sensitivity adjustment value

// #define XGOFFS_TC        0x00 // Bit 7 PWR_MODE, bits 6:1 XG_OFFS_TC, bit 0 OTP_BNK_VLD
// #define YGOFFS_TC        0x01
// #define ZGOFFS_TC        0x02
// #define X_FINE_GAIN      0x03 // [7:0] fine gain
// #define Y_FINE_GAIN      0x04
// #define Z_FINE_GAIN      0x05
// #define XA_OFFSET_H      0x06 // User-defined trim values for accelerometer
// #define XA_OFFSET_L_TC   0x07
// #define YA_OFFSET_H      0x08
// #define YA_OFFSET_L_TC   0x09
// #define ZA_OFFSET_H      0x0A
// #define ZA_OFFSET_L_TC   0x0B
// #define SELF_TEST_X      0x0D
// #define SELF_TEST_Y      0x0E
// #define SELF_TEST_Z      0x0F
// #define SELF_TEST_A      0x10
// #define XG_OFFS_USRH     0x13  // User-defined trim values for gyroscope, populate with calibration routine
// #define XG_OFFS_USRL     0x14
// #define YG_OFFS_USRH     0x15
// #define YG_OFFS_USRL     0x16
// #define ZG_OFFS_USRH     0x17
// #define ZG_OFFS_USRL     0x18
// #define SMPLRT_DIV       0x19
// #define CONFIG           0x1A
// #define GYRO_CONFIG      0x1B
// #define ACCEL_CONFIG     0x1C
// #define FF_THR           0x1D  // Free-fall
// #define FF_DUR           0x1E  // Free-fall
// #define MOT_THR          0x1F  // Motion detection threshold bits [7:0]
// #define MOT_DUR          0x20  // Duration counter threshold for motion interrupt generation, 1 kHz rate, LSB = 1 ms
// #define ZMOT_THR         0x21  // Zero-motion detection threshold bits [7:0]
// #define ZRMOT_DUR        0x22  // Duration counter threshold for zero motion interrupt generation, 16 Hz rate, LSB = 64 ms
// #define FIFO_EN          0x23
// #define I2C_MST_CTRL     0x24
// #define I2C_SLV0_ADDR    0x25
// #define I2C_SLV0_REG     0x26
// #define I2C_SLV0_CTRL    0x27
// #define I2C_SLV1_ADDR    0x28
// #define I2C_SLV1_REG     0x29
// #define I2C_SLV1_CTRL    0x2A
// #define I2C_SLV2_ADDR    0x2B
// #define I2C_SLV2_REG     0x2C
// #define I2C_SLV2_CTRL    0x2D
// #define I2C_SLV3_ADDR    0x2E
// #define I2C_SLV3_REG     0x2F
// #define I2C_SLV3_CTRL    0x30
// #define I2C_SLV4_ADDR    0x31
// #define I2C_SLV4_REG     0x32
// #define I2C_SLV4_DO      0x33
// #define I2C_SLV4_CTRL    0x34
// #define I2C_SLV4_DI      0x35
// #define I2C_MST_STATUS   0x36
// #define INT_PIN_CFG      0x37
// #define INT_ENABLE       0x38
// #define DMP_INT_STATUS   0x39  // Check DMP interrupt
// #define INT_STATUS       0x3A
// #define MPU9150_ACCEL_XOUT_H     0x3B
// #define MPU9150_ACCEL_XOUT_L     0x3C
// #define MPU9150_ACCEL_YOUT_H     0x3D
// #define MPU9150_ACCEL_YOUT_L     0x3E
// #define MPU9150_ACCEL_ZOUT_H     0x3F
// #define MPU9150_ACCEL_ZOUT_L     0x40
// #define TEMP_OUT_H       0x41
// #define TEMP_OUT_L       0x42
// #define GYRO_XOUT_H      0x43
// #define GYRO_XOUT_L      0x44
// #define GYRO_YOUT_H      0x45
// #define GYRO_YOUT_L      0x46
// #define GYRO_ZOUT_H      0x47
// #define GYRO_ZOUT_L      0x48
// #define EXT_SENS_DATA_00 0x49
// #define EXT_SENS_DATA_01 0x4A
// #define EXT_SENS_DATA_02 0x4B
// #define EXT_SENS_DATA_03 0x4C
// #define EXT_SENS_DATA_04 0x4D
// #define EXT_SENS_DATA_05 0x4E
// #define EXT_SENS_DATA_06 0x4F
// #define EXT_SENS_DATA_07 0x50
// #define EXT_SENS_DATA_08 0x51
// #define EXT_SENS_DATA_09 0x52
// #define EXT_SENS_DATA_10 0x53
// #define EXT_SENS_DATA_11 0x54
// #define EXT_SENS_DATA_12 0x55
// #define EXT_SENS_DATA_13 0x56
// #define EXT_SENS_DATA_14 0x57
// #define EXT_SENS_DATA_15 0x58
// #define EXT_SENS_DATA_16 0x59
// #define EXT_SENS_DATA_17 0x5A
// #define EXT_SENS_DATA_18 0x5B
// #define EXT_SENS_DATA_19 0x5C
// #define EXT_SENS_DATA_20 0x5D
// #define EXT_SENS_DATA_21 0x5E
// #define EXT_SENS_DATA_22 0x5F
// #define EXT_SENS_DATA_23 0x60
// #define MOT_DETECT_STATUS 0x61
// #define I2C_SLV0_DO      0x63
// #define I2C_SLV1_DO      0x64
// #define I2C_SLV2_DO      0x65
// #define I2C_SLV3_DO      0x66
// #define I2C_MST_DELAY_CTRL 0x67
// #define SIGNAL_PATH_RESET  0x68
// #define MOT_DETECT_CTRL   0x69
// #define USER_CTRL        0x6A  // Bit 7 enable DMP, bit 3 reset DMP
// #define MPU9150_PWR_MGMT_1       0x6B // Device defaults to the SLEEP mode
// #define MPU9150_PWR_MGMT_2       0x6C
// #define DMP_BANK         0x6D  // Activates a specific bank in the DMP
// #define DMP_RW_PNT       0x6E  // Set read/write pointer to a specific start address in specified DMP bank
// #define DMP_REG          0x6F  // Register in DMP from which to read or to which to write
// #define DMP_REG_1        0x70
// #define DMP_REG_2        0x71
// #define FIFO_COUNTH      0x72
// #define FIFO_COUNTL      0x73
// #define FIFO_R_W         0x74
// #define WHO_AM_I_MPU9150 0x75 // Should return 0x68

// // Using the GY-521 breakout board, I set ADO to 0 by grounding through a 4k7 resistor
// // Seven-bit device address is 110100 for ADO = 0 and 110101 for ADO = 1
// #define ADO 0
// #if ADO
//     #define MPU9150_I2C_ADDRESS 0x69  // Device address when ADO = 1
// #else
//     #define MPU9150_I2C_ADDRESS 0x68  // Device address when ADO = 0
//     #define AK8975A_ADDRESS 0x0C //  Address of magnetometer
// #endif

// #define AHRS true          // set to false for basic data read (Attitude and Heading Reference System)
// #define SerialDebug false  // set to true to print serial output for debugging


// #undef ESP_ERROR_CHECK
// #define ESP_ERROR_CHECK(x) do { esp_err_t rc = (x); if (rc != ESP_OK) { ESP_LOGE("err", "esp_err_t = %d", rc); assert(0 && #x);} } while(0);

// // Set initial input parameters
// enum Ascale {
// 	AFS_2G = 0,
// 	AFS_4G,
// 	AFS_8G,
// 	AFS_16G
// };

// enum Gscale {
// 	GFS_250DPS = 0,
// 	GFS_500DPS,
// 	GFS_1000DPS,
// 	GFS_2000DPS
// };

// // Specify sensor full scale
// uint8_t Gscale = GFS_250DPS,
// 		Ascale = AFS_2G;
// float aRes, gRes, mRes; // scale resolutions per LSB for the sensors

// // Pin definitions
// int intPin = 12;  // These can be changed, 2 and 3 are the Arduinos ext int pins

// // Stores the 16-bit signed ..
// int16_t accelCount[3],  // .. accelerometer sensor output
// 		gyroCount[3],   // .. gyro sensor output
// 		magCount[3];    // .. magnetometer sensor output

// float magCalibration[3] = {0, 0, 0},    // Factory mag calibration
// 	  magbias[3] = {0, 0, 0},           // and mag bias.
// 	  gyroBias[3] = {0, 0, 0},          // Bias corrections for accelerometer
// 	  accelBias[3] = {0, 0, 0};         // and gyroscope.

// int16_t tempCount;     // Stores the raw internal chip temperature counts
// float temperature;     // temperature in degrees Centigrade
// float SelfTest[6];

// uint32_t mcount = 0; // used to control magnetometer read rate
// uint32_t MagRate;    // read rate for magnetometer data

// float pitch, yaw, roll;
// float deltat = 0.0f;        // integration interval for both filter schemes

// uint32_t lastUpdate = 0,    // vars that used to calculate integration intervals
//          firstUpdate = 0,
//          Now = 0;

// float ax, ay, az, gx, gy, gz, mx, my, mz; // variables to hold latest sensor data values
// float q[4] = {1.0f, 0.0f, 0.0f, 0.0f};    // vector to hold quaternion
// float eInt[3] = {0.0f, 0.0f, 0.0f};       // vector to hold integral error for Mahony method

// // Read and write protocols
// static void writeByte(uint8_t address, uint8_t subAddress, uint8_t data) {
//     i2c_cmd_handle_t cmd;
// 	cmd = i2c_cmd_link_create();

//     i2c_master_start(cmd);
// 	i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_WRITE, ACK_CHECK_EN);     // queue to write slave i2c address to bus
//     i2c_master_write_byte(cmd, (subAddress << 1) | I2C_MASTER_WRITE, ACK_CHECK_EN);  // queue to write slave's register i2c address to bus
// 	i2c_master_write_byte(cmd, data, ACK_CHECK_EN);
// 	i2c_master_stop(cmd);
// 	i2c_master_cmd_begin(I2C_NUM_0, cmd, 1000 / portTICK_RATE_MS);
//     // esp_err_t ret = i2c_master_cmd_begin(I2C_MASTER_NUM, cmd, 1000 / portTICK_RATE_MS);
// 	i2c_cmd_link_delete(cmd);

//     // Wire.beginTransmission(address);  // Initialize the Tx buffer
// 	// Wire.write(subAddress);           // Put slave register address in Tx buffer
// 	// Wire.write(data);                 // Put data in Tx buffer
// 	// Wire.endTransmission();           // Send the Tx buffer
// }

// static void portedReadBytes(uint8_t address, uint8_t subAddress, uint8_t count, uint8_t *destination_pointer) {
//     i2c_cmd_handle_t cmd;
//     cmd = i2c_cmd_link_create();
//     i2c_master_start(cmd);

//     i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_READ, ACK_CHECK_EN);
//     i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_READ, ACK_CHECK_EN);

//     // Put read results in the Rx buffer
//     for(uint8_t i = 0; i < count; i++) {
//         uint8_t ACK = (i == count - 1) ? 1 : 0; // ack value for last read command
//         i2c_master_read_byte(cmd, destination_pointer+i, ACK);
//     }

//     // i2c_master_read_byte(cmd, destination_pointer,   0);
//     // i2c_master_read_byte(cmd, destination_pointer+1, 0);
//     // i2c_master_read_byte(cmd, destination_pointer+2, 0);
//     // i2c_master_read_byte(cmd, destination_pointer+3, 0);
//     // i2c_master_read_byte(cmd, destination_pointer+4, 0);
//     // i2c_master_read_byte(cmd, destination_pointer+5, 1);
//     // // i2c_master_read(cmd, destination_pointer, sizeof(destination_pointer), 1);

//     i2c_master_stop(cmd);
//     i2c_master_cmd_begin(I2C_NUM_0, cmd, 100 / portTICK_RATE_MS);
//     i2c_cmd_link_delete(cmd);
// }

// uint8_t readByte(uint8_t address, uint8_t subAddress) {
// 	uint8_t data;  // will store the register data

//     i2c_cmd_handle_t cmd;
//     cmd = i2c_cmd_link_create();    // Initialize the Tx buffer queue
//     i2c_master_start(cmd);          // Queue starting bit
//     i2c_master_read_byte(cmd, &data, NACK_VAL);
//     i2c_master_stop(cmd);           // Queue stopping bit
//     i2c_master_cmd_begin(I2C_NUM_0, cmd, 100 / portTICK_RATE_MS);
//     i2c_cmd_link_delete(cmd);

// 	// Wire.beginTransmission(address);           // Initialize the Tx buffer
// 	// Wire.write(subAddress);                    // Put slave register address in Tx buffer
// 	// Wire.endTransmission(false);               // Send the Tx buffer, but send a restart to keep connection alive
// 	// Wire.requestFrom(address, (uint8_t) 1);    // Read one byte from slave register address
// 	// data = Wire.read();                        // Fill Rx buffer with result
// 	return data;                               // Return data read from slave register
// }

// void readBytes(uint8_t address, uint8_t subAddress, uint8_t count, uint8_t * dest) {
// 	// Wire.beginTransmission(address);   // Initialize the Tx buffer
// 	// Wire.write(subAddress);            // Put slave register address in Tx buffer
// 	// Wire.endTransmission(false);       // Send the Tx buffer, but send a restart to keep connection alive
// 	// uint8_t i = 0;
// 	// Wire.requestFrom(address, count);  // Read bytes from slave register address
// 	// // Put read results in the Rx buffer
// 	// while (Wire.available()) {
// 	// 	dest[i++] = Wire.read();
// 	// }
// }

// void getAres() {
//     switch (Ascale) {
//         // Possible accelerometer scales (and their register bit settings) are:
//         // 2 Gs (00), 4 Gs (01), 8 Gs (10), and 16 Gs  (11).
//         // Here's a bit of an algorith to calculate DPS/(ADC tick) based on that 2-bit value:
//         case AFS_2G:
//             aRes = 2.0/32768.0;
//             break;
//         case AFS_4G:
//             aRes = 4.0/32768.0;
//             break;
//         case AFS_8G:
//             aRes = 8.0/32768.0;
//             break;
//         case AFS_16G:
//             aRes = 16.0/32768.0;
//             break;
//     }
// }

// // i2c master initialization
// void i2c_master_init() {
//     i2c_config_t conf;
// 	conf.mode = I2C_MODE_MASTER;
// 	conf.sda_io_num = PIN_SDA;
// 	conf.scl_io_num = PIN_CLK;
// 	conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
// 	conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
// 	conf.master.clk_speed = I2C_FREQ_HZ;
// 	i2c_param_config(I2C_NUM_0, &conf);
// 	i2c_driver_install(I2C_NUM_0, I2C_MODE_MASTER, 0, 0, 0);
//     // ESP_ERROR_CHECK(i2c_param_config(I2C_NUM_0, &conf));
// 	// ESP_ERROR_CHECK(i2c_driver_install(I2C_NUM_0, I2C_MODE_MASTER, 0, 0, 0));
// }

// // Accelerometer and gyroscope self test; check calibration wrt factory settings
// // Should return percent deviation from factory trim values, +/- 14 or less deviation is a pass
// static void MPU6050_selftest(float * destination) {
//     uint8_t rawData[4],
//             selfTest[6];
//     float factoryTrim[6];

//     // Configure the accelerometer for self-test
//     writeByte(MPU9150_I2C_ADDRESS, ACCEL_CONFIG, 0xF0); // Enable self test on all three axes and set accelerometer range to +/- 8 g
//     writeByte(MPU9150_I2C_ADDRESS, GYRO_CONFIG,  0xE0); // Enable self test on all three axes and set gyro range to +/- 250 degrees/s

//     delay_in_ms(250);  // Delay a while to let the device execute the self-test

//     rawData[0] = readByte(MPU9150_I2C_ADDRESS, SELF_TEST_X); // X-axis self-test results
//     rawData[1] = readByte(MPU9150_I2C_ADDRESS, SELF_TEST_Y); // Y-axis self-test results
//     rawData[2] = readByte(MPU9150_I2C_ADDRESS, SELF_TEST_Z); // Z-axis self-test results
//     rawData[3] = readByte(MPU9150_I2C_ADDRESS, SELF_TEST_A); // Mixed-axis self-test results

//     // Extract the acceleration test results first
//     selfTest[0] = (rawData[0] >> 3) | (rawData[3] & 0x30) >> 4 ; // XA_TEST result is a five-bit unsigned integer
//     selfTest[1] = (rawData[1] >> 3) | (rawData[3] & 0x0C) >> 4 ; // YA_TEST result is a five-bit unsigned integer
//     selfTest[2] = (rawData[2] >> 3) | (rawData[3] & 0x03) >> 4 ; // ZA_TEST result is a five-bit unsigned integer

//     // Extract the gyration test results first
//     selfTest[3] = rawData[0] & 0x1F ; // XG_TEST result is a five-bit unsigned integer
//     selfTest[4] = rawData[1] & 0x1F ; // YG_TEST result is a five-bit unsigned integer
//     selfTest[5] = rawData[2] & 0x1F ; // ZG_TEST result is a five-bit unsigned integer

//     // Process results to allow final comparison with factory set values
//     factoryTrim[0] = (4096.0*0.34)*(pow( (0.92/0.34) , (((float)selfTest[0] - 1.0)/30.0))); // FT[Xa] factory trim calculation
//     factoryTrim[1] = (4096.0*0.34)*(pow( (0.92/0.34) , (((float)selfTest[1] - 1.0)/30.0))); // FT[Ya] factory trim calculation
//     factoryTrim[2] = (4096.0*0.34)*(pow( (0.92/0.34) , (((float)selfTest[2] - 1.0)/30.0))); // FT[Za] factory trim calculation
//     factoryTrim[3] =  ( 25.0*131.0)*(pow( 1.046 , ((float)selfTest[3] - 1.0) ));            // FT[Xg] factory trim calculation
//     factoryTrim[4] =  (-25.0*131.0)*(pow( 1.046 , ((float)selfTest[4] - 1.0) ));            // FT[Yg] factory trim calculation
//     factoryTrim[5] =  ( 25.0*131.0)*(pow( 1.046 , ((float)selfTest[5] - 1.0) ));            // FT[Zg] factory trim calculation

//     // Output self-test results and factory trim calculation if desired
//     if(SerialDebug) {
//         // printf(selfTest[0]); printf(selfTest[1]); printf(selfTest[2]);
//         // printf(selfTest[3]); printf(selfTest[4]); printf(selfTest[5]);
//         // printf(factoryTrim[0]); printf(factoryTrim[1]); printf(factoryTrim[2]);
//         // printf(factoryTrim[3]); printf(factoryTrim[4]); printf(factoryTrim[5]);
//     }

//     // Report results as a ratio of (STR - FT)/FT; the change from Factory Trim of the Self-Test Response
//     // To get to percent, must multiply by 100 and subtract result from 100
//     for (int i = 0; i < 6; i++) {
//         // Report percent differences
//         destination[i] = 100.0 + 100.0*((float)selfTest[i] - factoryTrim[i])/factoryTrim[i];
//     }
// }

// // Function which accumulates gyro and accelerometer data after device initialization. It calculates the average
// // of the at-rest readings and then loads the resulting offsets into accelerometer and gyro bias registers.
// static void MPU9150_calibrate(float * dest1, float * dest2) {
//     uint8_t data[12]; // data array to hold accelerometer and gyro x, y, z, data
//     uint16_t ii, packet_count, fifo_count;
//     int32_t gyro_bias[3]  = {0, 0, 0},
//             accel_bias[3] = {0, 0, 0};

//     // reset device, reset all registers, clear gyro and accelerometer bias registers
//     writeByte(MPU9150_I2C_ADDRESS, MPU9150_PWR_MGMT_1, 0x80); // Write a one to bit 7 reset bit; toggle reset device
//     delay_in_ms(100);

//     // get stable time source
//     // Set clock source to be PLL with x-axis gyroscope reference, bits 2:0 = 001
//     writeByte(MPU9150_I2C_ADDRESS, MPU9150_PWR_MGMT_1, 0x01);
//     writeByte(MPU9150_I2C_ADDRESS, MPU9150_PWR_MGMT_2, 0x00);
//     delay_in_ms(200);

//     // Configure device for bias calculation
//     writeByte(MPU9150_I2C_ADDRESS, INT_ENABLE, 0x00);   // Disable all interrupts
//     writeByte(MPU9150_I2C_ADDRESS, FIFO_EN, 0x00);      // Disable FIFO
//     writeByte(MPU9150_I2C_ADDRESS, MPU9150_PWR_MGMT_1, 0x00);   // Turn on internal clock source
//     writeByte(MPU9150_I2C_ADDRESS, I2C_MST_CTRL, 0x00); // Disable I2C master
//     writeByte(MPU9150_I2C_ADDRESS, USER_CTRL, 0x00);    // Disable FIFO and I2C master modes
//     writeByte(MPU9150_I2C_ADDRESS, USER_CTRL, 0x0C);    // Reset FIFO and DMP
//     delay_in_ms(15);

//     // Configure MPU6050 gyro and accelerometer for bias calculation
//     writeByte(MPU9150_I2C_ADDRESS, CONFIG, 0x01);      // Set low-pass filter to 188 Hz
//     writeByte(MPU9150_I2C_ADDRESS, SMPLRT_DIV, 0x00);  // Set sample rate to 1 kHz
//     writeByte(MPU9150_I2C_ADDRESS, GYRO_CONFIG, 0x00);  // Set gyro full-scale to 250 degrees per second, maximum sensitivity
//     writeByte(MPU9150_I2C_ADDRESS, ACCEL_CONFIG, 0x00); // Set accelerometer full-scale to 2 g, maximum sensitivity

//     uint16_t  gyrosensitivity  = 131;   // = 131 LSB/degrees/sec
//     uint16_t  accelsensitivity = 16384;  // = 16384 LSB/g

//     // Configure FIFO to capture accelerometer and gyro data for bias calculation
//     writeByte(MPU9150_I2C_ADDRESS, USER_CTRL, 0x40);   // Enable FIFO
//     writeByte(MPU9150_I2C_ADDRESS, FIFO_EN, 0x78);     // Enable gyro and accelerometer sensors for FIFO  (max size 1024 bytes in MPU-6050)
//     delay_in_ms(80); // accumulate 80 samples in 80 milliseconds = 960 bytes

//     // At end of sample accumulation, turn off FIFO sensor read
//     writeByte(MPU9150_I2C_ADDRESS, FIFO_EN, 0x00);        // Disable gyro and accelerometer sensors for FIFO
//     readBytes(MPU9150_I2C_ADDRESS, FIFO_COUNTH, 2, &data[0]); // read FIFO sample count
//     fifo_count = ((uint16_t)data[0] << 8) | data[1];
//     packet_count = fifo_count/12;// How many sets of full gyro and accelerometer data for averaging

//     for (ii = 0; ii < packet_count; ii++) {
//         int16_t accel_temp[3] = {0, 0, 0},
//                 gyro_temp[3] = {0, 0, 0};
//         readBytes(MPU9150_I2C_ADDRESS, FIFO_R_W, 12, &data[0]); // read data for averaging
//         accel_temp[0] = (int16_t) (((int16_t)data[0] << 8) | data[1]  ) ;  // Form signed 16-bit integer for each sample in FIFO
//         accel_temp[1] = (int16_t) (((int16_t)data[2] << 8) | data[3]  ) ;
//         accel_temp[2] = (int16_t) (((int16_t)data[4] << 8) | data[5]  ) ;
//         gyro_temp[0]  = (int16_t) (((int16_t)data[6] << 8) | data[7]  ) ;
//         gyro_temp[1]  = (int16_t) (((int16_t)data[8] << 8) | data[9]  ) ;
//         gyro_temp[2]  = (int16_t) (((int16_t)data[10] << 8) | data[11]) ;

//         accel_bias[0] += (int32_t) accel_temp[0]; // Sum individual signed 16-bit biases to get accumulated signed 32-bit biases
//         accel_bias[1] += (int32_t) accel_temp[1];
//         accel_bias[2] += (int32_t) accel_temp[2];
//         gyro_bias[0]  += (int32_t) gyro_temp[0];
//         gyro_bias[1]  += (int32_t) gyro_temp[1];
//         gyro_bias[2]  += (int32_t) gyro_temp[2];
//     }
// 	accel_bias[0] /= (int32_t) packet_count; // Normalize sums to get average count biases
// 	accel_bias[1] /= (int32_t) packet_count;
// 	accel_bias[2] /= (int32_t) packet_count;
// 	gyro_bias[0]  /= (int32_t) packet_count;
// 	gyro_bias[1]  /= (int32_t) packet_count;
// 	gyro_bias[2]  /= (int32_t) packet_count;

//     if(accel_bias[2] > 0L) {
//         // Remove gravity from the z-axis accelerometer bias calculation
//         accel_bias[2] -= (int32_t) accelsensitivity;
//     }
//     else {
//         accel_bias[2] += (int32_t) accelsensitivity;
//     }

//     // Construct the gyro biases for push to the hardware gyro bias registers, which are reset to zero upon device startup
//     data[0] = (-gyro_bias[0]/4  >> 8) & 0xFF; // Divide by 4 to get 32.9 LSB per deg/s to conform to expected bias input format
//     data[1] = (-gyro_bias[0]/4)       & 0xFF; // Biases are additive, so change sign on calculated average gyro biases
//     data[2] = (-gyro_bias[1]/4  >> 8) & 0xFF;
//     data[3] = (-gyro_bias[1]/4)       & 0xFF;
//     data[4] = (-gyro_bias[2]/4  >> 8) & 0xFF;
//     data[5] = (-gyro_bias[2]/4)       & 0xFF;

//     // Push gyro biases to hardware registers
//     writeByte(MPU9150_I2C_ADDRESS, XG_OFFS_USRH, data[0]);
//     writeByte(MPU9150_I2C_ADDRESS, XG_OFFS_USRL, data[1]);
//     writeByte(MPU9150_I2C_ADDRESS, YG_OFFS_USRH, data[2]);
//     writeByte(MPU9150_I2C_ADDRESS, YG_OFFS_USRL, data[3]);
//     writeByte(MPU9150_I2C_ADDRESS, ZG_OFFS_USRH, data[4]);
//     writeByte(MPU9150_I2C_ADDRESS, ZG_OFFS_USRL, data[5]);

//     // Output scaled gyro biases for display in the main program
//     dest1[0] = (float) gyro_bias[0]/(float) gyrosensitivity;
//     dest1[1] = (float) gyro_bias[1]/(float) gyrosensitivity;
//     dest1[2] = (float) gyro_bias[2]/(float) gyrosensitivity;

//     // Construct the accelerometer biases for push to the hardware accelerometer bias registers. These registers contain
//     // factory trim values which must be added to the calculated accelerometer biases; on boot up these registers will hold
//     // non-zero values. In addition, bit 0 of the lower byte must be preserved since it is used for temperature
//     // compensation calculations. Accelerometer bias registers expect bias input as 2048 LSB per g, so that
//     // the accelerometer biases calculated above must be divided by 8.
//     int32_t accel_bias_reg[3] = {0, 0, 0}; // A place to hold the factory accelerometer trim biases
//     readBytes(MPU9150_I2C_ADDRESS, XA_OFFSET_H, 2, &data[0]); // Read factory accelerometer trim values
//     accel_bias_reg[0] = (int16_t) ((int16_t)data[0] << 8) | data[1];
//     readBytes(MPU9150_I2C_ADDRESS, YA_OFFSET_H, 2, &data[0]);
//     accel_bias_reg[1] = (int16_t) ((int16_t)data[0] << 8) | data[1];
//     readBytes(MPU9150_I2C_ADDRESS, ZA_OFFSET_H, 2, &data[0]);
//     accel_bias_reg[2] = (int16_t) ((int16_t)data[0] << 8) | data[1];

//     uint32_t mask = 1uL; // Define mask for temperature compensation bit 0 of lower byte of accelerometer bias registers
//     uint8_t mask_bit[3] = {0, 0, 0}; // Define array to hold mask bit for each accelerometer bias axis

//     for(ii = 0; ii < 3; ii++) {
//         // If temperature compensation bit is set, record that fact in mask_bit
//         if(accel_bias_reg[ii] & mask) mask_bit[ii] = 0x01;
//     }

//     // Construct total accelerometer bias, including calculated average accelerometer bias from above
//     accel_bias_reg[0] -= (accel_bias[0]/8); // Subtract calculated averaged accelerometer bias scaled to 2048 LSB/g (16 g full scale)
//     accel_bias_reg[1] -= (accel_bias[1]/8);
//     accel_bias_reg[2] -= (accel_bias[2]/8);

//     data[0] = (accel_bias_reg[0] >> 8) & 0xFF;
//     data[1] = (accel_bias_reg[0])      & 0xFF;
//     data[1] = data[1] | mask_bit[0]; // preserve temperature compensation bit when writing back to accelerometer bias registers
//     data[2] = (accel_bias_reg[1] >> 8) & 0xFF;
//     data[3] = (accel_bias_reg[1])      & 0xFF;
//     data[3] = data[3] | mask_bit[1]; // preserve temperature compensation bit when writing back to accelerometer bias registers
//     data[4] = (accel_bias_reg[2] >> 8) & 0xFF;
//     data[5] = (accel_bias_reg[2])      & 0xFF;
//     data[5] = data[5] | mask_bit[2]; // preserve temperature compensation bit when writing back to accelerometer bias registers

//     // Push accelerometer biases to hardware registers
//     writeByte(MPU9150_I2C_ADDRESS, XA_OFFSET_H, data[0]);
//     writeByte(MPU9150_I2C_ADDRESS, XA_OFFSET_L_TC, data[1]);
//     writeByte(MPU9150_I2C_ADDRESS, YA_OFFSET_H, data[2]);
//     writeByte(MPU9150_I2C_ADDRESS, YA_OFFSET_L_TC, data[3]);
//     writeByte(MPU9150_I2C_ADDRESS, ZA_OFFSET_H, data[4]);
//     writeByte(MPU9150_I2C_ADDRESS, ZA_OFFSET_L_TC, data[5]);

//     // Output scaled accelerometer biases for display in the main program
//     dest2[0] = (float)accel_bias[0]/(float)accelsensitivity;
//     dest2[1] = (float)accel_bias[1]/(float)accelsensitivity;
//     dest2[2] = (float)accel_bias[2]/(float)accelsensitivity;
// }

// int16_t readTempData() {
//     uint8_t rawData[2];  // x/y/z gyro register data stored here
//     portedReadBytes(MPU9150_I2C_ADDRESS, TEMP_OUT_H, 2, &rawData[0]);  // Read the two raw data registers sequentially into data array
//     return ((int16_t)rawData[0] << 8) | rawData[1] ;  // Turn the MSB and LSB into a 16-bit value
// }

// void readAccelData(int16_t * destination) {
// 	uint8_t rawData[6];  // x/y/z accel register data stored here
//     // Tell the MPU6050 to position the internal register pointer to register MPU9150_ACCEL_XOUT_H.
// 	portedReadBytes(MPU9150_I2C_ADDRESS, MPU9150_ACCEL_XOUT_H, 6, &rawData[0]);    // Read the six raw data registers into data array
// 	destination[0] = ((int16_t)rawData[0] << 8) | rawData[1] ;         // Turn the MSB and LSB into a signed 16-bit value
// 	destination[1] = ((int16_t)rawData[2] << 8) | rawData[3] ;
// 	destination[2] = ((int16_t)rawData[4] << 8) | rawData[5] ;
// }

// void mpu9150_init() {
// 	printf("mpu9150 initialization start.\n");

//     // wake up device
//     writeByte(MPU9150_I2C_ADDRESS, MPU9150_PWR_MGMT_1, 0x00); // Clear sleep mode bit (6), enable all sensors
//     delay_in_ms(100); // Delay 100 ms for PLL to get established on x-axis gyro; should check for PLL ready interrupt

//     // get stable time source
//     writeByte(MPU9150_I2C_ADDRESS, MPU9150_PWR_MGMT_1, 0x01);  // Set clock source to be PLL with x-axis gyroscope reference, bits 2:0 = 001
//     delay_in_ms(200);


//     // Read the WHO_AM_I register, this is a good test of communication
// 	uint8_t mpu = readByte(MPU9150_I2C_ADDRESS, WHO_AM_I_MPU9150);  // Read WHO_AM_I register for MPU-9150

//     delay_in_ms(1000);

// 	// WHO_AM_I should always be 0x68
// 	if(mpu == MPU9150_I2C_ADDRESS) {
//         printf("mpu9150 found!\n");
//         while(true) {
//             readAccelData(accelCount);  // Read the x/y/z adc values
//             getAres();

//             // Now we'll calculate the accleration value into actual g's
//             ax = (float)accelCount[0]*aRes;  // get actual g value, this depends on scale being set
//             ay = (float)accelCount[1]*aRes;
//             az = (float)accelCount[2]*aRes;

//             printf("accel_x: %g, accel_y: %g, accel_z: %g\n", ax, ay, az);
//             delay_in_ms(500);
//         }
//     } else {
//         printf("mpu9150 is not found!\nAttempting to restart in 10 seconds...\n");
//         delay_in_ms(10000);

//         printf("Restarting now.\n");
//         fflush(stdout);
//         esp_restart();
//     }

// }

// void mpu_setup() {
// 	// Read the WHO_AM_I register, this is a good test of communication
// 	uint8_t c = readByte(MPU9150_I2C_ADDRESS, WHO_AM_I_MPU9150);  // Read WHO_AM_I register for MPU-9150

//     delay_in_ms(1000);

// 	// WHO_AM_I should always be 0x68
// 	if (c == MPU9150_I2C_ADDRESS) {
// 		printf("MPU9150 is online...");

// 		MPU6050_selftest(SelfTest); // Start by performing self test and reporting values

// 		if(SerialDebug) {
//             // printf(SelfTest[0],1); printf("% of factory value");
// 			printf("x-axis self test: acceleration trim within %g percents of factory value", SelfTest[0]);
// 			printf("y-axis self test: acceleration trim within %g percents of factory value", SelfTest[1]);
// 			printf("z-axis self test: acceleration trim within %g percents of factory value", SelfTest[2]);
// 			printf("x-axis self test: gyration trim within %g percents of factory value", SelfTest[3]);
// 			printf("y-axis self test: gyration trim within %g percents of factory value", SelfTest[4]);
// 			printf("z-axis self test: gyration trim within %g percents of factory value", SelfTest[5]);
// 		}
// 		if( SelfTest[0] < 1.0f && SelfTest[1] < 1.0f && SelfTest[2] < 1.0f &&
// 			SelfTest[3] < 1.0f && SelfTest[4] < 1.0f && SelfTest[5] < 1.0f ) {
// 			delay_in_ms(1000);
// 		}

// 		MPU9150_calibrate(gyroBias, accelBias); // Calibrate gyro and accelerometers, load biases in bias registers

//         delay_in_ms(1000);

// 		// initMPU9150(); // Inititalize and configure accelerometer and gyroscope
// 		// printf("MPU9150 initialized for active data mode...."); // Initialize device for active mode read of acclerometer, gyroscope, and temperature
//         //
// 		// // Read the WHO_AM_I register of the magnetometer, this is a good test of communication
// 		// uint8_t c = readByte(AK8975A_ADDRESS, WHO_AM_I_AK8975A);  // Read WHO_AM_I register for AK8975A
// 		// delay_in_ms(1000);
//         //
// 		// Get magnetometer calibration from AK8975A ROM
// 		// initAK8975A(magCalibration);
// 		// if(SerialDebug) {
// 		// 	printf("Magnetometer calibration values: ");
// 		// 	printf("X-Axis sensitivity adjustment value "); printf(magCalibration[0], 2);
// 		// 	printf("Y-Axis sensitivity adjustment value "); printf(magCalibration[1], 2);
// 		// 	printf("Z-Axis sensitivity adjustment value "); printf(magCalibration[2], 2);
// 		// }

// 		delay_in_ms(1000);

// 		MagRate = 10; // set magnetometer read rate in Hz; 10 to 100 (max) Hz are reasonable values
// 	}
// 	else {
// 		printf("Could not connect to MPU9150: %04x", c);
// 	}
// }
