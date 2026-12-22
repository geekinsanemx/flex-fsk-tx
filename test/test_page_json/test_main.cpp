#include <unity.h>

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "page.h"
#include "page_json.h"

void setUp() {}

void tearDown() {}

static const PageParams DEFAULTS = {37137ULL, 931.9375f, 10};

static PageError resolve(const char* json, PageParams* out, double ppm = 0.0) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    return page_params_from_json(doc["capcode"], doc["frequency"], doc["power"], DEFAULTS, ppm, out);
}

static void test_page_fields_are_text() {
    PageParams out = {};
    TEST_ASSERT_EQUAL(PageError::None,
                      resolve("{\"capcode\":\"4297068542\",\"frequency\":\"929.6625\",\"power\":\"20\"}", &out));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(929.6625f, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(20, out.power_dbm);
    TEST_ASSERT_EQUAL(PageError::None, resolve("{\"capcode\":\"37137\",\"frequency\":\"862.003\",\"power\":\"17\"}", &out));
    TEST_ASSERT_EQUAL_FLOAT(strtof("862.003", nullptr), out.frequency_mhz);
}

static void test_json_power_must_be_an_exact_integer() {
    PageParams out = {};
    const char* cases[] = {
        "{\"power\":20.0}", "{\"power\":10.0}", "{\"power\":10.5}", "{\"power\":\"20.0\"}", "{\"power\":18}",
        "{\"power\":true}", "{\"power\":[10]}", "{\"power\":-4}", "{\"power\":20}", "{\"power\":10}",
        "{\"power\":\"010\"}", "{\"power\":\"+10\"}",
    };
    for (const char* c : cases) {
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Power, resolve(c, &out), c);
    }
}

static void test_json_capcode_must_be_an_exact_integer() {
    PageParams out = {};
    const char* cases[] = {
        "{\"capcode\":37137.0}", "{\"capcode\":\"037137\"}", "{\"capcode\":-5}", "{\"capcode\":2000000}",
        "{\"capcode\":true}", "{\"capcode\":37137}", "{\"capcode\":4297068542}", "{\"capcode\":\"0037137\"}",
    };
    for (const char* c : cases) {
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Capcode, resolve(c, &out), c);
    }
}

static void test_json_frequency_must_be_mhz_with_up_to_4_decimals() {
    PageParams out = {};
    const char* cases[] = {
        "{\"frequency\":931937500}", "{\"frequency\":931.93751}", "{\"frequency\":525.0000001}",
        "{\"frequency\":\"931.93750\"}", "{\"frequency\":700}", "{\"frequency\":true}", "{\"frequency\":\" 931.9375\"}",
    };
    for (const char* c : cases) {
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, resolve(c, &out), c);
    }
}

static void test_json_frequency_numbers_are_rejected() {
    PageParams out = {};
    const char* rejected[] = {
        "{\"frequency\":399.99999999}", "{\"frequency\":525.00000001}", "{\"frequency\":861.99999999}",
        "{\"frequency\":1000.0000001}", "{\"frequency\":931.93750001}", "{\"frequency\":1e300}",
        "{\"frequency\":929.6625}", "{\"frequency\":525.0}", "{\"frequency\":433}",
    };
    for (const char* c : rejected) {
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, resolve(c, &out), c);
    }
    const char* texts[] = {"399.99999999", "525.00000001", "861.99999999", "1000.0000001", "931.93750001"};
    for (const char* t : texts) {
        char json[64];
        snprintf(json, sizeof(json), "{\"frequency\":\"%s\"}", t);
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, resolve(json, &out), json);
    }
}

