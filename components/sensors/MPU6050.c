#include "helper_functions.h"
#include "MPU6050.h"

// Set initial input parameters
enum Ascale {
	AFS_2G = 0,
	AFS_4G,
	AFS_8G,
	AFS_16G
};

enum Gscale {
	GFS_250DPS = 0,
	GFS_500DPS,
	GFS_1000DPS,
	GFS_2000DPS
};

// Specify sensor full scale
uint8_t Gscale = GFS_250DPS,
		Ascale = AFS_2G;
float aRes, gRes, mRes; // scale resolutions per LSB for the sensors

uint32_t lastUpdate = 0, firstUpdate = 0; // used to calculate integration interval
uint32_t Now = 0;        // used to calculate integration interval


// Variables to hold latest sensor data values
float ax, ay, az, gx, gy, gz, mx, my, mz;

// Arrays for sending via network
float send_ax[100], send_ay[100], send_az[100];
double send_a_time[100];

time_t rawtime_now = 0;
char strftime_buf[64];
struct tm timeinfo = { 0 };
int retry = 0;
const int retry_count = 10;

int send_count = 40,
	send_iter = 0;

char measure_msg[2002];
char buffer[10];
char* sprinf_mask = "%f";

// JSON headers
char start_json[] = "{\"data_x\": ["; // 12
char end_json[] = "]}"; // 2
// Divider substring after each measurement - ',' or ';'
char divider_string[] = ","; // or ';'

uint8_t message_length, decincrent = 0;

// String length sizing based on various values
uint8_t before_p_l = 1,
	p_l = 1,
	after_p_l = 6,
	divider_l = 1,
	eol_l = 1,
	json_h_l = 14;

// Length for a single measurement based on lengths
// for main and floating part + point length
// uint8_t measure_l = before_p_l + p_l + after_p_l;
uint8_t measure_l = 8;

// Stores the 16-bit signed ..
int16_t accelCount[3],  // .. accelerometer sensor output
		gyroCount[3],   // .. gyro sensor output
		magCount[3];    // .. magnetometer sensor output

float magCalibration[3] = {0, 0, 0},    // Factory mag calibration
	  magbias[3] = {0, 0, 0},           // and mag bias.
	  gyroBias[3] = {0, 0, 0},          // Bias corrections for accelerometer
	  accelBias[3] = {0, 0, 0};         // and gyroscope.

int16_t tempCount;     // Stores the raw internal chip temperature counts
float temperature;     // temperature in degrees Centigrade

float SelfTest[6];
bool SerialDebug = true;

mqtt_client *passed_mqtt_client_object;

// i2c master initialization
void i2c_master_init() {
	printf("i2c bus initialization...\n");
	i2c_config_t conf;
	conf.mode = I2C_MODE_MASTER;
	conf.sda_io_num = PIN_SDA;
	conf.scl_io_num = PIN_CLK;
	conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
	conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
	conf.master.clk_speed = 1000;
	i2c_param_config(I2C_NUM_0, &conf);
	i2c_driver_install(I2C_NUM_0, I2C_MODE_MASTER, 0, 0, 0);
}

uint8_t readByte(uint8_t address, uint8_t subAddress) {
	uint8_t data;  // will store the register data

	i2c_cmd_handle_t cmd;
	cmd = i2c_cmd_link_create();    // Initialize the Tx buffer queue
	i2c_master_start(cmd);          // Queue starting bit
	i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_WRITE, ACK_CHECK_EN);     // queue to write slave i2c address to bus
	i2c_master_write_byte(cmd, subAddress, ACK_CHECK_EN);  // queue to write slave's register i2c address to bus
	i2c_master_stop(cmd);           // Queue stopping bit
	i2c_master_cmd_begin(I2C_NUM_0, cmd, 100);
	i2c_cmd_link_delete(cmd);

	cmd = i2c_cmd_link_create();
	i2c_master_start(cmd);
	i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_READ, ACK_CHECK_EN);
	i2c_master_read_byte(cmd, &data, NACK_VAL);
	i2c_master_stop(cmd);
	i2c_master_cmd_begin(I2C_NUM_0, cmd, 100);
	i2c_cmd_link_delete(cmd);

	return data;   // return data read from slave register
}

// Read and write protocols
void writeByte(uint8_t address, uint8_t subAddress, uint8_t data) {
	i2c_cmd_handle_t cmd;
	cmd = i2c_cmd_link_create();

	i2c_master_start(cmd);
	i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_WRITE, ACK_CHECK_EN);     // queue to write slave i2c address to bus
	i2c_master_write_byte(cmd, subAddress, ACK_CHECK_EN);  // queue to write slave's register i2c address to bus
	i2c_master_write_byte(cmd, data, ACK_CHECK_EN);
	i2c_master_stop(cmd);
	i2c_master_cmd_begin(I2C_NUM_0, cmd, 500);
	// esp_err_t ret = i2c_master_cmd_begin(I2C_MASTER_NUM, cmd, 1000);
	i2c_cmd_link_delete(cmd);
}

