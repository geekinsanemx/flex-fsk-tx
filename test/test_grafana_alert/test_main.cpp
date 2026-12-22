#include <unity.h>

#include <ArduinoJson.h>
#include <string.h>

#include "grafana_alert.h"

void setUp() {}

void tearDown() {}

static void parse(JsonDocument& doc, const char* json) {
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
}

static void test_non_object_alerts_are_invalid() {
    JsonDocument doc;
    parse(doc, "[null, 123, \"text\", [], {\"labels\":{\"alertname\":\"Ok\"}}]");
    JsonArrayConst alerts = doc.as<JsonArrayConst>();
    TEST_ASSERT_FALSE(grafana_alert_is_object(alerts[0]));
    TEST_ASSERT_FALSE(grafana_alert_is_object(alerts[1]));
    TEST_ASSERT_FALSE(grafana_alert_is_object(alerts[2]));
    TEST_ASSERT_FALSE(grafana_alert_is_object(alerts[3]));
    TEST_ASSERT_TRUE(grafana_alert_is_object(alerts[4]));
    TEST_ASSERT_EQUAL_STRING("Expected alert object", GRAFANA_INVALID_ALERT_ERROR);
}

static void test_alert_name_falls_back_like_the_server() {
    JsonDocument doc;
    parse(doc, "[null, {\"labels\":{}}, {\"labels\":{\"alertname\":\"\"}}, {\"labels\":{\"alertname\":42}},"
               " {\"labels\":\"x\"}, {\"labels\":{\"alertname\":\"DiskFull\"}}]");
    JsonArrayConst alerts = doc.as<JsonArrayConst>();
    TEST_ASSERT_EQUAL_STRING("Unknown Alert", grafana_alert_name(alerts[0]));
    TEST_ASSERT_EQUAL_STRING("Unknown Alert", grafana_alert_name(alerts[1]));
    TEST_ASSERT_EQUAL_STRING("Unknown Alert", grafana_alert_name(alerts[2]));
    TEST_ASSERT_EQUAL_STRING("Unknown Alert", grafana_alert_name(alerts[3]));
    TEST_ASSERT_EQUAL_STRING("Unknown Alert", grafana_alert_name(alerts[4]));
    TEST_ASSERT_EQUAL_STRING("DiskFull", grafana_alert_name(alerts[5]));
}

static void test_legacy_pager_labels_are_rejected() {
    JsonDocument doc;
    parse(doc, "[{\"labels\":{\"pager_capcode\":\"123456\"}}, {\"labels\":{\"pager_frequency\":\"400\"}},"
               " {\"labels\":{\"pager_mail_drop\":\"true\"}}, {\"labels\":{\"capcode\":\"123456\"}}, {}]");
    JsonArrayConst alerts = doc.as<JsonArrayConst>();
    TEST_ASSERT_EQUAL_STRING("Unsupported label pager_capcode: use capcode",
                             grafana_unsupported_label_error(alerts[0]["labels"]));
    TEST_ASSERT_EQUAL_STRING("Unsupported label pager_frequency: use frequency",
                             grafana_unsupported_label_error(alerts[1]["labels"]));
    TEST_ASSERT_EQUAL_STRING("Unsupported label pager_mail_drop: use mail_drop",
                             grafana_unsupported_label_error(alerts[2]["labels"]));
    TEST_ASSERT_NULL(grafana_unsupported_label_error(alerts[3]["labels"]));
    TEST_ASSERT_NULL(grafana_unsupported_label_error(alerts[4]["labels"]));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_non_object_alerts_are_invalid);
    RUN_TEST(test_alert_name_falls_back_like_the_server);
    RUN_TEST(test_legacy_pager_labels_are_rejected);
    return UNITY_END();
}
