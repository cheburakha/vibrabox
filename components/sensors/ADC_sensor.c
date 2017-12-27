// #include <driver/adc.h>
// #include "helper.h"
// #include "ADC_sensor.h"
//
// void adc_init() {
// 	printf("ADC initting..\n");
//
// 	// Power SAR ADC off/on
// 	adc_power_off();
// 	vTaskDelay(100/portTICK_RATE_MS);
// 	adc_power_on();
// 	vTaskDelay(100/portTICK_RATE_MS);
//
// 	adc1_config_width(ADC_WIDTH_12Bit);
// 	// adc1_config_channel_atten(ADC1_CHANNEL_6, ADC_ATTEN_0db);	// ADC1_CHANNEL_6 is IO34
// 	adc1_config_channel_atten(ADC1_CHANNEL_6, ADC_ATTEN_11db);
// }
//
// int adc_test() {
// 	int sound_val = 0;
// 	char output_msg[20];
//
// 	// DEPRECATED!
// 	// sound_val = adc1_get_voltage(ADC1_CHANNEL_6); // read new value from ADC
//
// 	sound_val = adc1_get_raw(ADC1_CHANNEL_6);
//
// 	output_msg[0] = 0; 	// clear string
// 	strcat(output_msg, "Level is: ");
// 	snprintf(output_msg, 8, "%d", sound_val);
// 	strcat(output_msg, "/4096");
// 	printf("%s\n", output_msg);
//
// 	vTaskDelay(200 / portTICK_RATE_MS);
// 	return sound_val;
// }