static void test_frequency_must_stay_in_band_with_ppm() {
    PageParams out = {};
    TEST_ASSERT_EQUAL(PageError::Correction, resolve("{\"frequency\":\"525\"}", &out, 1.0));
    TEST_ASSERT_EQUAL(PageError::Correction, resolve("{\"frequency\":\"862\"}", &out, -1.0));
    TEST_ASSERT_EQUAL(PageError::Correction, resolve("{\"frequency\":\"400\"}", &out, -1.0));
    TEST_ASSERT_EQUAL(PageError::Correction, resolve("{\"frequency\":\"1000\"}", &out, 1.0));
    TEST_ASSERT_EQUAL(PageError::None, resolve("{\"frequency\":\"525\"}", &out, -1.0));
    TEST_ASSERT_EQUAL(PageError::None, resolve("{\"frequency\":\"862\"}", &out, 1.0));
    TEST_ASSERT_EQUAL(PageError::None, resolve("{}", &out, 50.0));
}

static void test_strict_document_parse() {
    JsonDocument doc;
    const char* valid[] = {"{\"message\":\"m\"}", "  {\"message\":\"m\"} \r\n", "[1,2]"};
    for (const char* c : valid) {
        TEST_ASSERT_FALSE_MESSAGE(page_json_parse(doc, c, strlen(c)), c);
    }
    const char* invalid[] = {
        "{\"message\":\"m\"}junk", "{\"message\":\"m\"} x", "{\"message\":\"m\"}{}", "junk", "",
    };
    for (const char* c : invalid) {
        TEST_ASSERT_TRUE_MESSAGE(page_json_parse(doc, c, strlen(c)), c);
    }
    const char raw[] = "{\"message\":\"m\"}  ";
    TEST_ASSERT_FALSE(page_json_parse(doc, raw, sizeof(raw) - 1));
    TEST_ASSERT_TRUE(page_json_parse(doc, "{\"message\":\"m\"}x", 16));
    TEST_ASSERT_FALSE(page_json_parse(doc, "{\"message\":\"m\"}x", 15));
}

static void test_malformed_numbers_never_reach_a_page() {
    const char* cases[][2] = {
        {"{\"message\":\"test\",\"power\":010}", "power"},
        {"{\"message\":\"test\",\"power\":+10}", "power"},
        {"{\"message\":\"test\",\"capcode\":0037137}", "capcode"},
    };
    for (const auto& c : cases) {
        JsonDocument doc;
        PageParams out = {};
        if (page_json_parse(doc, c[0], strlen(c[0]))) {
            continue;
        }
        PageError error = page_params_from_json(doc["capcode"], doc["frequency"], doc["power"], DEFAULTS, 0.0, &out);
        TEST_ASSERT_NOT_EQUAL_MESSAGE(PageError::None, error, c[0]);
    }
}

static void test_json_text_with_nul_is_invalid() {
    PageParams out = {};
    TEST_ASSERT_EQUAL(PageError::Capcode, resolve("{\"capcode\":\"37137\\u0000x\"}", &out));
    TEST_ASSERT_EQUAL(PageError::Frequency, resolve("{\"frequency\":\"931.9375\\u0000x\"}", &out));
    TEST_ASSERT_EQUAL(PageError::Power, resolve("{\"power\":\"10\\u0000x\"}", &out));
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, "{\"m\":\"true\\u0000x\"}"));
    bool value = false;
    TEST_ASSERT_FALSE(page_json_mail_drop(doc["m"], &value));
}

static PageError load_stored(const char* json, PageParams* out, double ppm = 0.0) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    JsonObjectConst flex = doc["flex"];
    return page_params_stored(flex["default_capcode"], flex["default_frequency"], flex["default_txpower"], DEFAULTS,
                              ppm, out);
}

static void test_stored_frequency_must_stay_in_band_with_ppm() {
    PageParams stored = {};
    TEST_ASSERT_EQUAL(PageError::Frequency, load_stored("{\"flex\":{\"default_frequency\":\"525.0000\"}}", &stored, 1.0));
    TEST_ASSERT_EQUAL_FLOAT(DEFAULTS.frequency_mhz, stored.frequency_mhz);
    TEST_ASSERT_EQUAL(PageError::Frequency, load_stored("{\"flex\":{\"default_frequency\":\"862.0000\"}}", &stored, -1.0));
    TEST_ASSERT_EQUAL_FLOAT(DEFAULTS.frequency_mhz, stored.frequency_mhz);
    TEST_ASSERT_EQUAL(PageError::None, load_stored("{\"flex\":{\"default_frequency\":\"525.0000\"}}", &stored, -1.0));
    TEST_ASSERT_EQUAL_FLOAT(525.0f, stored.frequency_mhz);
    TEST_ASSERT_EQUAL(PageError::None, load_stored("{\"flex\":{\"default_frequency\":\"862.0000\"}}", &stored, 1.0));
    TEST_ASSERT_EQUAL_FLOAT(862.0f, stored.frequency_mhz);
}

