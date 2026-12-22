#include "../protocol/page_json.h"

#include <stdio.h>
#include <string.h>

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
        int written = snprintf(buffer, buffer_len, "%.17g", value.as<double>());
        if (written > 0 && (size_t)written + 1 < buffer_len && strpbrk(buffer, ".eEn") == nullptr) {
            strcat(buffer, ".");
        }
    } else {
        serializeJson(value, buffer, buffer_len);
    }
    return buffer;
}

PageError page_params_from_json(const JsonVariantConst& capcode, const JsonVariantConst& frequency,
                                const JsonVariantConst& power, const PageParams& defaults, PageParams* out) {
    char capcode_buffer[32];
    char frequency_buffer[32];
    char power_buffer[32];
    PageInput input;
    input.capcode = page_json_field(capcode, capcode_buffer, sizeof(capcode_buffer));
    input.frequency = page_json_field(frequency, frequency_buffer, sizeof(frequency_buffer));
    input.power = page_json_field(power, power_buffer, sizeof(power_buffer));
    return page_params_resolve(input, defaults, out);
}
