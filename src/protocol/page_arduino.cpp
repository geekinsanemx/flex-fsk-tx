#include "../protocol/page_arduino.h"

#include "../core/storage.h"

const char* page_json_field(const JsonVariantConst& value, char* buffer, size_t buffer_len) {
    if (value.isNull()) {
        return nullptr;
    }
    if (value.is<const char*>()) {
        return value.as<const char*>();
    }
    serializeJson(value, buffer, buffer_len);
    return buffer;
}

PageParams page_params_defaults() {
    PageParams defaults;
    defaults.capcode = settings.default_capcode;
    defaults.frequency_mhz = settings.default_frequency;
    defaults.power_dbm = (int8_t)settings.default_txpower;
    return defaults;
}
