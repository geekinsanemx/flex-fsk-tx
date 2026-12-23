#ifndef PAGE_JSON_H
#define PAGE_JSON_H

#include <ArduinoJson.h>

#include "../protocol/page.h"

DeserializationError page_json_parse(JsonDocument& doc, const char* input, size_t length);
bool page_json_present(const JsonVariantConst& value);
PageError page_params_from_json(const JsonVariantConst& capcode, const JsonVariantConst& frequency,
                                const JsonVariantConst& power, const PageParams& defaults, double correction_ppm,
                                PageParams* out);
bool page_json_mail_drop(const JsonVariantConst& value, bool* out);
PageError page_params_stored(const JsonVariantConst& capcode, const JsonVariantConst& frequency,
                             const JsonVariantConst& power, const PageParams& defaults, double correction_ppm,
                             PageParams* out);
void page_json_set_frequency(JsonVariant target, float frequency_mhz);
bool page_json_ppm(const JsonVariantConst& value, float* out);
float page_ppm_from_storage(const JsonVariantConst& stored, float calibration_ppm, bool* used_calibration);

#endif
