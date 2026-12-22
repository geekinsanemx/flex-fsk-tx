#ifndef PAGE_JSON_H
#define PAGE_JSON_H

#include <ArduinoJson.h>
#include <stddef.h>

#include "../protocol/page.h"

const char* page_json_field(const JsonVariantConst& value, char* buffer, size_t buffer_len);
PageError page_params_from_json(const JsonVariantConst& capcode, const JsonVariantConst& frequency,
                                const JsonVariantConst& power, const PageParams& defaults, PageParams* out);

#endif
