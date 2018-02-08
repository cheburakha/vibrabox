#include "nvs_flash.h"
#include "nvs.h"
// #include "esp_spi_flash.h"

#include "helper.h"
#include "nvs_kv.h"

#define DEFAULT_NAMESPACE "storage"

// Non-Volatile Storage partition initialization
esp_err_t NVSInit() {
	esp_err_t ret = nvs_flash_init();
	if (ret == ESP_ERR_NVS_NO_FREE_PAGES) {
		// NVS partition was truncated and needs to be erased
		// Retry nvs_flash_init
		systemlog_warn("NVS resetting!\n");
		ESP_ERROR_CHECK(nvs_flash_erase());
		ret = nvs_flash_init();
	}
	ESP_ERROR_CHECK( ret );
	return ret;
}

// Reads from NVS flash memory - NVS should be initted first
esp_err_t NVSKeyValueRead(char* nvs_key, char* dest_string, size_t dest_size) {
	nvs_handle flash_handler;
	esp_err_t ret = nvs_open(DEFAULT_NAMESPACE, NVS_READONLY, &flash_handler);
	if (ret == ESP_OK) {
		systemlog("Reading serial number from NVS ...\n");
		// Try to get value from device's internal flash (NVS) by it's paired key
		ret = nvs_get_str(flash_handler, nvs_key, dest_string, &dest_size);
		switch (ret) {
			case ESP_OK:
				systemlog_success("Done NVS reading for key '%s', value is: '%s'\n", nvs_key, dest_string);
				break;
			case ESP_ERR_NVS_NOT_FOUND:
				systemlog_warn("There is no value in NVS for '%s' key!\n", nvs_key);
				break;
			case ESP_ERR_NVS_INVALID_LENGTH:
				systemlog_warn("Length '%d' is not sufficient for reading key '%s' from NVS!\n", dest_size, nvs_key);
				break;
			default:
				systemlog_error("Error (%d) for serial number reading!\n", ret);
		}
		nvs_close(flash_handler);	// close the storage handler
	} else {
		systemlog_error("Error (%d) opening NVS handle!\n", ret);
	}
	return ret;
}

// Writes into NVS flash memory - NVS should be initted first
esp_err_t NVSKeyValueWrite(char* nvs_key, char* src_string) {
	nvs_handle flash_handler;
	esp_err_t ret = nvs_open(DEFAULT_NAMESPACE, NVS_READWRITE, &flash_handler);
	if (ret == ESP_OK) {
		ret = nvs_set_str(flash_handler, nvs_key, src_string);	// put passed value into flash
		// Commit written value - after setting any values, nvs_commit()
		// must be called to ensure changes are written to flash storage.
		ret = nvs_commit(flash_handler);
		nvs_close(flash_handler);	// close the storage handler
		if(ret == ESP_OK) {
			systemlog("Writing pair '%s':'%s' in NVS is done\n", nvs_key, src_string);
		} else {
			systemlog_error("Writing pair '%s':'%s' in NVS is failed, error (%d) !\n", nvs_key, src_string, ret);
		}
	} else {
		systemlog_error("Error (%d) opening NVS handle!\n", ret);
	}
	return ret;
}
