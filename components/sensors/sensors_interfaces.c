#include "esp_system.h"
#include "soc/gpio_struct.h"
#include "driver/spi_master.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "driver/adc.h"

#include "sensors_interfaces.h"


// Initialize the SPI bus
esp_err_t spi_bus_init(spi_host_device_t spi_bus, int MOSI_PIN, int MISO_PIN, int SCLK_PIN) {
    esp_err_t ret;

    spi_bus_config_t buscfg;
    buscfg.mosi_io_num = MOSI_PIN;   // 21 or 5 for HSPI
    buscfg.miso_io_num = MISO_PIN;   // 22 or 16 for HSPI
    buscfg.sclk_io_num = SCLK_PIN;   // 18 for HSPI
    buscfg.quadwp_io_num = -1;
    buscfg.quadhd_io_num = -1;
    buscfg.max_transfer_sz = 0;

    ret = spi_bus_initialize(spi_bus, &buscfg, 0);  // last arg is DMA use
    assert(ret == ESP_OK);
    if(ret == ESP_OK) senslog("SPI bus [%d] started", spi_bus);

    return ret;
}

// Free the selected SPI bus
esp_err_t spi_bus_uninit(spi_host_device_t spi_bus) {
    esp_err_t ret;

    ret = spi_bus_free(spi_bus);
    assert(ret == ESP_OK);
    if(ret == ESP_OK) senslog("SPI bus [%d] released", spi_bus);

    return ret;
}

// i2c master initialization
void i2c_master_init() {
	senslog("i2c bus initialization...\n");
	i2c_config_t conf;
	conf.mode = I2C_MODE_MASTER;
	conf.sda_io_num = I2C_PIN_SDA;
	conf.scl_io_num = I2C_PIN_CLK;
	conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
	conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
	conf.master.clk_speed = 350000;
	i2c_param_config(I2C_NUM_0, &conf);
	i2c_driver_install(I2C_NUM_0, I2C_MODE_MASTER, 0, 0, 0);
}

void adc_init() {
	printf("ADC initting..\n");

	// Power SAR ADC off/on
	adc_power_off();
	vTaskDelay(100/portTICK_RATE_MS);
	adc_power_on();
	vTaskDelay(100/portTICK_RATE_MS);

	adc1_config_width(ADC_WIDTH_12Bit);
	// adc1_config_channel_atten(ADC1_CHANNEL_6, ADC_ATTEN_0db);	// ADC1_CHANNEL_6 is IO34
	adc1_config_channel_atten(ADC1_CHANNEL_6, ADC_ATTEN_11db);
}

int adc_test() {
	int sound_val = 0;
	char output_msg[20];

	// DEPRECATED!
	// sound_val = adc1_get_voltage(ADC1_CHANNEL_6); // read new value from ADC

	sound_val = adc1_get_raw(ADC1_CHANNEL_6);

	output_msg[0] = 0; 	// clear string
	strcat(output_msg, "Level is: ");
	snprintf(output_msg, 8, "%d", sound_val);
	strcat(output_msg, "/4096");
	printf("%s\n", output_msg);
	return sound_val;
}
