#include <unity.h>

#include <ArduinoJson.h>

#include "page.h"
#include "page_json.h"

void setUp() {}

void tearDown() {}

static const char* field(JsonDocument& doc, const char* json, const char* key, char* buffer, size_t len) {
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    return page_json_field(doc[key], buffer, len);
}

static void test_power_numbers_are_not_rounded_before_validation() {
    JsonDocument doc;
    char buffer[32];
    int8_t power = 0;
    TEST_ASSERT_FALSE(page_parse_power(field(doc, "{\"power\":10.0000001}", "power", buffer, sizeof(buffer)), &power));
    TEST_ASSERT_FALSE(page_parse_power(field(doc, "{\"power\":10.5}", "power", buffer, sizeof(buffer)), &power));
    TEST_ASSERT_FALSE(page_parse_power(field(doc, "{\"power\":18}", "power", buffer, sizeof(buffer)), &power));
    TEST_ASSERT_TRUE(page_parse_power(field(doc, "{\"power\":10.0}", "power", buffer, sizeof(buffer)), &power));
    TEST_ASSERT_EQUAL_INT8(10, power);
    TEST_ASSERT_TRUE(page_parse_power(field(doc, "{\"power\":20}", "power", buffer, sizeof(buffer)), &power));
    TEST_ASSERT_EQUAL_INT8(20, power);
}

static void test_frequency_numbers_are_not_rounded_before_validation() {
    JsonDocument doc;
    char buffer[32];
    float frequency = 0.0f;
    TEST_ASSERT_FALSE(page_parse_frequency(field(doc, "{\"frequency\":525.0000001}", "frequency", buffer, sizeof(buffer)), &frequency));
    TEST_ASSERT_TRUE(page_parse_frequency(field(doc, "{\"frequency\":525.0}", "frequency", buffer, sizeof(buffer)), &frequency));
    TEST_ASSERT_TRUE(page_parse_frequency(field(doc, "{\"frequency\":931.9375}", "frequency", buffer, sizeof(buffer)), &frequency));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 931.9375f, frequency);
    TEST_ASSERT_TRUE(page_parse_frequency(field(doc, "{\"frequency\":931937500}", "frequency", buffer, sizeof(buffer)), &frequency));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 931.9375f, frequency);
    TEST_ASSERT_FALSE(page_parse_frequency(field(doc, "{\"frequency\":700}", "frequency", buffer, sizeof(buffer)), &frequency));
}

static void test_capcode_must_be_a_json_integer_or_digit_string() {
    JsonDocument doc;
    char buffer[32];
    uint64_t capcode = 0;
    TEST_ASSERT_TRUE(page_parse_capcode(field(doc, "{\"capcode\":4297068542}", "capcode", buffer, sizeof(buffer)), &capcode));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, capcode);
    TEST_ASSERT_TRUE(page_parse_capcode(field(doc, "{\"capcode\":\"37137\"}", "capcode", buffer, sizeof(buffer)), &capcode));
    TEST_ASSERT_FALSE(page_parse_capcode(field(doc, "{\"capcode\":1234567.0}", "capcode", buffer, sizeof(buffer)), &capcode));
    TEST_ASSERT_FALSE(page_parse_capcode(field(doc, "{\"capcode\":-5}", "capcode", buffer, sizeof(buffer)), &capcode));
    TEST_ASSERT_FALSE(page_parse_capcode(field(doc, "{\"capcode\":2000000}", "capcode", buffer, sizeof(buffer)), &capcode));
}

static void test_absent_and_null_fields_use_defaults() {
    JsonDocument doc;
    char buffer[32];
    TEST_ASSERT_NULL(field(doc, "{}", "power", buffer, sizeof(buffer)));
    TEST_ASSERT_NULL(field(doc, "{\"power\":null}", "power", buffer, sizeof(buffer)));
}

static PageError restore(const char* json, PageParams* out) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    JsonObjectConst flex = doc["flex"];
    PageParams defaults = {37137ULL, 931.9375f, 10};
    return page_params_from_json(flex["default_capcode"], flex["default_frequency"], flex["default_txpower"],
                                 defaults, out);
}

static void test_backup_flex_settings_are_validated_as_a_set() {
    PageParams out = {};
    TEST_ASSERT_EQUAL(PageError::Capcode, restore("{\"flex\":{\"default_capcode\":\"2000000\"}}", &out));
    TEST_ASSERT_EQUAL(PageError::Frequency, restore("{\"flex\":{\"default_frequency\":700}}", &out));
    TEST_ASSERT_EQUAL(PageError::Power, restore("{\"flex\":{\"default_txpower\":18}}", &out));
    TEST_ASSERT_EQUAL(PageError::Power, restore("{\"flex\":{\"default_txpower\":10.5}}", &out));
    TEST_ASSERT_EQUAL(PageError::None, restore(
        "{\"flex\":{\"default_capcode\":\"4297068542\",\"default_frequency\":931.9375,\"default_txpower\":20}}", &out));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, out.capcode);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 931.9375f, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(20, out.power_dbm);
    TEST_ASSERT_EQUAL(PageError::None, restore("{\"flex\":{}}", &out));
    TEST_ASSERT_EQUAL_UINT64(37137ULL, out.capcode);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_power_numbers_are_not_rounded_before_validation);
    RUN_TEST(test_frequency_numbers_are_not_rounded_before_validation);
    RUN_TEST(test_capcode_must_be_a_json_integer_or_digit_string);
    RUN_TEST(test_absent_and_null_fields_use_defaults);
    RUN_TEST(test_backup_flex_settings_are_validated_as_a_set);
    return UNITY_END();
}
