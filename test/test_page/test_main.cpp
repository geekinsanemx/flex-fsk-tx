#include <unity.h>

#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "page.h"

static const PageParams DEFAULTS = {1234567ULL, 931.9375f, 2, false};

static PageError resolve(const char* capcode, const char* frequency, const char* power, PageParams* out) {
    PageInput input = {capcode, frequency, power, nullptr};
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

static void test_frequency_accepted() {
    const char* cases[][2] = {
        {"400", "400"}, {"525", "525"}, {"862", "862"}, {"1000", "1000"},
        {"931.9375", "931.9375"}, {"931.0", "931"}, {"929.6625", "929.6625"},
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
        "931937500", "433000000", "931.93750", "931.93751", "931.", ".9375", "0931.9375", "+931.9375", "9.319375e2",
        " 931.9375", "931.9375 ",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Frequency, resolve(nullptr, c, nullptr, &out), c);
    }
}

static void test_power_accepted() {
    const char* cases[][2] = {{"2", "2"}, {"17", "17"}, {"20", "20"}, {"10", "10"}};
    for (const auto& c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, resolve(nullptr, nullptr, c[0], &out), c[0]);
        TEST_ASSERT_EQUAL_INT8_MESSAGE(atoi(c[1]), out.power_dbm, c[0]);
    }
}

static void test_power_rejected() {
    const char* cases[] = {"0", "1", "18", "19", "21", "-4", "10.5", "10.0", "20.0", "020", "+20", "2e1", " 20", "20 ", "abc", "true"};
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
        "abc", "true", "1.5", "+1", "1junk", "-5", "18446744073709551616", "01234567", "1234567.0", " 1234567", "1234567 ", "99999999999",
    };
    for (const char* c : cases) {
        PageParams out;
        TEST_ASSERT_EQUAL_MESSAGE(PageError::Capcode, resolve(c, nullptr, nullptr, &out), c);
    }
}

static void test_rejection_leaves_output_untouched() {
    PageParams out = {7ULL, 433.0f, 10, true};
    TEST_ASSERT_EQUAL(PageError::Power, resolve("1111111", "931.9375", "10.5", &out));
    TEST_ASSERT_EQUAL_UINT64(7ULL, out.capcode);
    TEST_ASSERT_EQUAL_FLOAT(433.0f, out.frequency_mhz);
    TEST_ASSERT_EQUAL_INT8(10, out.power_dbm);
    TEST_ASSERT_TRUE(out.mail_drop);
}

static void test_mail_drop() {
    PageParams out;
    for (const char* c : {"true", "false", "", " "}) {
        PageInput input = {nullptr, nullptr, nullptr, c};
        TEST_ASSERT_EQUAL_MESSAGE(PageError::None, page_params_resolve(input, DEFAULTS, &out), c);
        TEST_ASSERT_EQUAL_MESSAGE(strcmp(c, "true") == 0, out.mail_drop, c);
    }
    for (const char* c : {"1", "0", "True", "yes", " true", "null"}) {
        PageInput input = {nullptr, nullptr, nullptr, c};
        TEST_ASSERT_EQUAL_MESSAGE(PageError::MailDrop, page_params_resolve(input, DEFAULTS, &out), c);
    }
}

static void test_oversized_field_rejected() {
    PageParams out;
    TEST_ASSERT_EQUAL(PageError::Frequency, resolve(nullptr, "931.937500000000000000000000000000000", nullptr, &out));
}

static void test_invalid_default_rejected_when_field_absent() {
    PageParams out;
    PageInput input = {nullptr, nullptr, nullptr, nullptr};
    PageParams bad_frequency = {1234567ULL, 600.0f, 2, false};
    TEST_ASSERT_EQUAL(PageError::Frequency, page_params_resolve(input, bad_frequency, &out));
    PageParams bad_power = {1234567ULL, 931.9375f, 18, false};
    TEST_ASSERT_EQUAL(PageError::Power, page_params_resolve(input, bad_power, &out));
    PageParams bad_capcode = {2000000ULL, 931.9375f, 2, false};
    TEST_ASSERT_EQUAL(PageError::Capcode, page_params_resolve(input, bad_capcode, &out));
    PageInput explicit_ok = {nullptr, "931.9375", "10", nullptr};
    TEST_ASSERT_EQUAL(PageError::None, page_params_resolve(explicit_ok, bad_power, &out));
}

static void test_ppm_accepted() {
    const char* cases[] = {"2", "2.0", "2.00", "-2.50", "4.3", "0", "0.00", "50", "-50.00", "0.02"};
    for (const char* c : cases) {
        float out = 9.0f;
        TEST_ASSERT_TRUE_MESSAGE(page_parse_ppm(c, &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(strtof(c, nullptr), out, c);
    }
}

static void test_invalid_ppm_keeps_the_calibration() {
    const char* cases[] = {"abc", "", " ", "-", "--2", "+2", "2.", ".5", "2.123", "02", "2.0x", " 2.0", "2.0 ", "2,0", "50.01", "-50.01", "100", "nan", "1e1"};
    for (const char* c : cases) {
        float out = 2.0f;
        TEST_ASSERT_FALSE_MESSAGE(page_parse_ppm(c, &out), c);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(2.0f, out, c);
    }
}

static void test_single_field_parsers_reject_blank_and_keep_output() {
    for (const char* c : {"", " ", "abc", "0"}) {
        uint64_t capcode = 37137ULL;
        float frequency = 931.9375f;
        int8_t power = 20;
        TEST_ASSERT_FALSE_MESSAGE(page_parse_capcode(c, &capcode), c);
        TEST_ASSERT_FALSE_MESSAGE(page_parse_frequency(c, &frequency), c);
        TEST_ASSERT_FALSE_MESSAGE(page_parse_power(c, &power), c);
        TEST_ASSERT_EQUAL_UINT64(37137ULL, capcode);
        TEST_ASSERT_EQUAL_FLOAT(931.9375f, frequency);
        TEST_ASSERT_EQUAL_INT8(20, power);
    }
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
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Frequency), "862-1000 MHz, up to 4 decimals"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::MailDrop), "true or false"));
    TEST_ASSERT_NOT_NULL(strstr(page_error_message(PageError::Power), "2-17 or 20"));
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
    RUN_TEST(test_mail_drop);
    RUN_TEST(test_oversized_field_rejected);
    RUN_TEST(test_invalid_default_rejected_when_field_absent);
    RUN_TEST(test_ppm_accepted);
    RUN_TEST(test_invalid_ppm_keeps_the_calibration);
    RUN_TEST(test_single_field_parsers_reject_blank_and_keep_output);
    RUN_TEST(test_predicates);
    RUN_TEST(test_error_messages);
    return UNITY_END();
}
