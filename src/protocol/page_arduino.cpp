#include "../protocol/page_arduino.h"

#include "../core/storage.h"

const char* page_json_field(const JsonVariantConst& value, char* buffer, size_t buffer_len) {
    if (value.isNull()) {
        return nullptr;
    }
    if (value.is<const char*>()) {
        return value.as<const char*>();
    }
    if (value.is<uint64_t>()) {
        snprintf(buffer, buffer_len, "%llu", (unsigned long long)value.as<uint64_t>());
    } else if (value.is<int64_t>()) {
        snprintf(buffer, buffer_len, "%lld", (long long)value.as<int64_t>());
    } else if (value.is<double>()) {
        snprintf(buffer, buffer_len, "%.6f", value.as<double>());
    } else {
        serializeJson(value, buffer, buffer_len);
    }
    return buffer;
}

PageParams page_params_defaults() {
    PageParams defaults;
    defaults.capcode = settings.default_capcode;
    defaults.frequency_mhz = settings.default_frequency;
    defaults.power_dbm = (int8_t)settings.default_txpower;
    return defaults;
}
