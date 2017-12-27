// #ifndef MPU6050_H_
// 	#define MPU6050_H_
//
// 	#define PIN_SDA 21
// 	#define PIN_CLK 22
// 	#define I2C_FREQ_HZ 1000            // I2C master clock frequency
// 	#define MPU6050_I2C_ADDRESS 0x68    // I2C address of MPU6050
// 	#define WHO_AM_I_MPU6050 0x75       // Should return 0x68
//
// 	#define MPU6050_ACCEL_XOUT_H     0x3B
// 	#define MPU6050_ACCEL_XOUT_L     0x3C
// 	#define MPU6050_ACCEL_YOUT_H     0x3D
// 	#define MPU6050_ACCEL_YOUT_L     0x3E
// 	#define MPU6050_ACCEL_ZOUT_H     0x3F
// 	#define MPU6050_ACCEL_ZOUT_L     0x40
// 	#define MPU6050_TEMP_OUT_H       0x41
// 	#define MPU6050_TEMP_OUT_L       0x42
// 	#define MPU6050_GYRO_XOUT_H      0x43
// 	#define MPU6050_GYRO_XOUT_L      0x44
// 	#define MPU6050_GYRO_YOUT_H      0x45
// 	#define MPU6050_GYRO_YOUT_L      0x46
// 	#define MPU6050_GYRO_ZOUT_H      0x47
// 	#define MPU6050_GYRO_ZOUT_L      0x48
//
// 	#define XGOFFS_TC        0x00 // Bit 7 PWR_MODE, bits 6:1 XG_OFFS_TC, bit 0 OTP_BNK_VLD
// 	#define YGOFFS_TC        0x01
// 	#define ZGOFFS_TC        0x02
// 	#define X_FINE_GAIN      0x03 // [7:0] fine gain
// 	#define Y_FINE_GAIN      0x04
// 	#define Z_FINE_GAIN      0x05
// 	#define XA_OFFSET_H      0x06 // User-defined trim values for accelerometer
// 	#define XA_OFFSET_L_TC   0x07
// 	#define YA_OFFSET_H      0x08
// 	#define YA_OFFSET_L_TC   0x09
// 	#define ZA_OFFSET_H      0x0A
// 	#define ZA_OFFSET_L_TC   0x0B
// 	#define SELF_TEST_X      0x0D
// 	#define SELF_TEST_Y      0x0E
// 	#define SELF_TEST_Z      0x0F
// 	#define SELF_TEST_A      0x10
// 	#define XG_OFFS_USRH     0x13  // User-defined trim values for gyroscope, populate with calibration routine
// 	#define XG_OFFS_USRL     0x14
// 	#define YG_OFFS_USRH     0x15
// 	#define YG_OFFS_USRL     0x16
// 	#define ZG_OFFS_USRH     0x17
// 	#define ZG_OFFS_USRL     0x18
//
// 	#define FF_THR           0x1D  // Free-fall
// 	#define FF_DUR           0x1E  // Free-fall
// 	#define MOT_THR          0x1F  // Motion detection threshold bits [7:0]
// 	#define MOT_DUR          0x20  // Duration counter threshold for motion interrupt generation, 1 kHz rate, LSB = 1 ms
// 	#define ZMOT_THR         0x21  // Zero-motion detection threshold bits [7:0]
// 	#define ZRMOT_DUR        0x22  // Duration counter threshold for zero motion interrupt generation, 16 Hz rate, LSB = 64 ms
// 	#define FIFO_EN          0x23
//
// 	#define I2C_MST_CTRL     0x24
// 	#define I2C_SLV0_ADDR    0x25
// 	#define I2C_SLV0_REG     0x26
// 	#define I2C_SLV0_CTRL    0x27
// 	#define I2C_SLV1_ADDR    0x28
// 	#define I2C_SLV1_REG     0x29
// 	#define I2C_SLV1_CTRL    0x2A
// 	#define I2C_SLV2_ADDR    0x2B
// 	#define I2C_SLV2_REG     0x2C
// 	#define I2C_SLV2_CTRL    0x2D
// 	#define I2C_SLV3_ADDR    0x2E
// 	#define I2C_SLV3_REG     0x2F
// 	#define I2C_SLV3_CTRL    0x30
// 	#define I2C_SLV4_ADDR    0x31
// 	#define I2C_SLV4_REG     0x32
// 	#define I2C_SLV4_DO      0x33
// 	#define I2C_SLV4_CTRL    0x34
// 	#define I2C_SLV4_DI      0x35
// 	#define I2C_MST_STATUS   0x36
//
// 	#define INT_PIN_CFG      0x37
// 	#define INT_ENABLE       0x38
// 	#define DMP_INT_STATUS   0x39  // Check DMP interrupt
// 	#define INT_STATUS       0x3A
//
// 	#define USER_CTRL 0x6A  // Bit 7 enable DMP, bit 3 reset DMP
// 	#define MPU6050_PWR_MGMT_1 0x6B
// 	#define MPU6050_PWR_MGMT_2 0x6C
//
// 	#define SMPLRT_DIV       0x19
// 	#define CONFIG           0x1A
// 	#define GYRO_CONFIG      0x1B
// 	#define ACCEL_CONFIG     0x1C
// 	#define SELF_TEST_X      0x0D
// 	#define SELF_TEST_Y      0x0E
// 	#define SELF_TEST_Z      0x0F
// 	#define SELF_TEST_A      0x10
//
// 	#define FIFO_COUNTH      0x72
// 	#define FIFO_COUNTL      0x73
// 	#define FIFO_R_W         0x74
//
// 	#define ACK_VAL 0x0  /*!< I2C ack value */
// 	#define NACK_VAL 0x1  /*!< I2C nack value */
// 	#define ACK_CHECK_EN   0x1     /*!< I2C master will check ack from slave*/
// 	#define ACK_CHECK_DIS  0x0     /*!< I2C master will not check ack from slave */
//
// 	void sensorStart();
// 	void sensorReset();
// 	void sensorStop();
//
// 	void readAccelData(int16_t * destination);
// #endif
