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
PageError page_params_resolve(const PageInput& input, const PageParams& defaults, PageParams* out);
const char* page_error_message(PageError error);

#endif
