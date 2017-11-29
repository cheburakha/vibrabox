#include <stdio.h>
#include <string.h>

#include "driver/spi_master.h"
#include "soc/gpio_struct.h"
#include "driver/gpio.h"

#include "MPU9255.h"

#define SENSOR_LOGGING true
#define SPI_BUS_SPEED 10*1000*1000 // 10 MHz
#define ACC_SAMPLE_RATE 1000

#define senslog(format, ... ) if(SENSOR_LOGGING) printf( "[SENSOR] " format "\n", ##__VA_ARGS__)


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

esp_err_t spi_init(spi_host_device_t spi_bus, int MOSI_PIN, int MISO_PIN, int SCLK_PIN) {
    esp_err_t ret;

    spi_bus_config_t buscfg;
    buscfg.mosi_io_num = MOSI_PIN;   // 21 or 5 for HSPI
    buscfg.miso_io_num = MISO_PIN;   // 22 or 16 for HSPI
    buscfg.sclk_io_num = SCLK_PIN;   // 18 for HSPI
    buscfg.quadwp_io_num = -1;
    buscfg.quadhd_io_num = -1;
    buscfg.max_transfer_sz = 0;

    // Initialize the SPI bus
    ret = spi_bus_initialize(spi_bus, &buscfg, 0);  // last arg is for DMA use
    assert(ret == ESP_OK);
    if(ret == ESP_OK) senslog("SPI bus '%d' started", spi_bus);

    return ret;
}

esp_err_t spi_uninit(spi_host_device_t spi_bus) {
    esp_err_t ret;

    ret = spi_bus_free(spi_bus);
    assert(ret == ESP_OK);
    if(ret == ESP_OK) senslog("SPI bus '%d' released", spi_bus);

    return ret;
}

static esp_err_t spi_reg_write(spi_device_handle_t spi_device, uint8_t reg, uint8_t data) {
    esp_err_t ret;

    spi_transaction_t t;
    memset(&t, 0, sizeof(t));

    t.flags = SPI_TRANS_USE_TXDATA;
    t.cmd = 0;
    t.addr = reg & 0x7F;
    t.length = 8;
    t.rxlength = 0;
    t.user = 0;
    t.tx_data[0] = data;
    t.rx_buffer = NULL;

    ret = spi_device_transmit(spi_device, &t);
    // if(ret == ESP_OK) senslog("Transmission complete");

    return ret;
}

static uint32_t spi_reg_read(spi_device_handle_t spi_device, uint8_t reg) {
    esp_err_t ret;

    spi_transaction_t t;
    memset(&t, 0, sizeof(t));

    uint32_t answar = NULL;

    t.flags = SPI_TRANS_USE_RXDATA | SPI_TRANS_USE_TXDATA;
    t.cmd = 0;
    t.addr = reg | 0x80;
    t.length = 8;
    t.rxlength = 8;
    t.user = 0;
    t.tx_data[0] = 0x00;

    ret = spi_device_transmit(spi_device, &t);
    if(ret == ESP_OK) {
        // senslog("Transmission reading complete");
        answar = *(uint32_t*)t.rx_data;
    } else {
        senslog("Transmission reading failure, code is '%d'!", ret);
    }
    return answar;
}

static esp_err_t set_accel_lpf(spi_device_handle_t spi_device, accel_lpf lpf) {
    esp_err_t ret;

    uint8_t accel_config2 = lpf;
    if (lpf == ACCEL_LPF_1046HZ) accel_config2 |= 0x08;
    ret = spi_reg_write(spi_device, REGISTERS.ACCEL_CONFIG2, accel_config2);

    return ret;
}

static esp_err_t set_sample_rate(spi_device_handle_t spi_device, uint16_t rate) {
    esp_err_t ret;
    uint8_t div = (1000 - rate) / rate;
    ret = spi_reg_write(spi_device, REGISTERS.SMPLRT_DIV, div);
    return ret;
}

static esp_err_t mpu_calibrate(spi_device_handle_t spi_device) {
    // esp_err_t ret;

    // raw_data_s raw_accel, raw_gyro;



    return ESP_OK;
}

