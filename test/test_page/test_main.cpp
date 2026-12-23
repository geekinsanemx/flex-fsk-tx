#include <unity.h>

#include <stdlib.h>
#include <string.h>

#include "page.h"

static const PageParams DEFAULTS = {1234567ULL, 931.9375f, 2};

static PageError resolve(const char* capcode, const char* frequency, const char* power, PageParams* out) {
    PageInput input = {capcode, frequency, power};
    return page_params_resolve(input, DEFAULTS, 0.0, out);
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

static void test_frequency_accepted() {
    const char* cases[] = {"400", "525", "862", "1000", "931.9375", "929.6625", "433.92", "433.0", "999.9999"};
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(nullptr, c, nullptr, &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE((float)strtod(c, nullptr), out.frequency_mhz, c);
    }
}

static void test_frequency_rejected() {
    const char* cases[] = {
        "931937500", "433000000", "931.93751", "931.937500", "433.", ".5", "0931.9375", " 931.9375",
        "931.9375 ", "+931.9375", "-433", "399.9999", "525.0001", "861.9999", "1000.0001", "600", "0",
        "abc", "NaN", "inf", "1e3", "9.319375e8", "0x190", "931.9375junk", "true", "931,9375",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, resolve(nullptr, c, nullptr, &out), c);
    }
}

static void test_power_accepted() {
    const char* cases[] = {"2", "9", "10", "17", "20"};
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(nullptr, nullptr, c, &out), c);
        TEST_ASSERT_EQUAL_INT8_MESSAGE(atoi(c), out.power_dbm, c);
    }
}

static void test_power_rejected() {
    const char* cases[] = {
        "20.0", "10.0", "10.", "10.5", "010", "02", " 10", "10 ", "+10", "-4", "0", "1", "18", "19", "21",
        "1e1", "0x14", "abc", "true",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Power, resolve(nullptr, nullptr, c, &out), c);
    }
}

static void test_capcode_accepted() {
    const char* cases[] = {"1", "37137", "1933312", "2101249", "4297068542"};
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(c, nullptr, nullptr, &out), c);
        TEST_ASSERT_EQUAL_UINT64_MESSAGE(strtoull(c, nullptr, 10), out.capcode, c);
    }
}

static void test_capcode_rejected() {
    const char* cases[] = {
        "0", "0037137", " 37137", "37137 ", "1933313", "1998849", "2101248", "4297068543",
        "abc", "true", "1.5", "37137.0", "+1", "1junk", "-5", "18446744073709551616", "11 11",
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

static void test_invalid_default_rejected_when_field_absent() {
    PageParams out;
    PageInput input = {nullptr, nullptr, nullptr};
    PageParams bad_frequency = {1234567ULL, 600.0f, 2};
    TEST_ASSERT_EQUAL(PageError::Frequency, page_params_resolve(input, bad_frequency, 0.0, &out));
    PageParams bad_power = {1234567ULL, 931.9375f, 18};
    TEST_ASSERT_EQUAL(PageError::Power, page_params_resolve(input, bad_power, 0.0, &out));
    PageParams bad_capcode = {2000000ULL, 931.9375f, 2};
    TEST_ASSERT_EQUAL(PageError::Capcode, page_params_resolve(input, bad_capcode, 0.0, &out));
    PageInput explicit_ok = {nullptr, "931.9375", "10"};
    TEST_ASSERT_EQUAL(PageError::None, page_params_resolve(explicit_ok, bad_power, 0.0, &out));
}

static void test_single_field_parsers() {
    float frequency = 0.0f;
    TEST_ASSERT_TRUE(page_parse_frequency("931.9375", &frequency));
    TEST_ASSERT_EQUAL_FLOAT(931.9375f, frequency);
    TEST_ASSERT_FALSE(page_parse_frequency("931937500", &frequency));
    TEST_ASSERT_FALSE(page_parse_frequency("", &frequency));
    TEST_ASSERT_FALSE(page_parse_frequency(nullptr, &frequency));
    int8_t power = 0;
    TEST_ASSERT_TRUE(page_parse_power("20", &power));
    TEST_ASSERT_EQUAL_INT8(20, power);
    TEST_ASSERT_FALSE(page_parse_power("20.0", &power));
    TEST_ASSERT_FALSE(page_parse_power(nullptr, &power));
    uint64_t capcode = 0;
    TEST_ASSERT_TRUE(page_parse_capcode("4297068542", &capcode));
    TEST_ASSERT_EQUAL_UINT64(4297068542ULL, capcode);
    TEST_ASSERT_FALSE(page_parse_capcode("04297068542", &capcode));
    TEST_ASSERT_FALSE(page_parse_capcode(nullptr, &capcode));
}

static void test_mail_drop_text() {
    bool value = true;
    TEST_ASSERT_TRUE(page_parse_mail_drop(nullptr, &value));
    TEST_ASSERT_FALSE(value);
    TEST_ASSERT_TRUE(page_parse_mail_drop("true", &value));
    TEST_ASSERT_TRUE(value);
    TEST_ASSERT_TRUE(page_parse_mail_drop("false", &value));
    TEST_ASSERT_FALSE(value);
    TEST_ASSERT_TRUE(page_parse_mail_drop("", &value));
    TEST_ASSERT_FALSE(value);
    TEST_ASSERT_TRUE(page_parse_mail_drop("   ", &value));
    TEST_ASSERT_FALSE(value);
    const char* invalid[] = {"1", "0", "TRUE", "yes", " true", "true "};
    for (const char* c : invalid) {
        TEST_ASSERT_FALSE_MESSAGE(page_parse_mail_drop(c, &value), c);
    }
}

static void test_frequency_with_ppm_correction() {
    TEST_ASSERT_TRUE(page_ppm_valid(0.0));
    TEST_ASSERT_TRUE(page_ppm_valid(-50.0));
    TEST_ASSERT_TRUE(page_ppm_valid(50.0));
    TEST_ASSERT_FALSE(page_ppm_valid(50.01));
    TEST_ASSERT_FALSE(page_ppm_valid(-50.01));
    TEST_ASSERT_FALSE(page_frequency_valid_with_ppm(525.0, 1.0));
    TEST_ASSERT_FALSE(page_frequency_valid_with_ppm(862.0, -1.0));
    TEST_ASSERT_FALSE(page_frequency_valid_with_ppm(400.0, -1.0));
    TEST_ASSERT_FALSE(page_frequency_valid_with_ppm(1000.0, 1.0));
    TEST_ASSERT_FALSE(page_frequency_valid_with_ppm(931.9375, 51.0));
    TEST_ASSERT_TRUE(page_frequency_valid_with_ppm(525.0, -1.0));
    TEST_ASSERT_TRUE(page_frequency_valid_with_ppm(862.0, 1.0));
    TEST_ASSERT_TRUE(page_frequency_valid_with_ppm(525.0, 0.0));
    TEST_ASSERT_TRUE(page_frequency_valid_with_ppm(931.9375, 50.0));
    TEST_ASSERT_TRUE(page_frequency_valid_with_ppm(931.9375, -50.0));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Correction), "-50 to 50"));

    PageParams out = {};
    PageInput explicit_edge = {nullptr, "525", nullptr};
    TEST_ASSERT_EQUAL(PageError::Correction, page_params_resolve(explicit_edge, DEFAULTS, 1.0, &out));
    TEST_ASSERT_EQUAL(PageError::None, page_params_resolve(explicit_edge, DEFAULTS, -1.0, &out));
    PageInput no_fields = {nullptr, nullptr, nullptr};
    PageParams edge_default = {1234567ULL, 862.0f, 10};
    TEST_ASSERT_EQUAL(PageError::Correction, page_params_resolve(no_fields, edge_default, -1.0, &out));
    TEST_ASSERT_EQUAL(PageError::None, page_params_resolve(no_fields, edge_default, 1.0, &out));
}