void readBytes(uint8_t address, uint8_t subAddress, uint8_t count, uint8_t* destination_pointer) {
	i2c_cmd_handle_t cmd;

	cmd = i2c_cmd_link_create();
	i2c_master_start(cmd);
	i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_WRITE, ACK_CHECK_EN);
	i2c_master_write_byte(cmd, subAddress, ACK_CHECK_EN);
	i2c_master_stop(cmd);
	i2c_master_cmd_begin(I2C_NUM_0, cmd, 5);
	i2c_cmd_link_delete(cmd);

	cmd = i2c_cmd_link_create();
	i2c_master_start(cmd);
	i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_READ, ACK_CHECK_EN);
	// i2c_master_read(cmd, destination_pointer, count, 0);
	uint8_t ii, nack;
	for(ii = 0; ii < count; ii++) {
		nack = (ii == count-1) ? NACK_VAL : ACK_VAL;    // NACK_VAL for last reading
		i2c_master_read_byte(cmd, destination_pointer+ii, nack);
	}
	i2c_master_stop(cmd);
	i2c_master_cmd_begin(I2C_NUM_0, cmd, 5);
	i2c_cmd_link_delete(cmd);
}

// ==========================================================================
// Set of useful function to access acceleration. gyroscope, magnetometer, and temperature data
// ==========================================================================
void getGres() {
	switch (Gscale) {
		// Possible gyro scales (and their register bit settings) are:
		// 250 DPS (00), 500 DPS (01), 1000 DPS (10), and 2000 DPS  (11).
		// Here's a bit of an algorith to calculate DPS/(ADC tick) based on that 2-bit value:
		case GFS_250DPS:
			gRes = 250.0/32768.0;
			break;
		case GFS_500DPS:
			gRes = 500.0/32768.0;
			break;
		case GFS_1000DPS:
			gRes = 1000.0/32768.0;
			break;
		case GFS_2000DPS:
			gRes = 2000.0/32768.0;
			break;
	}
}
void getAres() {
	switch (Ascale) {
		// Possible accelerometer scales (and their register bit settings) are:
		// 2 Gs (00), 4 Gs (01), 8 Gs (10), and 16 Gs  (11).
		// Here's a bit of an algorith to calculate DPS/(ADC tick) based on that 2-bit value:
		case AFS_2G:
			aRes = 2.0/32768.0;
			break;
		case AFS_4G:
			aRes = 4.0/32768.0;
			break;
		case AFS_8G:
			aRes = 8.0/32768.0;
			break;
		case AFS_16G:
			aRes = 16.0/32768.0;
			break;
	}
}