static void test_stored_invalid_fields_take_their_default() {
    PageParams stored = {};
    TEST_ASSERT_EQUAL(PageError::Power, load_stored(
        "{\"flex\":{\"default_capcode\":\"123456\",\"default_frequency\":\"433.92\",\"default_txpower\":18}}", &stored));
    TEST_ASSERT_EQUAL_UINT64(123456ULL, stored.capcode);
    TEST_ASSERT_EQUAL_FLOAT(433.92f, stored.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(DEFAULTS.power_dbm, stored.power_dbm);

    const char* invalid_power[] = {
        "{\"flex\":{\"default_txpower\":10.5}}", "{\"flex\":{\"default_txpower\":10.0}}",
        "{\"flex\":{\"default_txpower\":300}}", "{\"flex\":{\"default_txpower\":\"\"}}",
    };
    for (const char* json : invalid_power) {
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Power, load_stored(json, &stored), json);
        TEST_ASSERT_EQUAL_INT8_MESSAGE(DEFAULTS.power_dbm, stored.power_dbm, json);
    }
    TEST_ASSERT_EQUAL(PageError::Capcode, load_stored("{\"flex\":{\"default_capcode\":\"abc\"}}", &stored));
    TEST_ASSERT_EQUAL_UINT64(DEFAULTS.capcode, stored.capcode);

    const char* invalid_frequency[] = {
        "{\"flex\":{\"default_frequency\":433.92}}", "{\"flex\":{\"default_frequency\":931.9375}}",
        "{\"flex\":{\"default_frequency\":\"700\"}}", "{\"flex\":{\"default_frequency\":\"433.92001\"}}",
    };
    for (const char* json : invalid_frequency) {
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, load_stored(json, &stored), json);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(DEFAULTS.frequency_mhz, stored.frequency_mhz, json);
        TEST_ASSERT_TRUE_MESSAGE(page_frequency_valid(stored.frequency_mhz), json);
    }

    TEST_ASSERT_EQUAL(PageError::None, load_stored("{\"flex\":{}}", &stored));
    TEST_ASSERT_EQUAL_UINT64(DEFAULTS.capcode, stored.capcode);
    TEST_ASSERT_EQUAL_FLOAT(DEFAULTS.frequency_mhz, stored.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(DEFAULTS.power_dbm, stored.power_dbm);

    TEST_ASSERT_EQUAL(PageError::None, load_stored(
        "{\"flex\":{\"default_capcode\":4297068542,\"default_frequency\":\"433.9200\",\"default_txpower\":20}}", &stored));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, stored.capcode);
    TEST_ASSERT_EQUAL_FLOAT(strtof("433.92", nullptr), stored.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(20, stored.power_dbm);

    PageInput no_fields = {nullptr, nullptr, nullptr};
    TEST_ASSERT_EQUAL(PageError::None, page_params_resolve(no_fields, stored, 0.0, nullptr));
}

static float boot_ppm(const char* json, float calibration, bool* used_calibration) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    return page_ppm_from_storage(doc["ppm"], calibration, used_calibration);
}

