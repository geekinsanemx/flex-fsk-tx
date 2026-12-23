#include "../protocol/page.h"

#include "../../include/boards/boards.h"

#include <stdlib.h>
#include <string.h>

static constexpr size_t FREQUENCY_MAX_DECIMALS = 4;
static constexpr size_t CAPCODE_MAX_DIGITS = 10;
static constexpr size_t POWER_MAX_DIGITS = 2;
static constexpr double PAGE_PPM_LIMIT = 50.0;
static constexpr size_t PPM_MAX_INTEGER_DIGITS = 2;
static constexpr size_t PPM_MAX_DECIMALS = 2;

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

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static size_t count_digits(const char* value) {
    size_t count = 0;
    while (is_digit(value[count])) {
        ++count;
    }
    return count;
}

static bool is_whole_number(const char* value, size_t max_digits) {
    size_t digits = count_digits(value);
    return digits > 0 && digits <= max_digits && value[digits] == '\0' && value[0] != '0';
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

bool page_power_valid(int power_dbm) {
    return (power_dbm >= BOARD_TX_POWER_MIN_DBM && power_dbm <= BOARD_TX_POWER_PA_MAX_DBM) ||
           power_dbm == BOARD_TX_POWER_HIGH_DBM;
}

bool page_ppm_valid(double ppm) {
    return ppm >= -PAGE_PPM_LIMIT && ppm <= PAGE_PPM_LIMIT;
}

bool page_frequency_valid_with_ppm(double frequency_mhz, double ppm) {
    float corrected = (float)(frequency_mhz * (1.0 + ppm / 1000000.0));
    return page_ppm_valid(ppm) && page_frequency_valid(frequency_mhz) && page_frequency_valid(corrected);
}

bool page_parse_capcode(const char* value, uint64_t* out) {
    if (value == nullptr || !is_whole_number(value, CAPCODE_MAX_DIGITS)) {
        return false;
    }
    uint64_t capcode = strtoull(value, nullptr, 10);
    if (!page_capcode_valid(capcode)) {
        return false;
    }
    *out = capcode;
    return true;
}

bool page_parse_frequency(const char* value, float* out) {
    if (value == nullptr || value[0] == '0') {
        return false;
    }
    size_t integer_digits = count_digits(value);
    if (integer_digits == 0) {
        return false;
    }
    const char* rest = value + integer_digits;
    if (*rest == '.') {
        size_t decimals = count_digits(rest + 1);
        if (decimals == 0 || decimals > FREQUENCY_MAX_DECIMALS) {
            return false;
        }
        rest += 1 + decimals;
    }
    if (*rest != '\0') {
        return false;
    }
    double frequency = strtod(value, nullptr);
    if (!page_frequency_valid(frequency)) {
        return false;
    }
    *out = (float)frequency;
    return true;
}

bool page_parse_power(const char* value, int8_t* out) {
    if (value == nullptr || !is_whole_number(value, POWER_MAX_DIGITS)) {
        return false;
    }
    int power = atoi(value);
    if (!page_power_valid(power)) {
        return false;
    }
    *out = (int8_t)power;
    return true;
}

bool page_parse_mail_drop(const char* value, bool* out) {
    if (page_is_blank(value)) {
        *out = false;
        return true;
    }
    if (strcmp(value, "true") == 0 || strcmp(value, "false") == 0) {
        *out = strcmp(value, "true") == 0;
        return true;
    }
    return false;
}

bool page_parse_ppm(const char* value, float* out) {
    if (value == nullptr) {
        return false;
    }
    const char* digits = value[0] == '-' ? value + 1 : value;
    size_t integer_digits = count_digits(digits);
    if (integer_digits == 0 || integer_digits > PPM_MAX_INTEGER_DIGITS || (digits[0] == '0' && integer_digits > 1)) {
        return false;
    }
    const char* rest = digits + integer_digits;
    if (*rest == '.') {
        size_t decimals = count_digits(rest + 1);
        if (decimals == 0 || decimals > PPM_MAX_DECIMALS) {
            return false;
        }
        rest += 1 + decimals;
    }
    if (*rest != '\0') {
        return false;
    }
    float ppm = strtof(value, nullptr);
    if (!page_ppm_valid(ppm)) {
        return false;
    }
    *out = ppm;
    return true;
}

PageError page_params_resolve(const PageInput& input, const PageParams& defaults, double correction_ppm,
                              PageParams* out) {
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
    if (!page_frequency_valid_with_ppm(resolved.frequency_mhz, correction_ppm)) {
        return PageError::Correction;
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
            return "Invalid frequency. Valid: 400-525 or 862-1000 MHz, up to 4 decimals";
        case PageError::Power:
            return "Invalid TX power. Valid: 2-17 or 20 dBm";
        case PageError::MailDrop:
            return "Invalid mail_drop. Valid: true or false";
        case PageError::Correction:
            return "Invalid PPM correction. Valid: -50 to 50, and the corrected frequency must stay within 400-525 or 862-1000 MHz";
        case PageError::None:
            return "";
    }
    return "";
}
