#ifndef PAGE_H
#define PAGE_H

#include <stdint.h>

enum class PageError : uint8_t {
    None = 0,
    Capcode,
    Frequency,
    Power,
    MailDrop,
    Correction,
};

struct PageParams {
    uint64_t capcode;
    float frequency_mhz;
    int8_t power_dbm;
};

struct PageInput {
    const char* capcode;
    const char* frequency;
    const char* power;
};

constexpr const char* PAGE_MESSAGE_ERROR = "Missing required field: message";
constexpr uint64_t PAGE_CAPCODE_SHORT_MAX = 1933312ULL;
constexpr uint64_t PAGE_CAPCODE_LONG_MIN = 2101249ULL;
constexpr uint64_t PAGE_CAPCODE_LONG_MAX = 4297068542ULL;

bool page_is_blank(const char* value);
bool page_parse_capcode(const char* value, uint64_t* out);
bool page_parse_frequency(const char* value, float* out);
bool page_parse_power(const char* value, int8_t* out);
bool page_parse_mail_drop(const char* value, bool* out);
bool page_parse_ppm(const char* value, float* out);
bool page_capcode_valid(uint64_t capcode);
bool page_frequency_valid(double frequency_mhz);
bool page_power_valid(int power_dbm);
bool page_ppm_valid(double ppm);
bool page_frequency_valid_with_ppm(double frequency_mhz, double ppm);
PageError page_params_resolve(const PageInput& input, const PageParams& defaults, double correction_ppm,
                              PageParams* out);
const char* page_error_message(PageError error);

#endif
