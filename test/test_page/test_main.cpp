#include <unity.h>

#include <stdlib.h>
#include <string.h>

#include "page.h"

static const PageParams DEFAULTS = {1234567ULL, 931.9375f, 2};

static PageError resolve(const char* capcode, const char* frequency, const char* power, PageParams* out) {
    PageInput input = {capcode, frequency, power};
    return page_params_resolve(input, DEFAULTS, out);
}

void setUp() {}

void tearDown() {}

static void test_absent_fields_use_defaults() {
    PageParams out;
    TEST_ASSERT_EQUAL(PageError::None, resolve(nullptr, nullptr, nullptr, &out));
    TEST_ASSERT_EQUAL_UINT64(DEFAULTS.capcode, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(DEFAULTS.frequency_mhz, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(DEFAULTS.power_dbm, out.power_dbm);
}

static void test_blank_fields_use_defaults() {
    PageParams out;
    TEST_ASSERT_EQUAL(PageError::None, resolve("", " \t ", "\r\n", &out));
    TEST_ASSERT_EQUAL_UINT64(DEFAULTS.capcode, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(DEFAULTS.frequency_mhz, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(DEFAULTS.power_dbm, out.power_dbm);
}

static void test_frequency_accepted_mhz_and_hz() {
    const char* cases[][2] = {
        {"400", "400"}, {"525", "525"}, {"862", "862"}, {"1000", "1000"},
        {"931.9375", "931.9375"}, {"931937500", "931.9375"}, {"433000000", "433"},
    };
    for (const auto& c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(nullptr, c[0], nullptr, &out), c[0]);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE((float)strtod(c[1], nullptr), out.frequency_mhz, c[0]);
    }
}

static void test_frequency_rejected() {
    const char* cases[] = {
        "399.99", "525.01", "861.99", "1000.01", "1500000", "300", "600", "1100", "0", "-1",
        "abc", "NaN", "1e309", "931.9375junk", "525.00001", "1000.00001", "true",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, resolve(nullptr, c, nullptr, &out), c);
    }
}

static void test_power_accepted() {
    const char* cases[][2] = {{"2", "2"}, {"17", "17"}, {"20", "20"}, {"10", "10"}, {"10.0", "10"}};
    for (const auto& c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(nullptr, nullptr, c[0], &out), c[0]);
        TEST_ASSERT_EQUAL_INT8_MESSAGE(atoi(c[1]), out.power_dbm, c[0]);
    }
}

static void test_power_rejected() {
    const char* cases[] = {"0", "1", "18", "19", "21", "-4", "10.5", "10.0000001", "10.0000000000000001", "abc", "true"};
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Power, resolve(nullptr, nullptr, c, &out), c);
    }
}

static void test_capcode_accepted() {
    const char* cases[] = {"1", "1933312", "2101249", "4297068542"};
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(c, nullptr, nullptr, &out), c);
        TEST_ASSERT_EQUAL_UINT64_MESSAGE(strtoull(c, nullptr, 10), out.capcode, c);
    }
}

static void test_capcode_rejected() {
    const char* cases[] = {
        "0", "1933313", "1998849", "2031614", "2101248", "4297068543",
        "abc", "true", "1.5", "+1", "1junk", "-5", "18446744073709551616",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Capcode, resolve(c, nullptr, nullptr, &out), c);
    }
}