// Accelerometer and gyroscope self test; check calibration wrt factory settings
// Should return percent deviation from factory trim values, +/- 14 or less deviation is a pass
void MPU6050_selftest(float * destination) {
	uint8_t rawData[4],
			selfTest[6];
	float factoryTrim[6];

	mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, "sensor test", 11, 0, 0);

	// Configure the accelerometer for self-test
	writeByte(MPU6050_I2C_ADDRESS, ACCEL_CONFIG, 0xF0); // Enable self test on all three axes and set accelerometer range to +/- 8 g
	writeByte(MPU6050_I2C_ADDRESS, GYRO_CONFIG,  0xE0); // Enable self test on all three axes and set gyro range to +/- 250 degrees/s
	delay_in_ms(250);  // Delay a while to let the device execute the self-test
	rawData[0] = readByte(MPU6050_I2C_ADDRESS, SELF_TEST_X); // X-axis self-test results
	rawData[1] = readByte(MPU6050_I2C_ADDRESS, SELF_TEST_Y); // Y-axis self-test results
	rawData[2] = readByte(MPU6050_I2C_ADDRESS, SELF_TEST_Z); // Z-axis self-test results
	rawData[3] = readByte(MPU6050_I2C_ADDRESS, SELF_TEST_A); // Mixed-axis self-test results
	// Extract the acceleration test results first
	selfTest[0] = (rawData[0] >> 3) | (rawData[3] & 0x30) >> 4 ; // XA_TEST result is a five-bit unsigned integer
	selfTest[1] = (rawData[1] >> 3) | (rawData[3] & 0x0C) >> 4 ; // YA_TEST result is a five-bit unsigned integer
	selfTest[2] = (rawData[2] >> 3) | (rawData[3] & 0x03) >> 4 ; // ZA_TEST result is a five-bit unsigned integer
	// Extract the gyration test results first
	selfTest[3] = rawData[0]  & 0x1F ; // XG_TEST result is a five-bit unsigned integer
	selfTest[4] = rawData[1]  & 0x1F ; // YG_TEST result is a five-bit unsigned integer
	selfTest[5] = rawData[2]  & 0x1F ; // ZG_TEST result is a five-bit unsigned integer
	// Process results to allow final comparison with factory set values
	factoryTrim[0] = (4096.0*0.34)*(pow( (0.92/0.34) , (((float)selfTest[0] - 1.0)/30.0))); // FT[Xa] factory trim calculation
	factoryTrim[1] = (4096.0*0.34)*(pow( (0.92/0.34) , (((float)selfTest[1] - 1.0)/30.0))); // FT[Ya] factory trim calculation
	factoryTrim[2] = (4096.0*0.34)*(pow( (0.92/0.34) , (((float)selfTest[2] - 1.0)/30.0))); // FT[Za] factory trim calculation
	factoryTrim[3] =  ( 25.0*131.0)*(pow( 1.046 , ((float)selfTest[3] - 1.0) ));             // FT[Xg] factory trim calculation
	factoryTrim[4] =  (-25.0*131.0)*(pow( 1.046 , ((float)selfTest[4] - 1.0) ));             // FT[Yg] factory trim calculation
	factoryTrim[5] =  ( 25.0*131.0)*(pow( 1.046 , ((float)selfTest[5] - 1.0) ));             // FT[Zg] factory trim calculation

	// Output self-test results and factory trim calculation if desired
	// if(SerialDebug) {
	//     printf("%d ", selfTest[0]); printf("%d ", selfTest[1]); printf("%d\n", selfTest[2]);
	//     printf("%d ", selfTest[3]); printf("%d ", selfTest[4]); printf("%d\n", selfTest[5]);
	//     printf("%d ", factoryTrim[0]); printf("%d ", factoryTrim[1]); printf("%d\n", factoryTrim[2]);
	//     printf("%d ", factoryTrim[3]); printf("%d ", factoryTrim[4]); printf("%d\n", factoryTrim[5]);
	// }

	// Report results as a ratio of (STR - FT)/FT; the change from Factory Trim of the Self-Test Response
	// To get to percent, must multiply by 100 and subtract result from 100
	for (int i = 0; i < 6; i++) {
		// Report percent differences
		destination[i] = 100.0 + 100.0*((float)selfTest[i] - factoryTrim[i])/factoryTrim[i];
	}
	if(SerialDebug) {
		// printf(SelfTest[0],1); printf("% of factory value");
		printf("x-axis self test: acceleration trim within %g percents of factory value\n", SelfTest[0]);
		printf("y-axis self test: acceleration trim within %g percents of factory value\n", SelfTest[1]);
		printf("z-axis self test: acceleration trim within %g percents of factory value\n", SelfTest[2]);
		printf("x-axis self test: gyration trim within %g percents of factory value\n", SelfTest[3]);
		printf("y-axis self test: gyration trim within %g percents of factory value\n", SelfTest[4]);
		printf("z-axis self test: gyration trim within %g percents of factory value\n", SelfTest[5]);
	}
	if( SelfTest[0] < 1.0f && SelfTest[1] < 1.0f && SelfTest[2] < 1.0f &&
		SelfTest[3] < 1.0f && SelfTest[4] < 1.0f && SelfTest[5] < 1.0f ) {
		delay_in_ms(1000);
	}
}