MPU_DEVICE_STRUCT mpu_init(spi_host_device_t spi_bus, int cs_pin) {
    MPU_DEVICE_STRUCT new_mpu;

    new_mpu.found = false;
    new_mpu.ready = false;

    new_mpu.devcfg.command_bits = 0;
    new_mpu.devcfg.address_bits = 8;
    new_mpu.devcfg.dummy_bits = 0;
    new_mpu.devcfg.mode = 0;
    new_mpu.devcfg.duty_cycle_pos = 128;
    new_mpu.devcfg.cs_ena_pretrans = 0;
    new_mpu.devcfg.cs_ena_posttrans = 0;
    new_mpu.devcfg.clock_speed_hz = SPI_BUS_SPEED;
    new_mpu.devcfg.spics_io_num = cs_pin;
    new_mpu.devcfg.flags = 0;
    new_mpu.devcfg.queue_size = 7;
    new_mpu.devcfg.pre_cb = 0;
    new_mpu.devcfg.post_cb = 0;

    // Add device to bus
    esp_err_t ret;
    ret = spi_bus_add_device(spi_bus, &new_mpu.devcfg, &(new_mpu.spi_device) );
    assert(ret == ESP_OK);
    
    if(ret != ESP_OK) {
        senslog("Cannot add mpu to bus, code is '%d'!", ret);
        new_mpu.found = false;
        new_mpu.ready = false;
        return new_mpu;
    }

    senslog("Sensor mpu added to SPI bus '%d'", spi_bus);
    // reset the device
    senslog("Resetting the mpu ...");
    ESP_ERROR_CHECK( spi_reg_write(new_mpu.spi_device, REGISTERS.PWR_MGMT_1, 0x80) );

    // wait until reset done
    uint32_t tmp = NULL;
    for(int iter = 0; iter < 10; iter++) {
        tmp = spi_reg_read(new_mpu.spi_device, REGISTERS.PWR_MGMT_1);
        senslog("TMP is %u", tmp);
        vTaskDelay(200 / portTICK_PERIOD_MS);
    }

    // disable FIFO, I2C master; SPI mode only; reset all signal paths
    ESP_ERROR_CHECK(spi_reg_write(new_mpu.spi_device, REGISTERS.USER_CTRL, 0x2F));
    // enable all sensors
    ESP_ERROR_CHECK(spi_reg_write(new_mpu.spi_device, REGISTERS.PWR_MGMT_2, 0x00));

    // check device responding
    uint32_t who_am_i = spi_reg_read(new_mpu.spi_device, REGISTERS.WHO_AM_I);
    
    if (who_am_i != MPU9250 && who_am_i != MPU9255) {
        senslog("Cannot find MPU on 'bus_%d/cspin_%d', code is '%d'!", spi_bus, cs_pin, ret);
        new_mpu.found = false;
        new_mpu.ready = false;
        return new_mpu;
    } else {
        new_mpu.version = who_am_i;
        new_mpu.found = true;
        senslog("MPU is present: '%x'!", new_mpu.version);

        // Append name for device
        switch (cs_pin) {
            case GPIO_NUM_23:
                strcat(new_mpu.name, "mpu9255_1");
                break;
            case GPIO_NUM_19:
                strcat(new_mpu.name, "mpu9255_2");
                break;
            default:
                strcat(new_mpu.name, "mpu9255_0");
                break;
        }
    }

    set_accel_lpf(new_mpu.spi_device, ACCEL_LPF_1046HZ);
    set_sample_rate(new_mpu.spi_device, ACC_SAMPLE_RATE);

    vTaskDelay(100/portTICK_PERIOD_MS);

    mpu_calibrate(new_mpu.spi_device);

    new_mpu.ready = true;

    return new_mpu;
}

// Remove device from bus
esp_err_t mpu_uninit(MPU_DEVICE_STRUCT* mpu) {
    esp_err_t ret;

    ret = spi_bus_remove_device(mpu->spi_device);
    assert(ret == ESP_OK);
    if(ret == ESP_OK) senslog("MPU9255 deleted from bus");
    mpu->ready = false;
    mpu->found = false;

    return ret;
}

void mpu_read_data(MPU_DEVICE_STRUCT* MPUs, float* dest_array_1) {
    static const uint8_t tx_data[14] = {0x00};
    static uint8_t rx_data[14];

    // raw_data_s raw_accel;
    // raw_data_s raw_gyro;
    
    spi_transaction_t t;
    t.flags = 0;
    t.cmd = 0;
    t.addr = REGISTERS.ACCEL_XOUT_H | 0x80;
    t.length = 14 * 8;
    t.rxlength = 14 * 8;
    t.user = 0;

    for(int iter = 0; iter < 1000; iter++) {
        t.tx_buffer = tx_data;
        t.rx_buffer = rx_data;

        // reading:
        // 75 us not 32b aligned, non DMA capable mem
        // 69 us 32b aligned, DMA capable mem
        if(MPUs[0].found && MPUs[0].ready) {
            ESP_ERROR_CHECK( spi_device_transmit(MPUs[0].spi_device, &t) );

            // raw_accel.x = (rx_data[2] << 8) | rx_data[3];
            // raw_accel.y = (rx_data[0] << 8) | rx_data[1];
            // raw_accel.z = (rx_data[4] << 8) | rx_data[5];
            // raw_gyro.x = (rx_data[10] << 8) | rx_data[11];
            // raw_gyro.y = (rx_data[8] << 8) | rx_data[9];
            // raw_gyro.z = (rx_data[12] << 8) | rx_data[13];
            // mpu->spi_device.acc_milligs[iter].x = (float) (raw_accel.x) * (2.0/32768.0);
            // mpu->spi_device.acc_milligs[iter].y = (float) (raw_accel.y) * (2.0/32768.0);
            // mpu->spi_device.acc_milligs[iter].z = (float) (raw_accel.z) * (2.0/32768.0);
            dest_array_1[iter] = ( (rx_data[2] << 8) | rx_data[3] ) / 16384.0;
        } else {
            dest_array_1[iter] = 0;
            senslog("MPU '0' is not available!");
        }

        if(MPUs[1].found && MPUs[1].ready) {
            ESP_ERROR_CHECK( spi_device_transmit(MPUs[1].spi_device, &t) );

            // raw_accel.x = (rx_data[2] << 8) | rx_data[3];
            // raw_accel.y = (rx_data[0] << 8) | rx_data[1];
            // raw_accel.z = (rx_data[4] << 8) | rx_data[5];
            // raw_gyro.x = (rx_data[10] << 8) | rx_data[11];
            // raw_gyro.y = (rx_data[8] << 8) | rx_data[9];
            // raw_gyro.z = (rx_data[12] << 8) | rx_data[13];
            // mpu->spi_device.acc_milligs[iter].x = (float) (raw_accel.x) * (2.0/32768.0);
            // mpu->spi_device.acc_milligs[iter].y = (float) (raw_accel.y) * (2.0/32768.0);
            // mpu->spi_device.acc_milligs[iter].z = (float) (raw_accel.z) * (2.0/32768.0);
            // dest_array_2[iter] = ( (rx_data[2] << 8) | rx_data[3] ) / 16384.0;
        } else {
            // dest_array_2[iter] = 0;
            senslog("Device '1' is not available!");
        }

        vTaskDelay(1 / portTICK_PERIOD_MS); // delay for 1ms

    }
}