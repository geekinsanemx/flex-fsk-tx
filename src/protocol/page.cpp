#include "../protocol/page.h"

#include "../../include/boards/boards.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static constexpr double FREQUENCY_HZ_THRESHOLD = 1000.0;
static constexpr double HZ_PER_MHZ = 1000000.0;
static constexpr size_t FIELD_MAX_LEN = 32;

static_assert(sizeof(BOARD_RF_BANDS) / sizeof(BOARD_RF_BANDS[0]) == 2 &&
              BOARD_RF_BANDS[0].min_mhz == 400.0f && BOARD_RF_BANDS[0].max_mhz == 525.0f &&
              BOARD_RF_BANDS[1].min_mhz == 862.0f && BOARD_RF_BANDS[1].max_mhz == 1000.0f,
              "PageError::Frequency message must match BOARD_RF_BANDS");
static_assert(BOARD_TX_POWER_MIN_DBM == 2 && BOARD_TX_POWER_PA_MAX_DBM == 17 && BOARD_TX_POWER_HIGH_DBM == 20,
              "PageError::Power message must match the board TX power limits");
static_assert(PAGE_CAPCODE_SHORT_MAX == 1933312ULL && PAGE_CAPCODE_LONG_MIN == 2101249ULL && PAGE_CAPCODE_LONG_MAX == 4297068542ULL,
              "PageError::Capcode message must match the capcode ranges");

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool page_is_blank(const char* value) {
    if (value == nullptr) {
        return true;
    }
    for (const char* p = value; *p != '\0'; ++p) {
        if (!is_space(*p)) {
            return false;
        }
    }
    return true;
}

static bool trim_field(const char* value, char* out) {
    const char* start = value;
    while (is_space(*start)) {
        ++start;
    }
    size_t len = strlen(start);
    while (len > 0 && is_space(start[len - 1])) {
        --len;
    }
    if (len == 0 || len >= FIELD_MAX_LEN) {
        return false;
    }
    memcpy(out, start, len);
    out[len] = '\0';
    return true;
}

bool page_capcode_valid(uint64_t capcode) {
    return (capcode >= 1 && capcode <= PAGE_CAPCODE_SHORT_MAX) ||
           (capcode >= PAGE_CAPCODE_LONG_MIN && capcode <= PAGE_CAPCODE_LONG_MAX);
}

bool page_frequency_valid(double frequency_mhz) {
    for (const RfBand& band : BOARD_RF_BANDS) {
        if (frequency_mhz >= (double)band.min_mhz && frequency_mhz <= (double)band.max_mhz) {
            return true;
        }
    }
    return false;
}

bool page_power_valid(double power_dbm) {
    if (!isfinite(power_dbm) || power_dbm != floor(power_dbm)) {
        return false;
    }
    if (power_dbm >= (double)BOARD_TX_POWER_MIN_DBM && power_dbm <= (double)BOARD_TX_POWER_PA_MAX_DBM) {
        return true;
    }
    return power_dbm == (double)BOARD_TX_POWER_HIGH_DBM;
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool is_plain_decimal(const char* value) {
    const char* p = value;
    if (*p == '-') {
        ++p;
    }
    size_t integer_digits = 0;
    while (is_digit(*p)) {
        ++p;
        ++integer_digits;
    }
    size_t fraction_digits = 0;
    if (*p == '.') {
        ++p;
        while (is_digit(*p)) {
            ++p;
            ++fraction_digits;
        }
    }
    return *p == '\0' && (integer_digits + fraction_digits) > 0;
}

static bool parse_number(const char* value, double* out) {
    if (!is_plain_decimal(value)) {
        return false;
    }
    char* end = nullptr;
    double parsed = strtod(value, &end);
    if (end == value || *end != '\0' || !isfinite(parsed)) {
        return false;
    }
    *out = parsed;
    return true;
}

static bool parse_capcode(const char* value, uint64_t* out) {
    for (const char* p = value; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') {
            return false;
        }
    }

    char* end = nullptr;
    errno = 0;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (errno == ERANGE || end == value || *end != '\0') {
        return false;
    }

    *out = (uint64_t)parsed;
    return true;
}

static bool parse_frequency(const char* value, float* out) {
    double parsed = 0.0;
    if (!parse_number(value, &parsed) || parsed <= 0.0) {
        return false;
    }
    if (parsed > FREQUENCY_HZ_THRESHOLD) {
        parsed /= HZ_PER_MHZ;
    }
    if (!page_frequency_valid(parsed)) {
        return false;
    }
    *out = (float)parsed;
    return true;
}

static bool fraction_is_zero(const char* value) {
    const char* dot = strchr(value, '.');
    if (dot == nullptr) {
        return true;
    }
    for (const char* p = dot + 1; *p != '\0'; ++p) {
        if (*p != '0') {
            return false;
        }
    }
    return true;
}

static bool parse_power(const char* value, int8_t* out) {
    double parsed = 0.0;
    if (!fraction_is_zero(value) || !parse_number(value, &parsed) || !page_power_valid(parsed)) {
        return false;
    }
    *out = (int8_t)parsed;
    return true;
}

bool page_parse_capcode(const char* value, uint64_t* out) {
    char field[FIELD_MAX_LEN];
    uint64_t capcode = 0;
    if (page_is_blank(value) || !trim_field(value, field) || !parse_capcode(field, &capcode) ||
        !page_capcode_valid(capcode)) {
        return false;
    }
    *out = capcode;
    return true;
}

bool page_parse_frequency(const char* value, float* out) {
    char field[FIELD_MAX_LEN];
    return !page_is_blank(value) && trim_field(value, field) && parse_frequency(field, out);
}

bool page_parse_power(const char* value, int8_t* out) {
    char field[FIELD_MAX_LEN];
    return !page_is_blank(value) && trim_field(value, field) && parse_power(field, out);
}

PageError page_params_resolve(const PageInput& input, const PageParams& defaults, PageParams* out) {
    PageParams resolved = defaults;

    if (!page_is_blank(input.capcode) && !page_parse_capcode(input.capcode, &resolved.capcode)) {
        return PageError::Capcode;
    }

    if (!page_is_blank(input.frequency) && !page_parse_frequency(input.frequency, &resolved.frequency_mhz)) {
        return PageError::Frequency;
    }

    if (!page_is_blank(input.power) && !page_parse_power(input.power, &resolved.power_dbm)) {
        return PageError::Power;
    }

    if (!page_capcode_valid(resolved.capcode)) {
        return PageError::Capcode;
    }
    if (!page_frequency_valid(resolved.frequency_mhz)) {
        return PageError::Frequency;
    }
    if (!page_power_valid(resolved.power_dbm)) {
        return PageError::Power;
    }

    if (out != nullptr) {
        *out = resolved;
    }
    return PageError::None;
}

const char* page_error_message(PageError error) {
    switch (error) {
        case PageError::Capcode:
            return "Invalid capcode. Valid ranges: 1-1933312, 2101249-4297068542";
        case PageError::Frequency:
            return "Invalid frequency. Valid: 400-525 or 862-1000 MHz (values above 1000 are read as Hz)";
        case PageError::Power:
            return "Invalid TX power. Valid: 2-17 or 20 dBm";
        case PageError::None:
            return "";
    }
    return "";
}