// Function which accumulates gyro and accelerometer data after device initialization. It calculates the average
// of the at-rest readings and then loads the resulting offsets into accelerometer and gyro bias registers.
void MPU9150_calibrate(float * dest1, float * dest2) {
	uint8_t data[12]; // data array to hold accelerometer and gyro x, y, z, data
	uint16_t ii, packet_count, fifo_count;
	int32_t gyro_bias[3]  = {0, 0, 0},
			accel_bias[3] = {0, 0, 0};

	mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, "sensor calibrating", 18, 0, 0);

	// reset device, reset all registers, clear gyro and accelerometer bias registers
	writeByte(MPU6050_I2C_ADDRESS, MPU6050_PWR_MGMT_1, 0x80); // Write a one to bit 7 reset bit; toggle reset device
	delay_in_ms(100);

	// get stable time source
	// Set clock source to be PLL with x-axis gyroscope reference, bits 2:0 = 001
	writeByte(MPU6050_I2C_ADDRESS, MPU6050_PWR_MGMT_1, 0x01);
	writeByte(MPU6050_I2C_ADDRESS, MPU6050_PWR_MGMT_2, 0x00);
	delay_in_ms(200);

	// Configure device for bias calculation
	writeByte(MPU6050_I2C_ADDRESS, INT_ENABLE, 0x00);   // Disable all interrupts
	writeByte(MPU6050_I2C_ADDRESS, FIFO_EN, 0x00);      // Disable FIFO
	writeByte(MPU6050_I2C_ADDRESS, MPU6050_PWR_MGMT_1, 0x00);   // Turn on internal clock source
	writeByte(MPU6050_I2C_ADDRESS, I2C_MST_CTRL, 0x00); // Disable I2C master
	writeByte(MPU6050_I2C_ADDRESS, USER_CTRL, 0x00);    // Disable FIFO and I2C master modes
	writeByte(MPU6050_I2C_ADDRESS, USER_CTRL, 0x0C);    // Reset FIFO and DMP
	delay_in_ms(150);

	// Configure MPU6050 gyro and accelerometer for bias calculation
	writeByte(MPU6050_I2C_ADDRESS, CONFIG, 0x01);      // Set low-pass filter to 188 Hz
	writeByte(MPU6050_I2C_ADDRESS, SMPLRT_DIV, 0x00);  // Set sample rate to 1 kHz
	writeByte(MPU6050_I2C_ADDRESS, GYRO_CONFIG, 0x00);  // Set gyro full-scale to 250 degrees per second, maximum sensitivity
	writeByte(MPU6050_I2C_ADDRESS, ACCEL_CONFIG, 0x00); // Set accelerometer full-scale to 2 g, maximum sensitivity

	uint16_t  gyrosensitivity  = 131;   // = 131 LSB/degrees/sec
	uint16_t  accelsensitivity = 16384;  // = 16384 LSB/g

	// Configure FIFO to capture accelerometer and gyro data for bias calculation
	writeByte(MPU6050_I2C_ADDRESS, USER_CTRL, 0x40);   // Enable FIFO
	writeByte(MPU6050_I2C_ADDRESS, FIFO_EN, 0x78);     // Enable gyro and accelerometer sensors for FIFO  (max size 1024 bytes in MPU-6050)
	delay_in_ms(80); // accumulate 80 samples in 80 milliseconds = 960 bytes

	// At end of sample accumulation, turn off FIFO sensor read
	writeByte(MPU6050_I2C_ADDRESS, FIFO_EN, 0x00);        // Disable gyro and accelerometer sensors for FIFO
	readBytes(MPU6050_I2C_ADDRESS, FIFO_COUNTH, 2, &data[0]); // read FIFO sample count
	fifo_count = ((uint16_t)data[0] << 8) | data[1];
	packet_count = fifo_count/12;// How many sets of full gyro and accelerometer data for averaging

	for (ii = 0; ii < packet_count; ii++) {
		int16_t accel_temp[3] = {0, 0, 0},
				gyro_temp[3] = {0, 0, 0};
		readBytes(MPU6050_I2C_ADDRESS, FIFO_R_W, 12, &data[0]); // read data for averaging
		accel_temp[0] = (int16_t) (((int16_t)data[0] << 8) | data[1]  ) ;  // Form signed 16-bit integer for each sample in FIFO
		accel_temp[1] = (int16_t) (((int16_t)data[2] << 8) | data[3]  ) ;
		accel_temp[2] = (int16_t) (((int16_t)data[4] << 8) | data[5]  ) ;
		gyro_temp[0]  = (int16_t) (((int16_t)data[6] << 8) | data[7]  ) ;
		gyro_temp[1]  = (int16_t) (((int16_t)data[8] << 8) | data[9]  ) ;
		gyro_temp[2]  = (int16_t) (((int16_t)data[10] << 8) | data[11]) ;

		accel_bias[0] += (int32_t) accel_temp[0]; // Sum individual signed 16-bit biases to get accumulated signed 32-bit biases
		accel_bias[1] += (int32_t) accel_temp[1];
		accel_bias[2] += (int32_t) accel_temp[2];
		gyro_bias[0]  += (int32_t) gyro_temp[0];
		gyro_bias[1]  += (int32_t) gyro_temp[1];
		gyro_bias[2]  += (int32_t) gyro_temp[2];
	}
	accel_bias[0] /= (int32_t) packet_count; // Normalize sums to get average count biases
	accel_bias[1] /= (int32_t) packet_count;
	accel_bias[2] /= (int32_t) packet_count;
	gyro_bias[0]  /= (int32_t) packet_count;
	gyro_bias[1]  /= (int32_t) packet_count;
	gyro_bias[2]  /= (int32_t) packet_count;

	if(accel_bias[2] > 0L) {
		// Remove gravity from the z-axis accelerometer bias calculation
		accel_bias[2] -= (int32_t) accelsensitivity;
	}
	else {
		accel_bias[2] += (int32_t) accelsensitivity;
	}

	// Construct the gyro biases for push to the hardware gyro bias registers, which are reset to zero upon device startup
	data[0] = (-gyro_bias[0]/4  >> 8) & 0xFF; // Divide by 4 to get 32.9 LSB per deg/s to conform to expected bias input format
	data[1] = (-gyro_bias[0]/4)       & 0xFF; // Biases are additive, so change sign on calculated average gyro biases
	data[2] = (-gyro_bias[1]/4  >> 8) & 0xFF;
	data[3] = (-gyro_bias[1]/4)       & 0xFF;
	data[4] = (-gyro_bias[2]/4  >> 8) & 0xFF;
	data[5] = (-gyro_bias[2]/4)       & 0xFF;

	// Push gyro biases to hardware registers
	writeByte(MPU6050_I2C_ADDRESS, XG_OFFS_USRH, data[0]);
	writeByte(MPU6050_I2C_ADDRESS, XG_OFFS_USRL, data[1]);
	writeByte(MPU6050_I2C_ADDRESS, YG_OFFS_USRH, data[2]);
	writeByte(MPU6050_I2C_ADDRESS, YG_OFFS_USRL, data[3]);
	writeByte(MPU6050_I2C_ADDRESS, ZG_OFFS_USRH, data[4]);
	writeByte(MPU6050_I2C_ADDRESS, ZG_OFFS_USRL, data[5]);

	// Output scaled gyro biases for display in the main program
	dest1[0] = (float) gyro_bias[0]/(float) gyrosensitivity;
	dest1[1] = (float) gyro_bias[1]/(float) gyrosensitivity;
	dest1[2] = (float) gyro_bias[2]/(float) gyrosensitivity;

	// Construct the accelerometer biases for push to the hardware accelerometer bias registers. These registers contain
	// factory trim values which must be added to the calculated accelerometer biases; on boot up these registers will hold
	// non-zero values. In addition, bit 0 of the lower byte must be preserved since it is used for temperature
	// compensation calculations. Accelerometer bias registers expect bias input as 2048 LSB per g, so that
	// the accelerometer biases calculated above must be divided by 8.

	int32_t accel_bias_reg[3] = {0, 0, 0}; // A place to hold the factory accelerometer trim biases
	readBytes(MPU6050_I2C_ADDRESS, XA_OFFSET_H, 2, &data[0]); // Read factory accelerometer trim values
	accel_bias_reg[0] = (int16_t) ((int16_t)data[0] << 8) | data[1];
	readBytes(MPU6050_I2C_ADDRESS, YA_OFFSET_H, 2, &data[0]);
	accel_bias_reg[1] = (int16_t) ((int16_t)data[0] << 8) | data[1];
	readBytes(MPU6050_I2C_ADDRESS, ZA_OFFSET_H, 2, &data[0]);
	accel_bias_reg[2] = (int16_t) ((int16_t)data[0] << 8) | data[1];

	uint32_t mask = 1uL; // Define mask for temperature compensation bit 0 of lower byte of accelerometer bias registers
	uint8_t mask_bit[3] = {0, 0, 0}; // Define array to hold mask bit for each accelerometer bias axis

	for(ii = 0; ii < 3; ii++) {
		// If temperature compensation bit is set, record that fact in mask_bit
		if(accel_bias_reg[ii] & mask) mask_bit[ii] = 0x01;
	}

	// Construct total accelerometer bias, including calculated average accelerometer bias from above
	accel_bias_reg[0] -= (accel_bias[0]/8); // Subtract calculated averaged accelerometer bias scaled to 2048 LSB/g (16 g full scale)
	accel_bias_reg[1] -= (accel_bias[1]/8);
	accel_bias_reg[2] -= (accel_bias[2]/8);

	data[0] = (accel_bias_reg[0] >> 8) & 0xFF;
	data[1] = (accel_bias_reg[0])      & 0xFF;
	data[1] = data[1] | mask_bit[0]; // preserve temperature compensation bit when writing back to accelerometer bias registers
	data[2] = (accel_bias_reg[1] >> 8) & 0xFF;
	data[3] = (accel_bias_reg[1])      & 0xFF;
	data[3] = data[3] | mask_bit[1]; // preserve temperature compensation bit when writing back to accelerometer bias registers
	data[4] = (accel_bias_reg[2] >> 8) & 0xFF;
	data[5] = (accel_bias_reg[2])      & 0xFF;
	data[5] = data[5] | mask_bit[2]; // preserve temperature compensation bit when writing back to accelerometer bias registers

	// Push accelerometer biases to hardware registers
	writeByte(MPU6050_I2C_ADDRESS, XA_OFFSET_H, data[0]);
	writeByte(MPU6050_I2C_ADDRESS, XA_OFFSET_L_TC, data[1]);
	writeByte(MPU6050_I2C_ADDRESS, YA_OFFSET_H, data[2]);
	writeByte(MPU6050_I2C_ADDRESS, YA_OFFSET_L_TC, data[3]);
	writeByte(MPU6050_I2C_ADDRESS, ZA_OFFSET_H, data[4]);
	writeByte(MPU6050_I2C_ADDRESS, ZA_OFFSET_L_TC, data[5]);

	// Output scaled accelerometer biases for display in the main program
	dest2[0] = (float)accel_bias[0]/(float)accelsensitivity;
	dest2[1] = (float)accel_bias[1]/(float)accelsensitivity;
	dest2[2] = (float)accel_bias[2]/(float)accelsensitivity;
}

