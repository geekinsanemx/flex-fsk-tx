#include <unity.h>

#include <math.h>
#include <stdio.h>

#include <initializer_list>

#include "page.h"
#include "page_stored.h"

static JsonDocument parse(const char* value) {
    char json[64];
    snprintf(json, sizeof(json), "{\"v\":%s}", value);
    JsonDocument doc;
    TEST_ASSERT_FALSE_MESSAGE((bool)deserializeJson(doc, json), value);
    return doc;
}

void setUp() {}

void tearDown() {}

static void test_frequency_reads_number_and_text() {
    const char* cases[] = {"929.6625", "929.662476", "\"929.6625\""};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        float out = 931.9375f;
        TEST_ASSERT_TRUE_MESSAGE(page_stored_frequency(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(929.6625f, out, c);
    }
}

static void test_repeated_save_and_reload_does_not_accumulate_drift() {
    const float two_float_steps_mhz = 0.0001221f;
    for (long channel = 8620000; channel <= 10000000; ++channel) {
        float original = (float)(channel / 10000.0);
        float current = original;
        char json[64];
        for (int cycle = 0; cycle < 3; ++cycle) {
            JsonDocument doc;
            doc["number"] = current;
            serializeJson(doc, json, sizeof(json));
            JsonDocument loaded;
            deserializeJson(loaded, json);
            if (!page_stored_frequency(loaded["number"], &current)) {
                TEST_FAIL_MESSAGE(json);
            }
        }
        if (fabsf(current - original) > two_float_steps_mhz) {
            TEST_FAIL_MESSAGE(json);
        }
    }
}

static void test_invalid_frequency_keeps_the_default() {
    const char* cases[] = {"null", "0", "600", "525.01", "861.99", "931937500", "\"abc\"", "\"\"", "true", "{}", "[]",
                           "\"929.66251\"", "\"929.6625x\"", "\"1e3\""};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        float out = 931.9375f;
        TEST_ASSERT_FALSE_MESSAGE(page_stored_frequency(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(931.9375f, out, c);
    }
}

static void test_power_reads_number_and_text() {
    const char* cases[] = {"20", "20.0", "\"20\""};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        float out = 10.0f;
        TEST_ASSERT_TRUE_MESSAGE(page_stored_power(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(20.0f, out, c);
    }
}

static void test_invalid_power_keeps_the_default() {
    const char* cases[] = {"null", "0", "1", "18", "19", "21", "10.5", "-5", "\"abc\"", "\"10.5\"", "\"20.0\"", "\"2e1\"", "true"};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        float out = 10.0f;
        TEST_ASSERT_FALSE_MESSAGE(page_stored_power(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(10.0f, out, c);
    }
}

static void test_capcode_reads_number_and_text() {
    const char* cases[] = {"4297068542", "\"4297068542\""};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        uint64_t out = 37137;
        TEST_ASSERT_TRUE_MESSAGE(page_stored_capcode(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_UINT64_MESSAGE(4297068542ULL, out, c);
    }
}

static void test_invalid_capcode_keeps_the_default() {
    const char* cases[] = {"null", "0", "-1", "1933313", "2101248", "4297068543", "1234.5", "1e300", "\"abc\"", "\"\"",
                           "true", "false", "\"1e\"", "\"1e3\"", "\"37137x\"", "\"037137\"", "\"37137\\u0000x\"", "[1]", "{}"};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        uint64_t out = 37137;
        TEST_ASSERT_FALSE_MESSAGE(page_stored_capcode(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_UINT64_MESSAGE(37137ULL, out, c);
    }
}

static void test_ppm_reads_number_and_text() {
    const char* cases[] = {"-1.5", "\"-1.50\""};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        float out = 4.3f;
        TEST_ASSERT_TRUE_MESSAGE(page_stored_ppm(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(-1.5f, out, c);
    }
}

static void test_zero_or_invalid_ppm_keeps_the_nvs_calibration() {
    const char* cases[] = {"null", "0", "0.0", "\"0.00\"", "50.01", "-51", "\"abc\"", "\"\"", "{}",
                           "true", "\"1e\"", "\"nan\"", "\"2.5x\"", "\"50.01\"", "[1]"};
    for (const char* c : cases) {
        JsonDocument doc = parse(c);
        float out = 4.3f;
        TEST_ASSERT_FALSE_MESSAGE(page_stored_ppm(doc["v"], &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(4.3f, out, c);
    }
}

static void test_calibration_limits() {
    for (float ppm : {2.0f, -2.5f, 0.0f, 50.0f, -50.0f}) {
        TEST_ASSERT_TRUE(page_ppm_valid(ppm));
    }
    for (float ppm : {500.0f, 50.01f, -50.01f, NAN, INFINITY, -INFINITY}) {
        TEST_ASSERT_FALSE(page_ppm_valid(ppm));
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_frequency_reads_number_and_text);
    RUN_TEST(test_repeated_save_and_reload_does_not_accumulate_drift);
    RUN_TEST(test_invalid_frequency_keeps_the_default);
    RUN_TEST(test_power_reads_number_and_text);
    RUN_TEST(test_invalid_power_keeps_the_default);
    RUN_TEST(test_capcode_reads_number_and_text);
    RUN_TEST(test_invalid_capcode_keeps_the_default);
    RUN_TEST(test_ppm_reads_number_and_text);
    RUN_TEST(test_zero_or_invalid_ppm_keeps_the_nvs_calibration);
    RUN_TEST(test_calibration_limits);
    return UNITY_END();
}
