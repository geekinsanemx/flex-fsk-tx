#include "../protocol/page_json.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static constexpr double DECIMAL_SCALE = 10000.0;
static constexpr double FLOAT_TOLERANCE = 6.2e-5;
static constexpr double DOUBLE_TOLERANCE = 1e-9;

static bool has_four_decimals(double number) {
    double tolerance = (double)(float)number == number ? FLOAT_TOLERANCE : DOUBLE_TOLERANCE;
    return fabs(number - round(number * DECIMAL_SCALE) / DECIMAL_SCALE) <= tolerance;
}

const char* page_json_field(const JsonVariantConst& value, char* buffer, size_t buffer_len) {
    if (value.isNull()) {
        return nullptr;
    }
    if (value.is<const char*>()) {
        JsonString text = value.as<JsonString>();
        return strlen(text.c_str()) == text.size() ? text.c_str() : "(null character in text)";
    }
    if (value.is<double>() && !value.is<int64_t>() && !value.is<uint64_t>()) {
        double number = value.as<double>();
        snprintf(buffer, buffer_len, "%.*f", has_four_decimals(number) ? 4 : 9, number);
        return buffer;
    }
    serializeJson(value, buffer, buffer_len);
    buffer[buffer_len - 1] = '\0';
    return buffer;
}