void readAccelData(int16_t * destination) {
	uint8_t rawData[6];  // x/y/z accel register data stored here
	// Tell the MPU6050 to position the internal register pointer to register MPU6050_ACCEL_XOUT_H.
	readBytes(MPU6050_I2C_ADDRESS, MPU6050_ACCEL_XOUT_H, 6, &rawData[0]);  // Read the six raw data registers into data array
	destination[0] = ((int16_t)rawData[0] << 8) | rawData[1] ;  // Turn the MSB and LSB into a signed 16-bit value
	destination[1] = ((int16_t)rawData[2] << 8) | rawData[3] ;
	destination[2] = ((int16_t)rawData[4] << 8) | rawData[5] ;
}

int16_t readTempData() {
	uint8_t rawData[2];  // x/y/z gyro register data stored here
	readBytes(MPU6050_I2C_ADDRESS, MPU6050_TEMP_OUT_H, 2, &rawData[0]);  // Read the two raw data registers sequentially into data array
	return ((int16_t)rawData[0] << 8) | rawData[1] ;  // Turn the MSB and LSB into a 16-bit value
}

// Start position values
float 	ax_0, ay_0, az_0,
		gx_0, gy_0, gz_0,
		mx_0, my_0, mz_0;

// Determine the start position of accelerometer
void determineStartPosition() {
	unsigned short ticker, limit = 100;

	int16_t accelCount_mean[3];
	float ax_mean, ay_mean, az_mean;

	// Measure the start acceleration
	readAccelData(accelCount_mean);
	getAres();
	ax_0 = (float)accelCount_mean[0]*aRes;
	ay_0 = (float)accelCount_mean[1]*aRes;
	az_0 = (float)accelCount_mean[2]*aRes;

	for(ticker = 0; ticker < limit; ticker++) {
		readAccelData(accelCount);
		getAres();

		ax_mean = (float)accelCount[0]*aRes;
		ay_mean = (float)accelCount[1]*aRes;
		az_mean = (float)accelCount[2]*aRes;

		ax_0 = (ax_0 + ax_mean)/2.;
		ay_0 = (ay_0 + ay_mean)/2.;
		az_0 = (az_0 + az_mean)/2.;

		printf("Start position is: %g, %g, %g\n", ax_0, ay_0, az_0);
	}
}

