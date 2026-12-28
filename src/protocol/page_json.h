#ifndef PAGE_JSON_H
#define PAGE_JSON_H

#include <ArduinoJson.h>

const char* page_json_field(const JsonVariantConst& value, char* buffer, size_t buffer_len);

#endif
