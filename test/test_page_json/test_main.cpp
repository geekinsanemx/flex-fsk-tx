#include <unity.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "page.h"
#include "page_json.h"

static const PageParams DEFAULTS = {1234567ULL, 931.9375f, 10, false};
static constexpr double MAX_DRIFT_MHZ = 1.3e-4;

static PageError resolve(const char* json, PageParams* out) {
    JsonDocument doc;
    TEST_ASSERT_FALSE_MESSAGE((bool)deserializeJson(doc, json), json);
    char buffers[4][24];
    PageInput input;
    input.capcode = page_json_field(doc["capcode"], buffers[0], sizeof(buffers[0]));
    input.frequency = page_json_field(doc["frequency"], buffers[1], sizeof(buffers[1]));
    input.power = page_json_field(doc["power"], buffers[2], sizeof(buffers[2]));
    input.mail_drop = page_json_field(doc["mail_drop"], buffers[3], sizeof(buffers[3]));
    return page_params_resolve(input, DEFAULTS, out);
}

static void check_rejected(PageError expected, const char* field, const char* const* values, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        char json[96];
        snprintf(json, sizeof(json), "{\"%s\":%s}", field, values[i]);
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(expected, resolve(json, &out), json);
    }
}

void setUp() {}

void tearDown() {}

static void test_numbers_and_text_are_equivalent() {
    const char* cases[] = {
        "{\"capcode\":37137,\"frequency\":929.6625,\"power\":20,\"mail_drop\":true}",
        "{\"capcode\":\"37137\",\"frequency\":\"929.6625\",\"power\":\"20\",\"mail_drop\":\"true\"}",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(c, &out), c);
        TEST_ASSERT_EQUAL_UINT64(37137ULL, out.capcode);
        TEST_ASSERT_TRUE(out.frequency_mhz == 929.6625f);
        TEST_ASSERT_EQUAL_INT8(20, out.power_dbm);
        TEST_ASSERT_TRUE(out.mail_drop);
    }
}

static void test_missing_null_and_blank_use_defaults() {
    const char* cases[] = {
        "{}",
        "{\"capcode\":null,\"frequency\":null,\"power\":null,\"mail_drop\":null}",
        "{\"capcode\":\"\",\"frequency\":\" \",\"power\":\"\",\"mail_drop\":\"\"}",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(c, &out), c);
        TEST_ASSERT_EQUAL_UINT64(DEFAULTS.capcode, out.capcode);
        TEST_ASSERT_TRUE(out.frequency_mhz == DEFAULTS.frequency_mhz);
        TEST_ASSERT_EQUAL_INT8(DEFAULTS.power_dbm, out.power_dbm);
        TEST_ASSERT_FALSE(out.mail_drop);
    }
}

static void test_every_valid_frequency_number_is_accepted() {
    const long ranges[][2] = {{4000000, 5250000}, {8620000, 10000000}};
    for (const auto& range : ranges) {
        for (long i = range[0]; i <= range[1]; ++i) {
            for (int decimals = 0, step = 10000; decimals <= 4; ++decimals, step /= 10) {
                if (i % step != 0) {
                    continue;
                }
                char text[16];
                snprintf(text, sizeof(text), "%.*f", decimals, i / 10000.0);
                JsonDocument doc;
                deserializeJson(doc, text);
                char buffer[24];
                PageInput input = {nullptr, page_json_field(doc.as<JsonVariantConst>(), buffer, sizeof(buffer)), nullptr, nullptr};
                PageParams out;
                if (page_params_resolve(input, DEFAULTS, &out) != PageError::None || fabs(out.frequency_mhz - strtod(text, nullptr)) > MAX_DRIFT_MHZ) {
                    TEST_FAIL_MESSAGE(text);
                }
            }
        }
    }
}

static void test_invalid_numbers_rejected() {
    const char* frequency[] = {"931.93751", "931937500", "600", "1000.0001", "399.9999", "525.0001", "-931.9375", "0", "1e300", "true", "[]", "{}"};
    check_rejected(PageError::Frequency, "frequency", frequency, sizeof(frequency) / sizeof(frequency[0]));
    const char* power[] = {"20.0", "2e1", "10.5", "18", "1", "0", "-4", "20.0000001", "true", "[20]"};
    check_rejected(PageError::Power, "power", power, sizeof(power) / sizeof(power[0]));
    const char* capcode[] = {"37137.0", "1.5", "0", "-1", "2000000", "4297068543", "18446744073709551616", "true", "[1]"};
    check_rejected(PageError::Capcode, "capcode", capcode, sizeof(capcode) / sizeof(capcode[0]));
    const char* mail_drop[] = {"1", "0", "\"1\"", "\"yes\"", "[]"};
    check_rejected(PageError::MailDrop, "mail_drop", mail_drop, sizeof(mail_drop) / sizeof(mail_drop[0]));
}

static void test_text_with_a_null_character_rejected() {
    const char* text[] = {"\"37137\\u0000x\"", "\"\\u0000x\"", "\"\\u0000\""};
    check_rejected(PageError::Capcode, "capcode", text, 3);
    const char* frequency[] = {"\"931.9375\\u0000x\""};
    check_rejected(PageError::Frequency, "frequency", frequency, 1);
    const char* power[] = {"\"20\\u0000x\""};
    check_rejected(PageError::Power, "power", power, 1);
    const char* mail_drop[] = {"\"true\\u0000no\""};
    check_rejected(PageError::MailDrop, "mail_drop", mail_drop, 1);
}

static void test_long_json_value_stays_inside_the_buffer() {
    JsonDocument doc;
    deserializeJson(doc, "[1,2,3,4,5,6,7,8,9,10,11,12,13,14]");
    char memory[33];
    memset(memory, 'x', sizeof(memory) - 1);
    memory[32] = '\0';
    TEST_ASSERT_EQUAL(23, strlen(page_json_field(doc.as<JsonVariantConst>(), memory, 24)));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_numbers_and_text_are_equivalent);
    RUN_TEST(test_missing_null_and_blank_use_defaults);
    RUN_TEST(test_every_valid_frequency_number_is_accepted);
    RUN_TEST(test_invalid_numbers_rejected);
    RUN_TEST(test_text_with_a_null_character_rejected);
    RUN_TEST(test_long_json_value_stays_inside_the_buffer);
    return UNITY_END();
}