static void test_boot_ppm_falls_back_to_calibration() {
    bool used = false;
    TEST_ASSERT_EQUAL_FLOAT(4.3f, boot_ppm("{\"ppm\":\"4.30\"}", 2.0f, &used));
    TEST_ASSERT_FALSE(used);
    const char* fallback[] = {
        "{\"ppm\":\"0\"}", "{\"ppm\":\"0.00\"}", "{\"ppm\":2.0}", "{\"ppm\":\"abc\"}", "{\"ppm\":\"60\"}",
        "{\"ppm\":\"\"}", "{\"ppm\":null}", "{}", "{\"ppm\":true}", "{\"ppm\":\"2\\u0000x\"}",
    };
    for (const char* json : fallback) {
        used = false;
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(2.0f, boot_ppm(json, 2.0f, &used), json);
        TEST_ASSERT_TRUE_MESSAGE(used, json);
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, boot_ppm("{}", 0.0f, &used));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, boot_ppm("{}", 75.0f, &used));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, boot_ppm("{}", NAN, &used));
    TEST_ASSERT_EQUAL_FLOAT(-12.25f, boot_ppm("{}", -12.25f, &used));
}

static void test_ppm_json_is_text() {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, "{\"a\":\"-12.25\",\"b\":2.0,\"c\":\"1x\",\"d\":\"\"}"));
    float ppm = 0.0f;
    TEST_ASSERT_TRUE(page_json_ppm(doc["a"], &ppm));
    TEST_ASSERT_EQUAL_FLOAT(-12.25f, ppm);
    TEST_ASSERT_FALSE(page_json_ppm(doc["b"], &ppm));
    TEST_ASSERT_FALSE(page_json_ppm(doc["c"], &ppm));
    TEST_ASSERT_FALSE(page_json_ppm(doc["d"], &ppm));
    TEST_ASSERT_FALSE(page_json_ppm(doc["missing"], &ppm));
}

static void test_absent_null_and_blank_fields_use_defaults() {
    PageParams out = {};
    TEST_ASSERT_EQUAL(PageError::None, resolve("{}", &out));
    TEST_ASSERT_EQUAL(PageError::None, resolve("{\"capcode\":null,\"frequency\":null,\"power\":null}", &out));
    TEST_ASSERT_EQUAL(PageError::None, resolve("{\"capcode\":\"\",\"frequency\":\"\",\"power\":\"\"}", &out));
    TEST_ASSERT_EQUAL_UINT64(DEFAULTS.capcode, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(DEFAULTS.frequency_mhz, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(DEFAULTS.power_dbm, out.power_dbm);
}

static void test_present() {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, "{\"a\":\"\",\"b\":\" \",\"c\":0,\"d\":\"x\",\"e\":null}"));
    TEST_ASSERT_FALSE(page_json_present(doc["a"]));
    TEST_ASSERT_FALSE(page_json_present(doc["b"]));
    TEST_ASSERT_TRUE(page_json_present(doc["c"]));
    TEST_ASSERT_TRUE(page_json_present(doc["d"]));
    TEST_ASSERT_FALSE(page_json_present(doc["e"]));
    TEST_ASSERT_FALSE(page_json_present(doc["missing"]));
    JsonDocument nul;
    TEST_ASSERT_FALSE(deserializeJson(nul, "{\"n\":\"\\u0000x\"}"));
    TEST_ASSERT_TRUE(page_json_present(nul["n"]));
}

static void test_mail_drop() {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc,
        "{\"t\":true,\"f\":false,\"st\":\"true\",\"sf\":\"false\",\"one\":1,\"s1\":\"1\",\"up\":\"TRUE\",\"blank\":\"\"}"));
    bool value = true;
    TEST_ASSERT_TRUE(page_json_mail_drop(doc["missing"], &value));
    TEST_ASSERT_FALSE(value);
    TEST_ASSERT_TRUE(page_json_mail_drop(doc["t"], &value));
    TEST_ASSERT_TRUE(value);
    TEST_ASSERT_TRUE(page_json_mail_drop(doc["f"], &value));
    TEST_ASSERT_FALSE(value);
    TEST_ASSERT_TRUE(page_json_mail_drop(doc["st"], &value));
    TEST_ASSERT_TRUE(value);
    TEST_ASSERT_TRUE(page_json_mail_drop(doc["sf"], &value));
    TEST_ASSERT_FALSE(value);
    TEST_ASSERT_FALSE(page_json_mail_drop(doc["one"], &value));
    TEST_ASSERT_FALSE(page_json_mail_drop(doc["s1"], &value));
    TEST_ASSERT_FALSE(page_json_mail_drop(doc["up"], &value));
    value = true;
    TEST_ASSERT_TRUE(page_json_mail_drop(doc["blank"], &value));
    TEST_ASSERT_FALSE(value);
}

