#ifndef PAGE_ARDUINO_H
#define PAGE_ARDUINO_H

#include <ArduinoJson.h>

#include "../protocol/page.h"

const char* page_json_field(const JsonVariantConst& value, char* buffer, size_t buffer_len);
PageParams page_params_defaults();

#endif
