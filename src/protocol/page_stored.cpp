#include "../protocol/page_stored.h"

#include "../protocol/page.h"

static constexpr float PPM_LIMIT = 50.0f;

bool page_stored_capcode(const JsonVariantConst& stored, uint64_t* out) {
    uint64_t capcode = stored.as<uint64_t>();
    if ((double)capcode != stored.as<double>() || !page_capcode_valid(capcode)) {
        return false;
    }
    *out = capcode;
    return true;
}

bool page_stored_frequency(const JsonVariantConst& stored, float* out) {
    float frequency = stored.as<float>();
    if (!page_frequency_valid(frequency)) {
        return false;
    }
    *out = frequency;
    return true;
}

bool page_stored_power(const JsonVariantConst& stored, float* out) {
    double power = stored.as<double>();
    if (!page_power_valid(power)) {
        return false;
    }
    *out = (float)power;
    return true;
}

bool page_stored_ppm(const JsonVariantConst& stored, float* out) {
    float ppm = stored.as<float>();
    if (ppm == 0.0f || !(ppm >= -PPM_LIMIT && ppm <= PPM_LIMIT)) {
        return false;
    }
    *out = ppm;
    return true;
}
