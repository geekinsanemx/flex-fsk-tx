#include "../protocol/page_stored.h"

#include "../protocol/page.h"

#include <string.h>

static const char* text_of(const JsonVariantConst& stored) {
    JsonString text = stored.as<JsonString>();
    return strlen(text.c_str()) == text.size() ? text.c_str() : "";
}

static bool is_number(const JsonVariantConst& stored) {
    return stored.is<double>();
}

bool page_stored_capcode(const JsonVariantConst& stored, uint64_t* out) {
    if (stored.is<const char*>()) {
        return page_parse_capcode(text_of(stored), out);
    }
    uint64_t capcode = stored.as<uint64_t>();
    if (!is_number(stored) || (double)capcode != stored.as<double>() || !page_capcode_valid(capcode)) {
        return false;
    }
    *out = capcode;
    return true;
}

bool page_stored_frequency(const JsonVariantConst& stored, float* out) {
    if (stored.is<const char*>()) {
        return page_parse_frequency(text_of(stored), out);
    }
    float frequency = stored.as<float>();
    if (!is_number(stored) || !page_frequency_valid(frequency)) {
        return false;
    }
    *out = frequency;
    return true;
}

bool page_stored_power(const JsonVariantConst& stored, float* out) {
    if (stored.is<const char*>()) {
        int8_t parsed;
        if (!page_parse_power(text_of(stored), &parsed)) {
            return false;
        }
        *out = parsed;
        return true;
    }
    double power = stored.as<double>();
    if (!is_number(stored) || !page_power_valid(power)) {
        return false;
    }
    *out = (float)power;
    return true;
}

bool page_stored_ppm(const JsonVariantConst& stored, float* out) {
    float ppm = 0.0f;
    if (stored.is<const char*>()) {
        if (!page_parse_ppm(text_of(stored), &ppm)) {
            return false;
        }
    } else if (is_number(stored)) {
        ppm = stored.as<float>();
    }
    if (ppm == 0.0f || !page_ppm_valid(ppm)) {
        return false;
    }
    *out = ppm;
    return true;
}