void notifyAboutKnock() {
	// char *failure_letter = "stuk!";
	// mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, failure_letter, 5, 0, 0);
}

void sendMQTTOnce() {
	printf("forming a message to send..\n");
	measure_msg[0] = 0; 	// clearing output string

	// form a JSON by wrapping data in a object format
	strcat(measure_msg, "{");

	strcat(measure_msg, "\"data_x\": ");
	strcat(measure_msg, "[");
	for(send_iter = 0; send_iter < send_count; send_iter++) {
		// 9 for main part + float part + point + eol
		snprintf(buffer, 9, sprinf_mask, send_ax[send_iter]);
		strcat(measure_msg, buffer);
		if(send_iter != send_count-1) strcat(measure_msg, divider_string);
	}
	strcat(measure_msg, "], ");

	// strcat(measure_msg, "\"data_y\": ");
	// strcat(measure_msg, "[");
	// for(send_iter = 0; send_iter < send_count; send_iter++) {
	// 	// 9 for main part + float part + point + eol
	// 	snprintf(buffer, 9, sprinf_mask, send_ay[send_iter]);
	// 	strcat(measure_msg, buffer);
	// 	if(send_iter != send_count-1) strcat(measure_msg, divider_string);
	// }
	// strcat(measure_msg, "], ");
	//
	// strcat(measure_msg, "\"data_z\": ");
	// strcat(measure_msg, "[");
	// for(send_iter = 0; send_iter < send_count; send_iter++) {
	// 	// 9 for main part + float part + point + eol
	// 	snprintf(buffer, 9, sprinf_mask, send_az[send_iter]);
	// 	strcat(measure_msg, buffer);
	// 	if(send_iter != send_count-1) strcat(measure_msg, divider_string);
	// }
	// strcat(measure_msg, "], ");

	strcat(measure_msg, "\"data_t\": ");
	strcat(measure_msg, "[");
	for(send_iter = 0; send_iter < send_count; send_iter++) {
		// 9 for main part + float part + point + eol
		snprintf(buffer, 12, "%lf", send_a_time[send_iter]);
		strcat(measure_msg, buffer);
		if(send_iter != send_count-1) strcat(measure_msg, divider_string);
	}
	strcat(measure_msg, "]");

	strcat(measure_msg, "}");

	printf("Message is: %s\n", measure_msg);
	printf("Length is: %d\n", strlen(measure_msg));

	// measure_msg[0] = 0;
	// for(send_iter = 0; send_iter < 400; send_iter++) {
	// 	strcat(measure_msg, "ololo");
	// }

	printf("Sending..\n");
	// mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, measure_msg, (int) strlen(measure_msg), 0, 0);

	printf("sleeping for a ten seconds..\n");
	vTaskDelay(10*1000 / portTICK_PERIOD_MS);
	// delay_in_ms(60*1000); 	// sleep for a minute
}

