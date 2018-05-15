#include <stdio.h>
#include <string.h>

#include "driver/spi_master.h"
#include "soc/gpio_struct.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "sensors_mpu_9255.h"


static const MPU_REGISTERS REGISTERS = {
    .SMPLRT_DIV = 25,
    .CONFIG = 26,
    .GYRO_CONFIG = 27,
    .ACCEL_CONFIG = 28,
    .ACCEL_CONFIG2 = 29,
    .INT_PIN_CFG = 55,
    .INT_ENABLE = 56,
    .ACCEL_XOUT_H = 59,
    .SIGNAL_PATH_RESET = 104,
    .USER_CTRL = 106,
    .PWR_MGMT_1 = 107,
    .PWR_MGMT_2 = 108,
    .WHO_AM_I = 117
};

static uint32_t mpu_reg_read(MPU_DEVICE_S* mpu, uint8_t reg) {
    memset( &mpu->transacton_read, 0, sizeof(mpu->transacton_read) );

    mpu->transacton_read.flags = SPI_TRANS_USE_RXDATA | SPI_TRANS_USE_TXDATA;
    mpu->transacton_read.cmd = 0;
    mpu->transacton_read.addr = reg | 0x80;
    mpu->transacton_read.length = 8;
    mpu->transacton_read.rxlength = 8;
    mpu->transacton_read.user = 0;
    mpu->transacton_read.tx_data[0] = 0x00;

	uint32_t rx_answer = NULL;
    esp_err_t ret = spi_device_transmit( mpu->spi_device, &(mpu->transacton_read) );
    if(ret == ESP_OK) {
        // senslog("Transmission reading complete");
        rx_answer = *( (uint32_t*)(mpu->transacton_read.rx_data) );
    } else {
        senslog("Transmission reading failure, code is [%d] !", ret);
    }
    return rx_answer;
}

static esp_err_t mpu_reg_write(MPU_DEVICE_S* mpu, uint8_t reg, uint8_t data) {
    memset( &(mpu->transacton_write), 0, sizeof(mpu->transacton_write) );

    mpu->transacton_write.flags = SPI_TRANS_USE_TXDATA;
    mpu->transacton_write.cmd = 0;
    mpu->transacton_write.addr = reg & 0x7F;
    mpu->transacton_write.length = 8;
    mpu->transacton_write.rxlength = 0;
    mpu->transacton_write.user = 0;
    mpu->transacton_write.tx_data[0] = data;
    mpu->transacton_write.rx_buffer = NULL;

    esp_err_t ret = spi_device_transmit( mpu->spi_device, &(mpu->transacton_write) );
    // if(ret == ESP_OK) senslog("Transmission complete");
    return ret;
}

static esp_err_t mpu_set_accel_lpf(MPU_DEVICE_S* mpu, accel_lpf lpf) {
    uint8_t accel_config2 = lpf;
    if (lpf == ACCEL_LPF_1046HZ) accel_config2 |= 0x08;
    esp_err_t ret = mpu_reg_write(mpu, REGISTERS.ACCEL_CONFIG2, accel_config2);
	mpu->acc_scale = 16384.0;
    return ret;
}

static esp_err_t mpu_set_sample_rate(MPU_DEVICE_S* mpu, uint16_t rate) {
    uint8_t div = (1000 - rate) / rate;
    esp_err_t ret = mpu_reg_write(mpu, REGISTERS.SMPLRT_DIV, div);
    return ret;
}

static esp_err_t mpu_calibrate(spi_device_handle_t spi_device) {
    // esp_err_t ret;

    // raw_data_s raw_accel, raw_gyro;


    return ESP_OK;
}

// Remove device from bus
esp_err_t mpu_free(MPU_DEVICE_S* mpu) {
	if(mpu == NULL) return -1;

    esp_err_t ret = spi_bus_remove_device(mpu->spi_device);
    assert(ret == ESP_OK);
    if(ret == ESP_OK) senslog("MPU released from bus");
    mpu->ready = false;
	free(mpu);
    return ret;
}

