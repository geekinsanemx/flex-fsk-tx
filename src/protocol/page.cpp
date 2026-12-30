#include "../protocol/page.h"

#include "../../include/boards/boards.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint64_t CAPCODE_SHORT_MAX = 1933312ULL;
static constexpr uint64_t CAPCODE_LONG_MIN = 2101249ULL;
static constexpr uint64_t CAPCODE_LONG_MAX = 4297068542ULL;
static constexpr size_t CAPCODE_MAX_DIGITS = 10;
static constexpr size_t FREQUENCY_MAX_DECIMALS = 4;
static constexpr size_t POWER_MAX_DIGITS = 2;
static constexpr size_t PPM_MAX_DECIMALS = 2;
static constexpr float PPM_LIMIT = 50.0f;

static_assert(sizeof(BOARD_RF_BANDS) / sizeof(BOARD_RF_BANDS[0]) == 2 &&
              BOARD_RF_BANDS[0].min_mhz == 400.0f && BOARD_RF_BANDS[0].max_mhz == 525.0f &&
              BOARD_RF_BANDS[1].min_mhz == 862.0f && BOARD_RF_BANDS[1].max_mhz == 1000.0f,
              "PageError::Frequency message must match BOARD_RF_BANDS");
static_assert(BOARD_TX_POWER_MIN_DBM == 2 && BOARD_TX_POWER_PA_MAX_DBM == 17 && BOARD_TX_POWER_HIGH_DBM == 20,
              "PageError::Power message must match the board TX power limits");
static_assert(CAPCODE_SHORT_MAX == 1933312ULL && CAPCODE_LONG_MIN == 2101249ULL && CAPCODE_LONG_MAX == 4297068542ULL,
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

static size_t count_digits(const char* value) {
    size_t count = 0;
    while (value[count] >= '0' && value[count] <= '9') {
        ++count;
    }
    return count;
}

static bool is_whole_number(const char* value, size_t max_digits) {
    size_t digits = count_digits(value);
    return digits > 0 && digits <= max_digits && value[digits] == '\0' && value[0] != '0';
}

bool page_capcode_valid(uint64_t capcode) {
    return (capcode >= 1 && capcode <= CAPCODE_SHORT_MAX) ||
           (capcode >= CAPCODE_LONG_MIN && capcode <= CAPCODE_LONG_MAX);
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

bool page_ppm_valid(float ppm) {
    return ppm >= -PPM_LIMIT && ppm <= PPM_LIMIT;
}

static bool is_decimal(const char* value, size_t max_decimals) {
    size_t digits = count_digits(value);
    if (digits == 0 || (value[0] == '0' && digits > 1)) {
        return false;
    }
    const char* rest = value + digits;
    if (*rest == '.') {
        size_t decimals = count_digits(rest + 1);
        if (decimals == 0 || decimals > max_decimals) {
            return false;
        }
        rest += 1 + decimals;
    }
    return *rest == '\0';
}

bool page_parse_capcode(const char* value, uint64_t* out) {
    if (!is_whole_number(value, CAPCODE_MAX_DIGITS)) {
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
    if (!is_decimal(value, FREQUENCY_MAX_DECIMALS)) {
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
    if (!is_whole_number(value, POWER_MAX_DIGITS)) {
        return false;
    }
    int power = atoi(value);
    if (!page_power_valid(power)) {
        return false;
    }
    *out = (int8_t)power;
    return true;
}

bool page_parse_ppm(const char* value, float* out) {
    if (!is_decimal(value[0] == '-' ? value + 1 : value, PPM_MAX_DECIMALS)) {
        return false;
    }
    float ppm = strtof(value, nullptr);
    if (!page_ppm_valid(ppm)) {
        return false;
    }
    *out = ppm;
    return true;
}

static bool parse_mail_drop(const char* value, bool* out) {
    *out = strcmp(value, "true") == 0;
    return *out || strcmp(value, "false") == 0;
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
    if (!page_is_blank(input.mail_drop) && !parse_mail_drop(input.mail_drop, &resolved.mail_drop)) {
        return PageError::MailDrop;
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
            return "Invalid frequency. Valid: 400-525 or 862-1000 MHz, up to 4 decimals";
        case PageError::Power:
            return "Invalid TX power. Valid: 2-17 or 20 dBm";
        case PageError::MailDrop:
            return "Invalid mail_drop. Valid: true or false";
        case PageError::None:
            return "";
    }
    return "";
}
