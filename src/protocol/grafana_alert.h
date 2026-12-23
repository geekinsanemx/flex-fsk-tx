#ifndef GRAFANA_ALERT_H
#define GRAFANA_ALERT_H

#include <ArduinoJson.h>

constexpr const char* GRAFANA_INVALID_ALERT_ERROR = "Expected alert object";

bool grafana_alert_is_object(const JsonVariantConst& alert);
const char* grafana_alert_name(const JsonVariantConst& alert);
const char* grafana_unsupported_label_error(const JsonVariantConst& labels);

#endif
