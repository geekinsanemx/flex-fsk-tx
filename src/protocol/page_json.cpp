#include "../protocol/page_json.h"

#include <stdio.h>
#include <string.h>

static bool json_string(const JsonVariantConst& value, const char** out) {
    JsonString text = value.as<JsonString>();
    if (strlen(text.c_str()) != text.size()) {
        return false;
    }
    *out = text.c_str();
    return true;
}

static bool json_text(const JsonVariantConst& value, bool integer_allowed, char* buffer, size_t buffer_len,
                      const char** out) {
    *out = nullptr;
    if (value.isNull()) {
        return true;
    }
    if (value.is<const char*>()) {
        return json_string(value, out);
    }
    if (integer_allowed && (value.is<int64_t>() || value.is<uint64_t>())) {
        serializeJson(value, buffer, buffer_len);
        *out = buffer;
        return true;
    }
    return false;
}

bool page_json_present(const JsonVariantConst& value) {
    if (value.isNull()) {
        return false;
    }
    if (!value.is<const char*>()) {
        return true;
    }
    JsonString text = value.as<JsonString>();
    return strlen(text.c_str()) != text.size() || !page_is_blank(text.c_str());
}

struct BufferReader {
    const char* data;
    size_t length;
    size_t position;

    int read() {
        return position < length ? (unsigned char)data[position++] : -1;
    }

    size_t readBytes(char* buffer, size_t count) {
        size_t available = length - position;
        size_t copied = count < available ? count : available;
        memcpy(buffer, data + position, copied);
        position += copied;
        return copied;
    }
};

DeserializationError page_json_parse(JsonDocument& doc, const char* input, size_t length) {
    BufferReader reader = {input, length, 0};
    DeserializationError error = deserializeJson(doc, reader);
    if (error) {
        return error;
    }
    for (size_t i = reader.position; i < length; ++i) {
        if (input[i] != ' ' && input[i] != '\t' && input[i] != '\r' && input[i] != '\n') {
            return DeserializationError::InvalidInput;
        }
    }
    return DeserializationError::Ok;
}

PageError page_params_from_json(const JsonVariantConst& capcode, const JsonVariantConst& frequency,
                                const JsonVariantConst& power, const PageParams& defaults, double correction_ppm,
                                PageParams* out) {
    PageInput input;
    if (!json_text(capcode, false, nullptr, 0, &input.capcode)) {
        return PageError::Capcode;
    }
    if (!json_text(frequency, false, nullptr, 0, &input.frequency)) {
        return PageError::Frequency;
    }
    if (!json_text(power, false, nullptr, 0, &input.power)) {
        return PageError::Power;
    }
    return page_params_resolve(input, defaults, correction_ppm, out);
}

bool page_json_mail_drop(const JsonVariantConst& value, bool* out) {
    if (value.is<bool>()) {
        *out = value.as<bool>();
        return true;
    }
    const char* text = nullptr;
    if (!json_text(value, false, nullptr, 0, &text)) {
        return false;
    }
    return page_parse_mail_drop(text, out);
}

PageError page_params_stored(const JsonVariantConst& capcode, const JsonVariantConst& frequency,
                             const JsonVariantConst& power, const PageParams& defaults, double correction_ppm,
                             PageParams* out) {
    PageError first_invalid = PageError::None;
    PageParams stored = defaults;
    char buffer[32];
    const char* text = nullptr;
    if (!capcode.isNull() &&
        (!json_text(capcode, true, buffer, sizeof(buffer), &text) || !page_parse_capcode(text, &stored.capcode))) {
        first_invalid = PageError::Capcode;
    }
    if (!frequency.isNull() &&
        (!json_text(frequency, false, nullptr, 0, &text) || !page_parse_frequency(text, &stored.frequency_mhz) ||
         !page_frequency_valid_with_ppm(stored.frequency_mhz, correction_ppm))) {
        stored.frequency_mhz = defaults.frequency_mhz;
        if (first_invalid == PageError::None) {
            first_invalid = PageError::Frequency;
        }
    }
    if (!power.isNull() &&
        (!json_text(power, true, buffer, sizeof(buffer), &text) || !page_parse_power(text, &stored.power_dbm))) {
        if (first_invalid == PageError::None) {
            first_invalid = PageError::Power;
        }
    }
    *out = stored;
    return first_invalid;
}

void page_json_set_frequency(JsonVariant target, float frequency_mhz) {
    char text[16];
    snprintf(text, sizeof(text), "%.4f", (double)frequency_mhz);
    target.set(JsonString(text, strlen(text)));
}

bool page_json_ppm(const JsonVariantConst& value, float* out) {
    const char* text = nullptr;
    return value.is<const char*>() && json_string(value, &text) && page_parse_ppm(text, out);
}

float page_ppm_from_storage(const JsonVariantConst& stored, float calibration_ppm, bool* used_calibration) {
    float settings_ppm = 0.0f;
    if (page_json_ppm(stored, &settings_ppm) && settings_ppm != 0.0f) {
        *used_calibration = false;
        return settings_ppm;
    }
    *used_calibration = true;
    return page_ppm_valid(calibration_ppm) ? calibration_ppm : 0.0f;
}