void sendMQTTdata() {
	// Detect time array length
	// int send_count = sizeof send_ax / sizeof *send_ax;
	// printf("Size of time array is: %d\n", send_count);

	// Total length of sending string
	// uint8_t total_l = (measure_l + divider_l) * send_count + json_h_l + eol_l;
	// printf("Total length is: %d\n", total_l);

	// In clang you can't calculate string's length at runtime definition
	// and that's why you need to allocate space DIRECTLY
	// char *measure_msg = malloc(total_l * sizeof(char));
	// fill memory cells with blank 0 value - purpose there is that
	// string must be clear with total length 0/1 (with EOL)
	//	memset(measure_msg, 0, total_l * sizeof(char));
	// strcpy(measure_msg, "");
	measure_msg[0] = 0;
	// measure_msg[total_l] = '\0';// EOL symbol literal char
	//
	// printf("Total length of message is %d\n", total_l);
	// printf("Length of dedicated string is: %d, and bytesize is: %d\n", strlen(measure_msg), sizeof(measure_msg));
	// strlen returns a string length without a terminating null (EOL)

	strcat(measure_msg, start_json);

	// Populate the message string with all of time array measurements
	// plus divider substring chars after each measurement without last one
	for(send_iter = 0; send_iter < send_count; send_iter++) {
		// 10 symbols - 8 for 'x.yyyyyy' and divider and LAST symbol which is EOL
		// main part + float part + point + eol
		// strcat(buffer, divider_string);
		// // printf("%d). buffer is: '%s' length is: %d, bytesize is: %d\n", send_iter+1, buffer, strlen(buffer), sizeof(buffer));
		// strcat(measure_msg, buffer);

		// main part + float part + point + eol
		snprintf(buffer, 9, sprinf_mask, send_ax[send_iter]);
		strcat(measure_msg, buffer);
		if(send_iter != send_count-1) strcat(measure_msg, divider_string);
	}
	strcat(measure_msg, end_json);

	printf("Sending via MQTT..\n");
	message_length = (8 + 1) * send_count + json_h_l - 1;

	// mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, measure_msg, message_length, 0, 0);

	// Free the string allocation
	// if (measure_msg != 0) {
	// 	printf("Clearing..\n");
	// 	free(measure_msg);
	// 	measure_msg = 0;
	// }
}

void MPU9150_init() {
	// char *letter = "sensor initialization";
	// sizeof(&letter)
	// mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, letter, 21, 0, 0);

	// wake up device
	writeByte(MPU6050_I2C_ADDRESS, MPU6050_PWR_MGMT_1, 0x00);   // Clear sleep mode bit (6), enable all sensors
	delay_in_ms(100);   // Delay 100 ms for PLL to get established on x-axis gyro; should check for PLL ready interrupt

	// get stable time source
	writeByte(MPU6050_I2C_ADDRESS, MPU6050_PWR_MGMT_1, 0x01);   // Set clock source to be PLL with x-axis gyroscope reference, bits 2:0 = 001
	delay_in_ms(200);

	// Configure Gyro and Accelerometer
	// Disable FSYNC and set accelerometer and gyro bandwidth to 44 and 42 Hz, respectively;
	// DLPF_CFG = bits 2:0 = 010; this sets the sample rate at 1 kHz for both
	// Minimum delay time is 4.9 ms which sets the fastest rate at ~200 Hz
	writeByte(MPU6050_I2C_ADDRESS, CONFIG, 0x03);

	// Set sample rate = gyroscope output rate/(1 + SMPLRT_DIV)
	writeByte(MPU6050_I2C_ADDRESS, SMPLRT_DIV, 0x04);  // Use a 200 Hz rate; the same rate set in CONFIG above

	// Set gyroscope full scale range
	// Range selects FS_SEL and AFS_SEL are 0 - 3, so 2-bit values are left-shifted into positions 4:3
	uint8_t c = readByte(MPU6050_I2C_ADDRESS, GYRO_CONFIG);
	writeByte(MPU6050_I2C_ADDRESS, GYRO_CONFIG, c & ~0xE0);         // Clear self-test bits [7:5]
	writeByte(MPU6050_I2C_ADDRESS, GYRO_CONFIG, c & ~0x18);         // Clear AFS bits [4:3]
	writeByte(MPU6050_I2C_ADDRESS, GYRO_CONFIG, c | Gscale << 3);   // Set full scale range for the gyro

	// Set accelerometer configuration
	c = readByte(MPU6050_I2C_ADDRESS, ACCEL_CONFIG);
	writeByte(MPU6050_I2C_ADDRESS, ACCEL_CONFIG, c & ~0xE0);        // Clear self-test bits [7:5]
	writeByte(MPU6050_I2C_ADDRESS, ACCEL_CONFIG, c & ~0x18);        // Clear AFS bits [4:3]
	writeByte(MPU6050_I2C_ADDRESS, ACCEL_CONFIG, c | Ascale << 3);  // Set full scale range for the accelerometer

	/*
	// Configure Magnetometer for FIFO
	// Initialize AK8975A for write
	writeRegister(I2C_SLV1_ADDR, 0x0C);  // Write address of AK8975A
	writeRegister(I2C_SLV1_REG, 0x0A);   // Register from within the AK8975 to which to write
	writeRegister(I2C_SLV1_DO, 0x01);    // Register that holds output data written into Slave 1 when in write mode
	writeRegister(I2C_SLV1_CTRL, 0x81);  // Enable Slave 1

	// Set up auxilliary communication with AK8975A for FIFO read
	writeRegister(I2C_SLV0_ADDR, 0x8C); // Enable and read address (0x0C) of the AK8975A
	writeRegister(I2C_SLV0_REG, 0x03);  // Register within AK8975A from which to start data read
	writeRegister(I2C_SLV0_CTRL, 0x86); // Read six bytes and swap bytes

	// Configure FIFO
	writeRegister(INT_ENABLE, 0x00); // Disable all interrupts
	writeRegister(FIFO_EN, 0x00);    // Disable FIFO
	writeRegister(USER_CTRL, 0x02);  // Reset I2C master and FIFO and DMP
	writeRegister(USER_CTRL, 0x00);  // Disable FIFO
	delay_in_ms(100);
	// writeRegister(FIFO_EN, 0xF9); // Enable all sensors for FIFO
	// writeRegister(I2C_MST_DELAY_CTRL, 0x80); // Enable delay of external sensor data until all data registers have been read
	*/

	// Configure Interrupts and Bypass Enable
	// Set interrupt pin active high, push-pull, and clear on read of INT_STATUS, enable I2C_BYPASS_EN so additional chips
	// can join the I2C bus and all can be controlled by the Arduino as master
	writeByte(MPU6050_I2C_ADDRESS, INT_PIN_CFG, 0x22);
	writeByte(MPU6050_I2C_ADDRESS, INT_ENABLE, 0x01);  // Enable data ready (bit 0) interrupt
}

