#include "../protocol/grafana_alert.h"

static constexpr const char* GRAFANA_UNKNOWN_ALERT = "Unknown Alert";

bool grafana_alert_is_object(const JsonVariantConst& alert) {
    return alert.is<JsonObjectConst>();
}

const char* grafana_alert_name(const JsonVariantConst& alert) {
    JsonVariantConst name = alert["labels"]["alertname"];
    if (name.is<const char*>()) {
        const char* text = name.as<const char*>();
        if (text != nullptr && text[0] != '\0') {
            return text;
        }
    }
    return GRAFANA_UNKNOWN_ALERT;
}

const char* grafana_unsupported_label_error(const JsonVariantConst& labels) {
    static constexpr const char* LEGACY_LABELS[][2] = {
        {"pager_capcode", "Unsupported label pager_capcode: use capcode"},
        {"pager_frequency", "Unsupported label pager_frequency: use frequency"},
        {"pager_mail_drop", "Unsupported label pager_mail_drop: use mail_drop"},
    };
    for (const auto& label : LEGACY_LABELS) {
        if (!labels[label[0]].isNull()) {
            return label[1];
        }
    }
    return nullptr;
}
