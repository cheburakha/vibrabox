// Key-Value wrapper over Non-Volatile Storage

#include "nvs_flash.h"

#ifndef NVS_KV_H_
    #define NVS_KV_H_

    esp_err_t NVSInit();
    esp_err_t NVSKeyValueRead();
    esp_err_t NVSKeyValueWrite();

#endif