static void test_rejection_leaves_output_untouched() {
    PageParams out = {7ULL, 433.0f, 10};
    TEST_ASSERT_EQUAL(PageError::Power, resolve("1111111", "931.9375", "10.5", &out));
    TEST_ASSERT_EQUAL_UINT64(7ULL, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(433.0f, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(10, out.power_dbm);
}

static void test_surrounding_whitespace_is_trimmed() {
    PageParams out;
    TEST_ASSERT_EQUAL(PageError::None, resolve(" 1111111 ", "\t931.9375\n", " 10 ", &out));
    TEST_ASSERT_EQUAL_UINT64(1111111ULL, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(931.9375f, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(10, out.power_dbm);
    TEST_ASSERT_EQUAL(PageError::Capcode, resolve("11 11", nullptr, nullptr, &out));
}

static void test_oversized_field_rejected() {
    PageParams out;
    TEST_ASSERT_EQUAL(PageError::Frequency, resolve(nullptr, "931.937500000000000000000000000000000", nullptr, &out));
}

static void test_invalid_default_rejected_when_field_absent() {
    PageParams out;
    PageInput input = {nullptr, nullptr, nullptr};
    PageParams bad_frequency = {1234567ULL, 600.0f, 2};
    TEST_ASSERT_EQUAL(PageError::Frequency, page_params_resolve(input, bad_frequency, &out));
    PageParams bad_power = {1234567ULL, 931.9375f, 18};
    TEST_ASSERT_EQUAL(PageError::Power, page_params_resolve(input, bad_power, &out));
    PageParams bad_capcode = {2000000ULL, 931.9375f, 2};
    TEST_ASSERT_EQUAL(PageError::Capcode, page_params_resolve(input, bad_capcode, &out));
    PageInput explicit_ok = {nullptr, "931.9375", "10"};
    TEST_ASSERT_EQUAL(PageError::None, page_params_resolve(explicit_ok, bad_power, &out));
}

static void test_grammar_rejects_non_decimal() {
    const char* frequencies[] = {"0x190", "\v433", "\f433", "inf", "nan", "433.92abc", ".", "+", "1e3", "9.319375e8", "--5"};
    for (const char* c : frequencies) {
        float value = 0.0f;
        TEST_ASSERT_FALSE_MESSAGE(page_parse_frequency(c, &value), c);
    }
    const char* powers[] = {"0x14", "\v10", "1e1", "+10", "10abc"};
    for (const char* c : powers) {
        int8_t value = 0;
        TEST_ASSERT_FALSE_MESSAGE(page_parse_power(c, &value), c);
    }
}

static void test_grammar_accepts_plain_decimal() {
    float frequency = 0.0f;
    TEST_ASSERT_TRUE(page_parse_frequency("433.", &frequency));
    TEST_ASSERT_EQUAL_FLOAT(433.0f, frequency);
    TEST_ASSERT_TRUE(page_parse_frequency("0931.9375", &frequency));
    TEST_ASSERT_EQUAL_FLOAT(931.9375f, frequency);
    int8_t power = 0;
    TEST_ASSERT_TRUE(page_parse_power("010", &power));
    TEST_ASSERT_EQUAL_INT8(10, power);
    TEST_ASSERT_FALSE(page_parse_frequency("-433", &frequency));
}

static void test_single_field_parsers_match_resolve() {
    const char* frequencies[] = {"400", "525", "862", "1000", "931937500", "433000000", "600", "abc", " 931.9375 "};
    for (const char* c : frequencies) {
        PageParams out;
        float value = 0.0f;
        bool single = page_parse_frequency(c, &value);
        bool resolved = resolve(nullptr, c, nullptr, &out) == PageError::None;
        TEST_ASSERT_EQUAL_MESSAGE(resolved, single, c);
        if (single) {
            TEST_ASSERT_EQUAL_FLOAT_MESSAGE(out.frequency_mhz, value, c);
        }
    }
    const char* capcodes[] = {"1", "1933312", "2101249", "4297068542", "0", "1998849", " 1111111 ", "abc"};
    for (const char* c : capcodes) {
        PageParams out;
        uint64_t value = 0;
        bool single = page_parse_capcode(c, &value);
        TEST_ASSERT_EQUAL_MESSAGE(resolve(c, nullptr, nullptr, &out) == PageError::None, single, c);
    }
    const char* powers[] = {"2", "17", "20", "18", "1", "10.0", "10.5"};
    for (const char* c : powers) {
        PageParams out;
        int8_t value = 0;
        bool single = page_parse_power(c, &value);
        TEST_ASSERT_EQUAL_MESSAGE(resolve(nullptr, nullptr, c, &out) == PageError::None, single, c);
    }
}

static void test_fixed_notation_strings_accepted() {
    float frequency = 0.0f;
    TEST_ASSERT_TRUE(page_parse_frequency("931937500.000000", &frequency));
    TEST_ASSERT_EQUAL_FLOAT(931.9375f, frequency);
    TEST_ASSERT_TRUE(page_parse_frequency("931.937500", &frequency));
    TEST_ASSERT_EQUAL_FLOAT(931.9375f, frequency);
    int8_t power = 0;
    TEST_ASSERT_TRUE(page_parse_power("10.000000", &power));
    TEST_ASSERT_EQUAL_INT8(10, power);
    uint64_t capcode = 0;
    TEST_ASSERT_FALSE(page_parse_capcode("1234567.000000", &capcode));
    TEST_ASSERT_TRUE(page_parse_capcode("4297068542", &capcode));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, capcode);
    TEST_ASSERT_FALSE(page_parse_frequency("1000000000000000019884624838656.000000", &frequency));
}

static void test_blank_single_field_is_not_parsed() {
    float frequency = 0.0f;
    TEST_ASSERT_FALSE(page_parse_frequency("", &frequency));
    TEST_ASSERT_FALSE(page_parse_frequency("   ", &frequency));
    TEST_ASSERT_FALSE(page_parse_frequency(nullptr, &frequency));
}

static void test_predicates() {
    TEST_ASSERT_TRUE(page_power_valid(20.0f));
    TEST_ASSERT_FALSE(page_power_valid(18.0f));
    TEST_ASSERT_FALSE(page_power_valid(10.5f));
    TEST_ASSERT_TRUE(page_frequency_valid(931.9375f));
    TEST_ASSERT_FALSE(page_frequency_valid(600.0f));
    TEST_ASSERT_TRUE(page_capcode_valid(2101249ULL));
    TEST_ASSERT_FALSE(page_capcode_valid(1998849ULL));
}

static void test_error_messages() {
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Capcode), "2101249-4297068542"));
    TEST_ASSERT_NULL(strstr(page_error_message(PageError::Capcode), "1998849"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Frequency), "862-1000"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Power), "2-17 or 20"));
    TEST_ASSERT_EQUAL_STRING("", page_error_message(PageError::None));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_absent_fields_use_defaults);
    RUN_TEST(test_blank_fields_use_defaults);
    RUN_TEST(test_frequency_accepted_mhz_and_hz);
    RUN_TEST(test_frequency_rejected);
    RUN_TEST(test_power_accepted);
    RUN_TEST(test_power_rejected);
    RUN_TEST(test_capcode_accepted);
    RUN_TEST(test_capcode_rejected);
    RUN_TEST(test_rejection_leaves_output_untouched);
    RUN_TEST(test_surrounding_whitespace_is_trimmed);
    RUN_TEST(test_oversized_field_rejected);
    RUN_TEST(test_invalid_default_rejected_when_field_absent);
    RUN_TEST(test_grammar_rejects_non_decimal);
    RUN_TEST(test_grammar_accepts_plain_decimal);
    RUN_TEST(test_single_field_parsers_match_resolve);
    RUN_TEST(test_fixed_notation_strings_accepted);
    RUN_TEST(test_blank_single_field_is_not_parsed);
    RUN_TEST(test_predicates);
    RUN_TEST(test_error_messages);
    return UNITY_END();
}