MPU_DEVICE_S* mpu_init(spi_host_device_t spi_bus, int cs_pin) {
    MPU_DEVICE_S* new_mpu = (MPU_DEVICE_S*) heap_caps_malloc(sizeof(MPU_DEVICE_S), MALLOC_CAP_8BIT);
	if(new_mpu == NULL) return NULL;

    senslog("Adding MPU by [%d] CS pin ...", cs_pin);

    new_mpu->ready = false;

    new_mpu->devcfg.command_bits = 0;
    new_mpu->devcfg.address_bits = 8;
    new_mpu->devcfg.dummy_bits = 0;
    new_mpu->devcfg.mode = 0;
    new_mpu->devcfg.duty_cycle_pos = 128;
    new_mpu->devcfg.cs_ena_pretrans = 0;
    new_mpu->devcfg.cs_ena_posttrans = 0;
    new_mpu->devcfg.clock_speed_hz = SPI_BUS_SPEED;
    new_mpu->devcfg.spics_io_num = cs_pin;
    new_mpu->devcfg.flags = 0;
    new_mpu->devcfg.queue_size = 1;
    new_mpu->devcfg.pre_cb = 0;
    new_mpu->devcfg.post_cb = 0;

    // Add device to bus
    esp_err_t ret = spi_bus_add_device( spi_bus, &(new_mpu->devcfg), &(new_mpu->spi_device) );
    assert(ret == ESP_OK);

    if(ret != ESP_OK) {
        senslog("Cannot add MPU to bus, code is [%d] !", ret);
		free(new_mpu);
        return NULL;
    }

    senslog("MPU added to SPI bus [%d], resetting ...", spi_bus);
    // reset the device
    ESP_ERROR_CHECK( mpu_reg_write(new_mpu, REGISTERS.PWR_MGMT_1, 0x80) );

    // wait until reset done
    uint32_t tmp = NULL;
	int loopcount = 20;
	while(loopcount > 0 && !tmp) {
		tmp = mpu_reg_read(new_mpu, REGISTERS.PWR_MGMT_1);
		loopcount--;
        senslog("TMP is %u", tmp);
        vTaskDelay(100 / portTICK_PERIOD_MS);
	}

    // disable FIFO, I2C master; SPI mode only; reset all signal paths
    ESP_ERROR_CHECK(mpu_reg_write(new_mpu, REGISTERS.USER_CTRL, 0x2F));
    // enable all sensors
    ESP_ERROR_CHECK(mpu_reg_write(new_mpu, REGISTERS.PWR_MGMT_2, 0x00));

    // check device responding
    uint32_t who_am_i = mpu_reg_read(new_mpu, REGISTERS.WHO_AM_I);

    if (who_am_i != MPU9250_VERS && who_am_i != MPU9255_VERS) {
        senslog("Cannot find MPU on [bus_%d/cspin_%d], code is [%d] !", spi_bus, cs_pin, ret);
        senslog("Releasing MPU on pin [%d] ... ", cs_pin);
        mpu_free(new_mpu);
        return NULL;
    } else {
        new_mpu->version = who_am_i;
        senslog("MPU is present: [%x] !", new_mpu->version);
    }

    mpu_set_accel_lpf(new_mpu, ACCEL_LPF_1046HZ);
    mpu_set_sample_rate(new_mpu, 1000);
	memset(new_mpu->tx_data, 0x00, sizeof(new_mpu->tx_data));

    vTaskDelay(100/portTICK_PERIOD_MS);

    mpu_calibrate(new_mpu->spi_device);

    new_mpu->ready = true;
    return new_mpu;
}


void mpu_read_data(MPU_DEVICE_S* mpu) {
	if(mpu == NULL) return;

	// Clear read transacton field and receiving buffer
	memset( &(mpu->transacton_read), 0, sizeof(mpu->transacton_read) );
	memset( mpu->rx_data, 0, sizeof(mpu->rx_data) );

    mpu->transacton_read.addr  = REGISTERS.ACCEL_XOUT_H | 0x80;	// start reading 14 bytes from that register
	mpu->transacton_read.tx_buffer = mpu->tx_data;
	mpu->transacton_read.rx_buffer = mpu->rx_data;
    mpu->transacton_read.length   = 14 * 8;
    mpu->transacton_read.rxlength = 14 * 8;

    // reading:
    // 75 us not 32b aligned, non DMA capable mem
    // 69 us 32b aligned, DMA capable mem
    ESP_ERROR_CHECK( spi_device_transmit( mpu->spi_device, &(mpu->transacton_read) ) );

	mpu->raw_data.acc_x = ((uint16_t)mpu->rx_data[2] << 8) | mpu->rx_data[3];	// shift bytes and do bitwise AND
	// mpu->raw_data.acc_y = ((uint16_t)mpu->rx_data[0] << 8) | mpu->rx_data[1];
	// mpu->raw_data.acc_z = ((uint16_t)mpu->rx_data[4] << 8) | mpu->rx_data[5];
	//
	// mpu->raw_data.gyro_x = -(((uint16_t)mpu->rx_data[8] << 8) | mpu->rx_data[9]);
	// mpu->raw_data.gyro_y = -(((uint16_t)mpu->rx_data[10] << 8) | mpu->rx_data[11]);
	// mpu->raw_data.gyro_z = ((uint16_t)mpu->rx_data[12] << 8) | mpu->rx_data[13];
    // *dest = (float) ( (mpu->rx_data[2] << 8) | mpu->rx_data[3] ) / 16384.0;
}