void initTime() {
    printf("Initializing SNTP..\n");
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, SNTP_HOST);
    sntp_init();

    // wait for time to be set
    while(timeinfo.tm_year < (2016 - 1900) && ++retry < retry_count) {
        printf("Waiting for system time to be set... (%d/%d)\n", retry, retry_count);
        vTaskDelay(2000 / portTICK_PERIOD_MS);
        time(&rawtime_now);
        localtime_r(&rawtime_now, &timeinfo);
    }

    // Set timezone to Yekaterinburg
    setenv("TZ", "Asia/Yekaterinburg", 1);
    tzset();

	// time(&rawtime_now);
	// localtime_r(&rawtime_now, &timeinfo);
	// strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
	// printf("The current date/time in Yekaterinburg is: %s\n", strftime_buf);
}

void mpu_6050_init() {
	printf("mpu6050 sensor initialization..\n");

	// Start by performing self test and reporting values
	printf("mpu sensor self testing..\n");
	MPU6050_selftest(SelfTest);

	// Calibrate gyro and accelerometers, load biases in bias registers
	printf("mpu calibrating..\n");
	MPU9150_calibrate(gyroBias, accelBias);

	printf("mpu sensor configuration..\n");
	MPU9150_init();

	printf("finding the start point of accelerometer..\n");
	determineStartPosition();

	printf("measuring started!\n");
	mqtt_publish(passed_mqtt_client_object, MQTT_ROOM, "sensor started", 14, 0, 0);

	while(true) {
		readAccelData(accelCount);  // Read the x/y/z adc values
		getAres();

		// Now we'll calculate the accleration value into actual g's
		ax = (float)accelCount[0]*aRes;  // get actual g value, this depends on scale being set
		ay = (float)accelCount[1]*aRes;
		az = (float)accelCount[2]*aRes;

		if(decincrent < send_count) {
			send_ax[decincrent] = ax;
			send_ay[decincrent] = ay;
			send_az[decincrent] = az;

			time(&rawtime_now);
			send_a_time[decincrent] = (double) rawtime_now;

			decincrent++;
		} else {
			decincrent = 0;
			sendMQTTOnce();

			// sendMQTTdata();
			// notifyAboutKnock();
		}

		// if(
		// 	(ax_0 - ax)*1000 >= 70 ||
		// 	(ay_0 - ay)*1000 >= 70 ||
		// 	(az_0 - az)*1000 >= 70 ||
		//
		// 	(ax_0 - ax)*1000 <= -70 ||
		// 	(ay_0 - ay)*1000 <= -70 ||
		// 	(az_0 - az)*1000 <= -70
		// ) notifyAboutKnock();

		// Print acceleration values in milligs
		// printf("X: %g gs, ", ax); printf("Y: %g gs, ", ay); printf("Z: %g gs\n", az);
		//
		// tempCount = readTempData();  // Read the x/y/z adc values
		// temperature = ((float) tempCount) / 340. + 36.53; // Temperature in degrees Centigrade

		// Print temperature in degrees Centigrade
		// printf("Temperature is: %g degrees C\n", temperature);  // Print T values to tenths of s degree C

		// delay_in_ms(10);
	}
}

void sensorStart(mqtt_client* client) {
	passed_mqtt_client_object = client;

	initTime();
	delay_in_ms(500);

	i2c_master_init();
	delay_in_ms(500);

	mpu_6050_init();
}

void sensorStop() {}