static void test_stored_frequency_round_trips_exactly() {
    const char* values[] = {"929.6625", "931.9375", "433.92", "999.9999", "400"};
    for (const char* text : values) {
        float frequency = 0.0f;
        TEST_ASSERT_TRUE_MESSAGE(page_parse_frequency(text, &frequency), text);
        JsonDocument doc;
        page_json_set_frequency(doc["frequency"].to<JsonVariant>(), frequency);
        std::string serialized;
        serializeJson(doc, serialized);
        TEST_ASSERT_TRUE_MESSAGE(doc["frequency"].is<const char*>(), serialized.c_str());
        JsonDocument reread;
        TEST_ASSERT_FALSE(deserializeJson(reread, serialized));
        PageParams out = {};
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None,
                                  page_params_from_json(reread["capcode"], reread["frequency"], reread["power"],
                                                        DEFAULTS, 0.0, &out),
                                  serialized.c_str());
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(frequency, out.frequency_mhz, text);
    }
}

static void test_backup_flex_settings_are_validated_as_a_set() {
    JsonDocument doc;
    PageParams out = {};
    TEST_ASSERT_FALSE(deserializeJson(doc,
        "{\"flex\":{\"default_capcode\":\"4297068542\",\"default_frequency\":\"931.9375\",\"default_txpower\":\"20\"}}"));
    JsonObjectConst flex = doc["flex"];
    TEST_ASSERT_EQUAL(PageError::None, page_params_from_json(flex["default_capcode"], flex["default_frequency"],
                                                             flex["default_txpower"], DEFAULTS, 0.0, &out));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, out.capcode);
    TEST_ASSERT_EQUAL_INT8(20, out.power_dbm);

    TEST_ASSERT_FALSE(deserializeJson(doc, "{\"flex\":{\"default_frequency\":931.9375}}"));
    flex = doc["flex"];
    TEST_ASSERT_EQUAL(PageError::Frequency, page_params_from_json(flex["default_capcode"], flex["default_frequency"],
                                                                  flex["default_txpower"], DEFAULTS, 0.0, &out));

    const char* invalid_power[] = {"{\"flex\":{\"default_txpower\":10.0}}", "{\"flex\":{\"default_txpower\":20}}"};
    for (const char* json : invalid_power) {
        TEST_ASSERT_FALSE(deserializeJson(doc, json));
        flex = doc["flex"];
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Power,
                                  page_params_from_json(flex["default_capcode"], flex["default_frequency"],
                                                        flex["default_txpower"], DEFAULTS, 0.0, &out),
                                  json);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_page_fields_are_text);
    RUN_TEST(test_json_power_must_be_an_exact_integer);
    RUN_TEST(test_json_capcode_must_be_an_exact_integer);
    RUN_TEST(test_json_frequency_must_be_mhz_with_up_to_4_decimals);
    RUN_TEST(test_json_frequency_numbers_are_rejected);
    RUN_TEST(test_frequency_must_stay_in_band_with_ppm);
    RUN_TEST(test_strict_document_parse);
    RUN_TEST(test_malformed_numbers_never_reach_a_page);
    RUN_TEST(test_json_text_with_nul_is_invalid);
    RUN_TEST(test_stored_invalid_fields_take_their_default);
    RUN_TEST(test_stored_frequency_must_stay_in_band_with_ppm);
    RUN_TEST(test_boot_ppm_falls_back_to_calibration);
    RUN_TEST(test_ppm_json_is_text);
    RUN_TEST(test_absent_null_and_blank_fields_use_defaults);
    RUN_TEST(test_present);
    RUN_TEST(test_mail_drop);
    RUN_TEST(test_stored_frequency_round_trips_exactly);
    RUN_TEST(test_backup_flex_settings_are_validated_as_a_set);
    return UNITY_END();
}