static void test_ppm_text() {
    const char* valid[][2] = {
        {"0", "0"}, {"4.3", "4.3"}, {"-4.30", "-4.3"}, {"50", "50"}, {"-50", "-50"}, {"0.02", "0.02"}, {"12.5", "12.5"},
    };
    for (const auto& c : valid) {
        float ppm = 99.0f;
        TEST_ASSERT_TRUE_MESSAGE(page_parse_ppm(c[0], &ppm), c[0]);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(strtof(c[1], nullptr), ppm, c[0]);
    }
    const char* invalid[] = {
        "", " ", "1x", "abc", "+1", "01", "-0.", "4.", ".5", "4.301", "50.01", "-50.01", "51", "1e1", " 4", "4 ",
    };
    for (const char* c : invalid) {
        float ppm = 0.0f;
        TEST_ASSERT_FALSE_MESSAGE(page_parse_ppm(c, &ppm), c);
    }
    float ppm = 0.0f;
    TEST_ASSERT_FALSE(page_parse_ppm(nullptr, &ppm));
}

static void test_predicates() {
    TEST_ASSERT_TRUE(page_power_valid(20));
    TEST_ASSERT_FALSE(page_power_valid(18));
    TEST_ASSERT_TRUE(page_frequency_valid(931.9375f));
    TEST_ASSERT_FALSE(page_frequency_valid(600.0f));
    TEST_ASSERT_TRUE(page_capcode_valid(2101249ULL));
    TEST_ASSERT_FALSE(page_capcode_valid(1998849ULL));
}

static void test_error_messages() {
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Capcode), "2101249-4297068542"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Frequency), "862-1000 MHz"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Frequency), "4 decimals"));
    TEST_ASSERT_NULL(strstr(page_error_message(PageError::Frequency), "Hz)"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Power), "2-17 or 20"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::MailDrop), "true or false"));
    TEST_ASSERT_EQUAL_STRING("", page_error_message(PageError::None));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_absent_fields_use_defaults);
    RUN_TEST(test_blank_fields_use_defaults);
    RUN_TEST(test_frequency_accepted);
    RUN_TEST(test_frequency_rejected);
    RUN_TEST(test_power_accepted);
    RUN_TEST(test_power_rejected);
    RUN_TEST(test_capcode_accepted);
    RUN_TEST(test_capcode_rejected);
    RUN_TEST(test_rejection_leaves_output_untouched);
    RUN_TEST(test_invalid_default_rejected_when_field_absent);
    RUN_TEST(test_single_field_parsers);
    RUN_TEST(test_mail_drop_text);
    RUN_TEST(test_frequency_with_ppm_correction);
    RUN_TEST(test_ppm_text);
    RUN_TEST(test_predicates);
    RUN_TEST(test_error_messages);
    return UNITY_END();
}
