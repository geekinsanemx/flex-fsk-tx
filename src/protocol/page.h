#ifndef PAGE_H
#define PAGE_H

#include <stdint.h>

enum class PageError : uint8_t {
    None = 0,
    Capcode,
    Frequency,
    Power,
    MailDrop,
};

struct PageParams {
    uint64_t capcode;
    float frequency_mhz;
    int8_t power_dbm;
    bool mail_drop;
};

struct PageInput {
    const char* capcode;
    const char* frequency;
    const char* power;
    const char* mail_drop;
};

bool page_is_blank(const char* value);
bool page_capcode_valid(uint64_t capcode);
bool page_frequency_valid(double frequency_mhz);
bool page_power_valid(double power_dbm);
bool page_ppm_valid(float ppm);
bool page_parse_capcode(const char* value, uint64_t* out);
bool page_parse_frequency(const char* value, float* out);
bool page_parse_power(const char* value, int8_t* out);
bool page_parse_ppm(const char* value, float* out);
PageError page_params_resolve(const PageInput& input, const PageParams& defaults, PageParams* out);
const char* page_error_message(PageError error);

#endif
