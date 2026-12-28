#ifndef PAGE_STORED_H
#define PAGE_STORED_H

#include <ArduinoJson.h>
#include <stdint.h>

bool page_stored_capcode(const JsonVariantConst& stored, uint64_t* out);
bool page_stored_frequency(const JsonVariantConst& stored, float* out);
bool page_stored_power(const JsonVariantConst& stored, float* out);
bool page_stored_ppm(const JsonVariantConst& stored, float* out);

#endif
