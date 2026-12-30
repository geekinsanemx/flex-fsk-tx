/*
 * FLEX Paging Message Transmitter - ESP32 FSK Transceiver
 * ChatGPT Module - scheduled prompt execution via OpenAI API
 */

#include "../core/config.h"
#include "../services/chatgpt.h"
#include "../core/logging.h"
#include "../core/storage.h"
#include "../protocol/page_stored.h"
#include "../protocol/transmission.h"
#include "../protocol/flex_protocol.h"
#include "../network/ntp_time.h"
#include "../network/tls_trust.h"
#include "../core/utils.h"
#include "../services/service_worker.h"

#ifdef ENABLE_CHATGPT

#include <SPIFFS.h>
#include "../core/tx_lock.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <memory>

// =============================================================================
// GLOBALS (extern, declared in chatgpt.h)
// =============================================================================
ChatGPTConfig chatgpt_config;
ChatGPTActivity chatgpt_activity_log[10];
int chatgpt_activity_count = 0;
unsigned long last_chatgpt_check = 0;

// =============================================================================
// FILE-LOCAL STATE
// =============================================================================
static int chatgpt_last_http_code = 0;
static bool chatgpt_last_model_unavailable = false;

static const char* const CHATGPT_SYSTEM_PROMPT =
    "You are an assistant whose replies are shown on a pager screen that holds at most 248 characters; anything longer is cut off. "
    "Reply in 1-2 short sentences, at most 200 characters (about 30 words). "
    "Use plain text only: no emojis, no hashtags, no markdown, no special symbols.";

static const char* const CHATGPT_CONDENSE_PROMPT =
    "Rewrite the user's text so it is at most 200 characters (about 30 words). "
    "Keep its meaning and its language. Reply with the rewritten text only, in plain text: no emojis, no hashtags, no markdown.";

struct ChatGPTQueryResult {
    String response;
    String model;
    int http_code = 0;
    bool model_unavailable = false;
    bool not_started = false;
    String error;
};

struct ChatGPTModelsFetch {
    bool ok = false;
    std::vector<String> models;
    String error;
};

static ChatGPTModelsStatus chatgpt_models;
static ChatGPTTestStatus chatgpt_test;
static std::vector<uint8_t> chatgpt_in_flight_ids;

// =============================================================================
// FORWARD DECLARATIONS
// =============================================================================
static String chatgpt_query(const char* system_prompt, const String& prompt, const String& api_key, const String& model);
static void chatgpt_dispatch_prompt(ChatGPTPrompt& prompt, int prompt_index);
static bool chatgpt_is_time_to_execute(ChatGPTPrompt& prompt);
static void chatgpt_log_activity(const char* prompt_name, const char* query, const char* response,
                                 bool query_success, bool transmission_success, uint64_t capcode, float frequency, int prompt_index, bool mail_drop,
                                 const char* model);

// =============================================================================
// PROMPT / API-KEY HELPERS
// =============================================================================
String sanitize_chatgpt_prompt(String input) {
    String output = input;

    output.trim();

    output.replace("\r\n", "\n");
    output.replace("\r", "\n");

    while (output.indexOf("  ") >= 0) {
        output.replace("  ", " ");
    }

    while (output.indexOf("\n\n\n") >= 0) {
        output.replace("\n\n\n", "\n\n");
    }

    if (output.length() > 250) {
        output = output.substring(0, 250);
    }

    return output;
}

String chatgpt_encode_api_key(String api_key) {
    return base64_encode_string(api_key);
}

String chatgpt_decode_api_key(String encoded_key) {
    return base64_decode_string(encoded_key);
}

// Preserved verbatim from the original source; not called anywhere in that
// codebase either, but kept per the no-behavior-change porting rule.
static String chatgpt_mask_api_key(String api_key) {
    if (api_key.length() < 10) return "Invalid";

    String masked = api_key.substring(0, 3);
    masked += "***...***";
    masked += api_key.substring(api_key.length() - 3);
    return masked;
}

bool chatgpt_validate_api_key(String api_key) {
    return api_key.startsWith("sk-") && api_key.length() >= 20 && api_key.length() <= 200;
}

bool chatgpt_validate_model_name(const String& model) {
    if (model.length() == 0 || model.length() >= CHATGPT_MODEL_MAX_LEN) {
        return false;
    }
    for (size_t i = 0; i < model.length(); i++) {
        char c = model[i];
        if (!isAlphaNumeric(c) && c != '-' && c != '.' && c != '_' && c != ':') {
            return false;
        }
    }
    return true;
}

// =============================================================================
// CONFIG PERSISTENCE (/chatgpt_settings.json)
// =============================================================================
bool chatgpt_load_config() {
    FlashGuard fg;
    if (!fg.ok()) return false;

    File file = SPIFFS.open("/chatgpt_settings.json", "r");
    if (!file) {
        logMessage("CHATGPT: No configuration file found, using defaults");
        chatgpt_config.enabled = false;
        chatgpt_config.chatgpt_notify_failures = true;
        chatgpt_config.prompts.clear();
        chatgpt_config.prompt_count = 0;
        strncpy(chatgpt_config.api_key_b64, "", sizeof(chatgpt_config.api_key_b64) - 1);
    chatgpt_config.api_key_b64[sizeof(chatgpt_config.api_key_b64) - 1] = '\0';
        chatgpt_config.default_model[0] = '\0';
        return false;
    }

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, file);
    file.close();

    if (error) {
        logMessage("CHATGPT: Failed to parse configuration file");
        return false;
    }

    chatgpt_config.enabled = doc["enabled"] | false;
    chatgpt_config.chatgpt_notify_failures = doc["chatgpt_notify_failures"] | true;
    strlcpy(chatgpt_config.api_key_b64, doc["api_key_b64"] | "", sizeof(chatgpt_config.api_key_b64));
    strlcpy(chatgpt_config.default_model, doc["default_model"] | "", sizeof(chatgpt_config.default_model));

    JsonArray prompts = doc["prompts"];
    chatgpt_config.prompts.clear();
    chatgpt_config.prompt_count = 0;

    for (JsonVariant prompt_var : prompts) {
        if (chatgpt_config.prompts.size() >= MAX_CHATGPT_PROMPTS) break;

        JsonObject prompt = prompt_var.as<JsonObject>();
        ChatGPTPrompt p;

        p.id = prompt["id"] | (chatgpt_config.prompts.size() + 1);
        strlcpy(p.name, prompt["name"] | "", sizeof(p.name));
        strlcpy(p.prompt, prompt["prompt"] | "", sizeof(p.prompt));
        strlcpy(p.model, prompt["model"] | "", sizeof(p.model));

        JsonArray days = prompt["days"];
        for (int i = 0; i < 7; i++) {
            p.days[i] = days[i].as<int>() != 0;
        }

        String time_str = prompt["time"] | "08:00";
        sscanf(time_str.c_str(), "%hhu:%hhu", &p.hour, &p.minute);

        p.capcode = settings.default_capcode;
        p.frequency = settings.default_frequency;
        if (!page_stored_capcode(prompt["capcode"], &p.capcode)) {
            logMessagef("CHATGPT: Prompt '%s' has an invalid stored capcode, using the default", p.name);
        }
        if (!page_stored_frequency(prompt["frequency"], &p.frequency)) {
            logMessagef("CHATGPT: Prompt '%s' has an invalid stored frequency, using the default", p.name);
        }
        p.mail_drop = prompt["mail_drop"] | false;
        p.enabled = prompt["enabled"] | true;
        p.retry_count = 0;

        chatgpt_config.prompts.push_back(p);
        chatgpt_config.prompt_count = chatgpt_config.prompts.size();
    }

    logMessage("CHATGPT: Configuration loaded, " + String(chatgpt_config.prompts.size()) + " prompts, enabled: " + String(chatgpt_config.enabled ? "yes" : "no"));
    return true;
}

bool chatgpt_save_config() {
    FlashGuard fg;
    if (!fg.ok()) return false;

    JsonDocument doc;

    doc["enabled"] = chatgpt_config.enabled;
    doc["chatgpt_notify_failures"] = chatgpt_config.chatgpt_notify_failures;
    doc["api_key_b64"] = chatgpt_config.api_key_b64;
    doc["default_model"] = chatgpt_config.default_model;

    JsonArray prompts = doc["prompts"].to<JsonArray>();
    for (size_t i = 0; i < chatgpt_config.prompts.size(); i++) {
        ChatGPTPrompt& p = chatgpt_config.prompts[i];
        JsonObject prompt = prompts.add<JsonObject>();

        prompt["id"] = p.id;
        prompt["name"] = p.name;
        prompt["prompt"] = p.prompt;
        prompt["model"] = p.model;

        JsonArray days = prompt["days"].to<JsonArray>();
        for (int j = 0; j < 7; j++) {
            days.add(p.days[j] ? 1 : 0);
        }

        char time_str[6];
        sprintf(time_str, "%02d:%02d", p.hour, p.minute);
        prompt["time"] = time_str;

        prompt["capcode"] = p.capcode;
        prompt["frequency"] = p.frequency;
        prompt["mail_drop"] = p.mail_drop;
        prompt["enabled"] = p.enabled;
    }

    File file = SPIFFS.open("/chatgpt_settings.json", "w");
    if (!file) {
        logMessage("CHATGPT: Failed to open configuration file for writing");
        return false;
    }

    if (serializeJsonPretty(doc, file) == 0) {
        file.flush();
        file.close();
        logMessage("CHATGPT: Failed to write configuration file");
        return false;
    }

    file.flush();
    file.close();
    logMessage("CHATGPT: Configuration saved successfully");
    return true;
}

// Preserved verbatim; dead code in the original source (never called there either).
static bool chatgpt_validate_json(String json_content) {
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, json_content);

    if (error) {
        return false;
    }

    if (doc["enabled"].isNull() || doc["prompts"].isNull()) {
        return false;
    }

    JsonArray prompts = doc["prompts"];
    if (prompts.size() > 5) {
        return false;
    }

    for (JsonVariant prompt_var : prompts) {
        JsonObject prompt = prompt_var.as<JsonObject>();
        if (prompt["name"].isNull() || prompt["prompt"].isNull() ||
            prompt["days"].isNull() || prompt["time"].isNull()) {
            return false;
        }
    }

    return true;
}

// Preserved verbatim; dead code in the original source (never called there either).
static void chatgpt_create_default_config() {
    chatgpt_config.enabled = false;
    chatgpt_config.chatgpt_notify_failures = true;
    chatgpt_config.prompts.clear();
    chatgpt_config.prompt_count = 0;
    strncpy(chatgpt_config.api_key_b64, "", sizeof(chatgpt_config.api_key_b64) - 1);
    chatgpt_config.api_key_b64[sizeof(chatgpt_config.api_key_b64) - 1] = '\0';
    chatgpt_config.default_model[0] = '\0';
    logMessage("CHATGPT: Default configuration created");
}

// =============================================================================
// ACTIVITY LOG
// =============================================================================
static void chatgpt_log_activity(const char* prompt_name, const char* query, const char* response,
                                 bool query_success, bool transmission_success, uint64_t capcode, float frequency, int prompt_index, bool mail_drop,
                                 const char* model) {
    if (chatgpt_activity_count >= 10) {
        for (int i = 0; i < 9; i++) {
            chatgpt_activity_log[i] = chatgpt_activity_log[i + 1];
        }
        chatgpt_activity_count = 9;
    }

    ChatGPTActivity& activity = chatgpt_activity_log[chatgpt_activity_count];
    activity.timestamp = millis();
    strlcpy(activity.prompt_name, prompt_name, sizeof(activity.prompt_name));
    strlcpy(activity.query, query, sizeof(activity.query));
    strlcpy(activity.response, response, sizeof(activity.response));
    strlcpy(activity.model, model, sizeof(activity.model));
    activity.query_success = query_success;
    activity.transmission_success = transmission_success;
    activity.capcode = capcode;
    activity.frequency = frequency;
    activity.prompt_index = prompt_index;
    activity.mail_drop = mail_drop;

    time_t now = getLocalTimestamp();
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    strftime(activity.datetime, sizeof(activity.datetime), "%b %d %H:%M:%S", &timeinfo);

    chatgpt_activity_count++;
}

// =============================================================================
// EXECUTION
// =============================================================================
static String chatgpt_resolve_model(const String& override_model) {
    return override_model.length() > 0 ? override_model : String(chatgpt_config.default_model);
}

static String chatgpt_query_with_fallback(const String& text, const String& api_key, const String& override_model,
                                          const String& default_model, String& model, const String& label) {
    String response = chatgpt_query(CHATGPT_SYSTEM_PROMPT, text, api_key, model);

    if (response.length() == 0 && chatgpt_last_model_unavailable && override_model.length() > 0 &&
        default_model.length() > 0 && model != default_model) {
        logMessage("CHATGPT: Model '" + model + "' unavailable for '" + label + "', falling back to default model '" + default_model + "'");
        model = default_model;
        response = chatgpt_query(CHATGPT_SYSTEM_PROMPT, text, api_key, model);
    }

    return response;
}

static String chatgpt_fit_to_pager(const String& response, const String& api_key, const String& model) {
    String converted = convert_unicode_to_ascii(response);
    if (converted.length() <= MAX_FLEX_MESSAGE_LENGTH) {
        return converted;
    }

    logMessage("CHATGPT: Response " + String(converted.length()) + " chars exceeds " + String(MAX_FLEX_MESSAGE_LENGTH) + ", condensing with model '" + model + "'");
    String condensed = convert_unicode_to_ascii(chatgpt_query(CHATGPT_CONDENSE_PROMPT, response, api_key, model));

    if (condensed.length() > 0 && condensed.length() <= MAX_FLEX_MESSAGE_LENGTH) {
        logMessage("CHATGPT: Response condensed to " + String(condensed.length()) + " chars");
        return condensed;
    }

    logMessage("CHATGPT: Condensing " + String(condensed.length() > 0 ? "returned " + String(condensed.length()) + " chars" : String("failed")) + ", truncating original response");
    return truncate_message_with_ellipsis(converted);
}

static ChatGPTQueryResult chatgpt_run_query(const String& text, const String& api_key, const String& override_model,
                                            const String& default_model, const String& model, const String& label) {
    ChatGPTQueryResult result;
    result.model = model;
    if (!service_worker_tls_allowed(result.error)) {
        logMessage("CHATGPT: Query for '" + label + "' not started - " + result.error);
        result.not_started = true;
        return result;
    }
    String response = chatgpt_query_with_fallback(text, api_key, override_model, default_model, result.model, label);
    result.http_code = chatgpt_last_http_code;
    result.model_unavailable = chatgpt_last_model_unavailable;
    if (response.length() > 0) {
        result.response = chatgpt_fit_to_pager(response, api_key, result.model);
    }
    return result;
}

static String chatgpt_describe_query_error(const ChatGPTQueryResult& result) {
    if (result.error.length() > 0) {
        return result.error;
    }
    if (result.model_unavailable) {
        return "Model " + result.model + " unavailable";
    }
    if (result.http_code == 200) {
        return "Model returned an empty or unreadable response";
    }
    if (result.http_code == 0) {
        return "No WiFi connection or could not reach api.openai.com";
    }
    if (result.http_code < 0) {
        return "Connection error: " + HTTPClient::errorToString(result.http_code);
    }
    return "OpenAI returned HTTP " + String(result.http_code);
}

static ChatGPTPrompt* chatgpt_find_prompt(uint8_t prompt_id, const String& prompt_name, int& prompt_index) {
    for (size_t i = 0; i < chatgpt_config.prompts.size(); i++) {
        if (chatgpt_config.prompts[i].id == prompt_id && prompt_name == chatgpt_config.prompts[i].name) {
            prompt_index = i + 1;
            return &chatgpt_config.prompts[i];
        }
    }
    return nullptr;
}

static bool chatgpt_prompt_in_flight(uint8_t prompt_id) {
    return std::find(chatgpt_in_flight_ids.begin(), chatgpt_in_flight_ids.end(), prompt_id) != chatgpt_in_flight_ids.end();
}

static void chatgpt_clear_in_flight(uint8_t prompt_id) {
    chatgpt_in_flight_ids.erase(std::remove(chatgpt_in_flight_ids.begin(), chatgpt_in_flight_ids.end(), prompt_id),
                                chatgpt_in_flight_ids.end());
}

static void chatgpt_finalize_prompt(ChatGPTPrompt& prompt, int prompt_index, const ChatGPTQueryResult& result) {
    String model = result.model;
    String response = result.response;
    bool query_success = response.length() > 0;

    if (result.not_started && prompt.postponed_since == 0) {
        prompt.postponed_since = millis();
    }
    if (result.not_started && (unsigned long)(millis() - prompt.postponed_since) < CHATGPT_POSTPONE_MAX_MS) {
        prompt.next_retry_time = millis() + CHATGPT_POSTPONE_MS;
        logMessage("CHATGPT: Prompt '" + String(prompt.name) + "' postponed - not counted as an attempt");
        return;
    }

    if (!query_success && result.model_unavailable) {
        logMessage("CHATGPT: Model '" + model + "' unavailable, skipping retries for '" + String(prompt.name) + "'");
        String reason = "Model unavailable: " + model;
        chatgpt_log_activity(prompt.name, prompt.prompt, reason.c_str(), false, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());

        if (chatgpt_config.chatgpt_notify_failures) {
            String failure_msg = "ChatGPT Failed: " + String(prompt.name) + " - Model " + model + " unavailable";
            if (queue_add_message(prompt.capcode, prompt.frequency, settings.default_txpower, prompt.mail_drop, failure_msg.c_str())) {
                logMessage("CHATGPT: Failure notification sent for '" + String(prompt.name) + "'");
            }
        }

        prompt.clear_retry();
        return;
    }

    if (!query_success) {
        prompt.retry_count++;
        logMessage("CHATGPT: Query failed, HTTP code: " + String(result.http_code) + ", attempt " + String(prompt.retry_count) + "/3");

        if (prompt.retry_count >= 3) {
            logMessage("CHATGPT: All 3 attempts failed for '" + String(prompt.name) + "'");
            chatgpt_log_activity(prompt.name, prompt.prompt, "Failed after 3 attempts", false, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());

            if (chatgpt_config.chatgpt_notify_failures) {
                String failure_msg = "ChatGPT Failed: " + String(prompt.name) + " - All 3 attempts failed";
                bool failure_queued = queue_add_message(prompt.capcode, prompt.frequency, settings.default_txpower, prompt.mail_drop, failure_msg.c_str());
                if (failure_queued) {
                    logMessage("CHATGPT: Failure notification sent for '" + String(prompt.name) + "'");
                }
            }

            prompt.clear_retry();
            return;
        } else {
            prompt.next_retry_time = millis() + 60000;
            logMessage("CHATGPT: Will retry in 1 minute at " + String(prompt.next_retry_time));
            chatgpt_log_activity(prompt.name, prompt.prompt, "Query failed", false, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());
            return;
        }
    }

    bool queued = queue_add_message(prompt.capcode, prompt.frequency, settings.default_txpower, prompt.mail_drop, response.c_str());

    if (queued) {
        logMessage("CHATGPT: Response queued for transmission to " + String(prompt.capcode));
        chatgpt_log_activity(prompt.name, prompt.prompt, response.c_str(), true, true, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());
        prompt.clear_retry();
        return;
    } else {
        prompt.retry_count++;
        logMessage("CHATGPT: Failed to queue response, attempt " + String(prompt.retry_count) + "/3");

        if (prompt.retry_count >= 3) {
            logMessage("CHATGPT: All 3 queue attempts failed for '" + String(prompt.name) + "'");
            chatgpt_log_activity(prompt.name, prompt.prompt, "Queue failed after 3 attempts", true, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());

            if (chatgpt_config.chatgpt_notify_failures) {
                String failure_msg = "ChatGPT Failed: " + String(prompt.name) + " - Queue full after 3 attempts";
                queue_add_message(prompt.capcode, prompt.frequency, settings.default_txpower, prompt.mail_drop, failure_msg.c_str());
            }

            prompt.clear_retry();
            return;
        } else {
            prompt.next_retry_time = millis() + 60000;
            logMessage("CHATGPT: Will retry queue in 1 minute at " + String(prompt.next_retry_time));
            chatgpt_log_activity(prompt.name, prompt.prompt, response.c_str(), true, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());
            return;
        }
    }
}

static void chatgpt_dispatch_prompt(ChatGPTPrompt& prompt, int prompt_index) {
    if (!chatgpt_config.enabled || !prompt.enabled) {
        return;
    }

    String model = chatgpt_resolve_model(String(prompt.model));

    String api_key = chatgpt_decode_api_key(String(chatgpt_config.api_key_b64));
    if (api_key.length() == 0) {
        logMessage("CHATGPT: Cannot execute prompt - no API key configured");
        chatgpt_log_activity(prompt.name, prompt.prompt, "No API key", false, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, model.c_str());
        return;
    }

    if (model.length() == 0) {
        logMessage("CHATGPT: Cannot execute prompt '" + String(prompt.name) + "' - no default model selected and no model override set");
        chatgpt_log_activity(prompt.name, prompt.prompt, "No model configured", false, false, prompt.capcode, prompt.frequency, prompt_index, prompt.mail_drop, "");
        return;
    }

    logMessage("CHATGPT: Executing prompt '" + String(prompt.name) + "' with model '" + model + "' (attempt " + String(prompt.retry_count + 1) + "/3)");

    uint8_t prompt_id = prompt.id;
    String prompt_name = prompt.name;
    String text = prompt.prompt;
    String override_model = prompt.model;
    String default_model = chatgpt_config.default_model;
    auto result = std::make_shared<ChatGPTQueryResult>();

    chatgpt_in_flight_ids.push_back(prompt_id);
    bool queued = service_worker_submit("ChatGPT prompt",
        [text, api_key, override_model, default_model, model, prompt_name, result]() {
            *result = chatgpt_run_query(text, api_key, override_model, default_model, model, prompt_name);
        },
        [prompt_id, prompt_name, result]() {
            chatgpt_clear_in_flight(prompt_id);
            int index = 0;
            ChatGPTPrompt* target = chatgpt_find_prompt(prompt_id, prompt_name, index);
            if (!target) {
                logMessage("CHATGPT: Result for '" + prompt_name + "' discarded - prompt was changed or removed");
                return;
            }
            chatgpt_finalize_prompt(*target, index, *result);
        });

    if (!queued) {
        chatgpt_clear_in_flight(prompt_id);
        ChatGPTQueryResult failed;
        failed.model = model;
        chatgpt_finalize_prompt(prompt, prompt_index, failed);
    }
}

static String chatgpt_query(const char* system_prompt, const String& prompt, const String& api_key, const String& model) {
    chatgpt_last_model_unavailable = false;
    chatgpt_last_http_code = 0;

    if (WiFi.status() != WL_CONNECTED) {
        logMessage("CHATGPT: No WiFi connection for API query");
        return "";
    }

    HTTPClient http;
    WiFiClientSecure client;
    tls_configure_client(client);

    logMessage("CHATGPT: WiFi status: " + String(WiFi.status()) + ", RSSI: " + String(WiFi.RSSI()) + " dBm");
    logMessage("CHATGPT: Free heap: " + String(ESP.getFreeHeap()) + " bytes");

    bool connected = http.begin(client, "https://api.openai.com/v1/chat/completions");
    if (!connected) {
        logMessage("CHATGPT: Failed to connect to OpenAI API endpoint");
        http.end();
        return "";
    }

    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", "Bearer " + api_key);
    http.setTimeout(30000);

    JsonDocument request;
    request["model"] = model;
    JsonArray messages = request["messages"].to<JsonArray>();
    JsonObject system_message = messages.add<JsonObject>();
    system_message["role"] = "system";
    system_message["content"] = system_prompt;
    JsonObject user_message = messages.add<JsonObject>();
    user_message["role"] = "user";
    user_message["content"] = prompt;

    String json_request;
    serializeJson(request, json_request);

    logMessage("CHATGPT: Sending query to OpenAI API");
    logMessage("CHATGPT: Query payload: " + json_request);
    int httpCode = http.POST(json_request);
    chatgpt_last_http_code = httpCode;

    String response = "";
    if (httpCode == 200) {
        String payload = http.getString();

        JsonDocument filter;
        filter["model"] = true;
        filter["choices"][0]["message"]["content"] = true;
        filter["usage"]["total_tokens"] = true;
        filter["usage"]["completion_tokens"] = true;

        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, payload, DeserializationOption::Filter(filter));

        if (!error) {
            if (doc["choices"].size() > 0) {
                response = String(doc["choices"][0]["message"]["content"] | "");
                response.trim();

                String token_info = "";
                if (doc["usage"]["total_tokens"]) {
                    int total_tokens = doc["usage"]["total_tokens"];
                    int completion_tokens = doc["usage"]["completion_tokens"];
                    token_info = ", " + String(completion_tokens) + "/" + String(total_tokens) + " tokens";
                }

                String responding_model = doc["model"] | model.c_str();
                logMessage("CHATGPT: Received response from " + responding_model + " (" + String(response.length()) + " chars" + token_info + "): " + response);
            } else {
                logMessage("CHATGPT: API response contains no choices");
            }
        } else {
            logMessage("CHATGPT: Failed to parse API response JSON");
            String payload_preview = payload.length() > 200 ? payload.substring(0, 200) + "..." : payload;
            logMessage("CHATGPT: JSON payload preview: " + payload_preview);
        }
    } else {
        logMessage("CHATGPT: API request failed with HTTP code " + String(httpCode));
        if (httpCode == -1) {
            logMessage("CHATGPT: HTTP -1 indicates: connection failed, DNS lookup failed, or SSL handshake failed");
            logMessage("CHATGPT: WiFi status: " + String(WiFi.status()) + ", connected: " + String(WiFi.isConnected()));
        } else if (httpCode > 0) {
            String error_response = http.getString();
            String error_preview = error_response.length() > 200 ? error_response.substring(0, 200) + "..." : error_response;
            logMessage("CHATGPT: Error response: " + error_preview);

            JsonDocument error_filter;
            error_filter["error"]["code"] = true;
            JsonDocument error_doc;
            deserializeJson(error_doc, error_response, DeserializationOption::Filter(error_filter));
            String error_code = error_doc["error"]["code"] | "";
            chatgpt_last_model_unavailable = (httpCode == 404 || error_code == "model_not_found");
        } else {
            logMessage("CHATGPT: Negative HTTP code indicates internal HTTPClient error");
        }
    }

    http.end();
    return response;
}

// =============================================================================
// MODEL LIST (GET /v1/models)
// =============================================================================
class ChatGPTStreamReader {
public:
    ChatGPTStreamReader(Client& client, unsigned long timeout_ms) : client_(client), timeout_ms_(timeout_ms) {}

    int read() {
        unsigned long start = millis();
        while (client_.available() <= 0) {
            if (!client_.connected() || millis() - start >= timeout_ms_) {
                return -1;
            }
            delay(1);
        }
        int c = client_.read();
        if (c >= 0) {
            bytes_read_++;
        }
        return c;
    }

    size_t readBytes(char* buffer, size_t length) {
        size_t count = 0;
        while (count < length) {
            int c = read();
            if (c < 0) {
                break;
            }
            buffer[count++] = static_cast<char>(c);
        }
        return count;
    }

    size_t bytes_read() const {
        return bytes_read_;
    }

private:
    Client& client_;
    unsigned long timeout_ms_;
    size_t bytes_read_ = 0;
};

static bool chatgpt_is_dated_snapshot(const String& id) {
    if (id.length() < 11) {
        return false;
    }
    const char* tail = id.c_str() + id.length() - 11;
    for (int i = 0; i < 11; i++) {
        bool separator = (i == 0 || i == 5 || i == 8);
        if (separator ? tail[i] != '-' : !isDigit(tail[i])) {
            return false;
        }
    }
    return true;
}

static bool chatgpt_is_base_version(const String& id) {
    if (!id.startsWith("gpt-") || id.length() == 4) {
        return false;
    }
    bool seen_dot = false;
    for (size_t i = 4; i < id.length(); i++) {
        char c = id[i];
        if (c == '.' && !seen_dot && i > 4 && i + 1 < id.length()) {
            seen_dot = true;
        } else if (!isDigit(c)) {
            return false;
        }
    }
    return true;
}

static bool chatgpt_is_chat_model(const String& id) {
    if (chatgpt_is_dated_snapshot(id)) {
        return false;
    }

    static const char* const excluded_markers[] = {
        "audio", "realtime", "tts", "transcribe", "image", "embedding", "instruct", "search", "moderation",
        "codex", "latest"
    };
    for (const char* marker : excluded_markers) {
        if (id.indexOf(marker) >= 0) {
            return false;
        }
    }

    return id.startsWith("gpt-6") || id == "gpt-5.5-pro" || chatgpt_is_base_version(id);
}

static bool chatgpt_fetch_models(const String& api_key, std::vector<String>& models, String& error) {
    if (!service_worker_tls_allowed(error)) {
        logMessage("CHATGPT: Model list not started - " + error);
        return false;
    }

    HTTPClient http;
    WiFiClientSecure client;
    tls_configure_client(client);
    http.useHTTP10(true);

    if (!http.begin(client, "https://api.openai.com/v1/models")) {
        error = "Could not open connection to api.openai.com";
        logMessage("CHATGPT: Model list failed - " + error);
        http.end();
        return false;
    }

    http.addHeader("Authorization", "Bearer " + api_key);
    http.setTimeout(15000);

    int httpCode = http.GET();
    if (httpCode != 200) {
        if (httpCode < 0) {
            error = "Connection error: " + HTTPClient::errorToString(httpCode);
        } else if (httpCode == 401) {
            error = "OpenAI rejected the API key (HTTP 401)";
        } else if (httpCode == 429) {
            error = "OpenAI rate limit or quota exceeded (HTTP 429)";
        } else {
            error = "OpenAI returned HTTP " + String(httpCode);
        }
        logMessage("CHATGPT: Model list failed - " + error);
        http.end();
        return false;
    }

    int content_length = http.getSize();

    JsonDocument filter;
    filter["data"][0]["id"] = true;
    filter["data"][0]["created"] = true;

    JsonDocument doc;
    ChatGPTStreamReader reader(http.getStream(), 15000);
    DeserializationError parse_error = deserializeJson(doc, reader, DeserializationOption::Filter(filter));
    http.end();

    logMessage("CHATGPT: Model list response " + String(reader.bytes_read()) + " of " + String(content_length) +
               " bytes read, largest free 8-bit block " + String(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)) + " bytes");

    if (parse_error == DeserializationError::IncompleteInput) {
        error = "Model list download stopped after " + String(reader.bytes_read()) + " of " + String(content_length) + " bytes (connection closed or timed out)";
        logMessage("CHATGPT: Model list failed - " + error);
        return false;
    }
    if (parse_error) {
        error = "Could not parse model list (" + String(parse_error.c_str()) + ")";
        logMessage("CHATGPT: Model list failed - " + error);
        return false;
    }

    JsonArray data = doc["data"].as<JsonArray>();
    std::vector<std::pair<uint32_t, String>> chat_models;
    for (JsonObject entry : data) {
        String id = entry["id"] | "";
        if (chatgpt_is_chat_model(id)) {
            chat_models.emplace_back(entry["created"].as<uint32_t>(), id);
        }
    }

    std::sort(chat_models.begin(), chat_models.end(),
              [](const std::pair<uint32_t, String>& a, const std::pair<uint32_t, String>& b) { return a.first > b.first; });

    models.clear();
    for (const auto& entry : chat_models) {
        models.push_back(entry.second);
    }

    logMessage("CHATGPT: Model list loaded, " + String(models.size()) + " chat models of " + String(data.size()) + " available");
    return true;
}

bool chatgpt_request_models(bool refresh, String& error) {
    if (chatgpt_models.state == ChatGPTJobState::Running) {
        return true;
    }
    if (!refresh && chatgpt_models.state == ChatGPTJobState::Passed) {
        return true;
    }

    String api_key = chatgpt_decode_api_key(String(chatgpt_config.api_key_b64));
    if (api_key.length() == 0) {
        error = "No API key configured";
        logMessage("CHATGPT: Model list failed - " + error);
        return false;
    }

    if (WiFi.status() != WL_CONNECTED) {
        error = "No WiFi connection (model list needs WiFi transport)";
        logMessage("CHATGPT: Model list failed - " + error);
        return false;
    }

    auto fetch = std::make_shared<ChatGPTModelsFetch>();
    chatgpt_models.state = ChatGPTJobState::Running;
    chatgpt_models.error = "";

    if (!service_worker_submit("ChatGPT models",
            [api_key, fetch]() { fetch->ok = chatgpt_fetch_models(api_key, fetch->models, fetch->error); },
            [fetch]() {
                if (fetch->ok) {
                    chatgpt_models.models = std::move(fetch->models);
                    chatgpt_models.state = ChatGPTJobState::Passed;
                } else {
                    chatgpt_models.error = fetch->error;
                    chatgpt_models.state = ChatGPTJobState::Failed;
                }
            })) {
        chatgpt_models.state = ChatGPTJobState::Failed;
        chatgpt_models.error = "Service worker busy, try again";
        error = chatgpt_models.error;
        return false;
    }

    return true;
}

const ChatGPTModelsStatus& chatgpt_models_status() {
    return chatgpt_models;
}

// =============================================================================
// SCHEDULING
// =============================================================================
static bool chatgpt_is_time_to_execute(ChatGPTPrompt& prompt) {
    if (!system_time_initialized || !chatgpt_config.enabled || !prompt.enabled) {
        return false;
    }

    if (prompt.next_retry_time > 0) {
        long overdue = (long)(millis() - prompt.next_retry_time);
        if (overdue < 0) {
            return false;
        }
        if ((unsigned long)overdue > CHATGPT_RETRY_STALE_MS) {
            logMessage("CHATGPT: Retry for '" + String(prompt.name) + "' dropped - overdue by " +
                       String((unsigned long)overdue / 1000UL) + "s (service was paused)");
            prompt.clear_retry();
            return false;
        }
        return true;
    }

    if (prompt.retry_count > 0) {
        return false;
    }

    time_t local_time = getLocalTimestamp();
    struct tm* timeinfo = localtime(&local_time);

    int current_day = timeinfo->tm_wday;

    if (!prompt.days[current_day]) {
        return false;
    }

    int current_hour = timeinfo->tm_hour;
    int current_minute = timeinfo->tm_min;

    return (current_hour == prompt.hour && current_minute == prompt.minute);
}

String chatgpt_format_next_execution(ChatGPTPrompt& prompt) {
    if (!prompt.enabled) {
        return "Disabled";
    }

    if (!system_time_initialized) {
        return "Time not synchronized";
    }

    time_t local_time = getLocalTimestamp();
    struct tm* timeinfo = localtime(&local_time);

    int current_day = timeinfo->tm_wday;

    if (prompt.days[current_day]) {
        int current_hour = timeinfo->tm_hour;
        int current_minute = timeinfo->tm_min;
        int current_time_mins = current_hour * 60 + current_minute;
        int prompt_time_mins = prompt.hour * 60 + prompt.minute;

        if (prompt_time_mins > current_time_mins) {
            char time_str[6];
            sprintf(time_str, "%02d:%02d", prompt.hour, prompt.minute);
            return "Today " + String(time_str);
        }
    }

    String days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    for (int i = 1; i <= 7; i++) {
        int check_day = (current_day + i) % 7;
        if (prompt.days[check_day]) {
            char time_str[6];
            sprintf(time_str, "%02d:%02d", prompt.hour, prompt.minute);
            return days[check_day] + " " + String(time_str);
        }
    }

    return "Never";
}

void chatgpt_check_schedules() {
    if (!chatgpt_config.enabled || chatgpt_config.prompts.size() == 0) {
        return;
    }

    for (size_t i = 0; i < chatgpt_config.prompts.size(); i++) {
        ChatGPTPrompt& prompt = chatgpt_config.prompts[i];
        if (!chatgpt_prompt_in_flight(prompt.id) && chatgpt_is_time_to_execute(prompt)) {
            logMessage("CHATGPT: Scheduled execution triggered for '" + String(prompt.name) + "'");
            chatgpt_dispatch_prompt(prompt, i + 1);
        }
    }
}

// =============================================================================
// MANUAL TEST (POST /chatgpt/test_prompt)
// =============================================================================
static void chatgpt_apply_test_result(uint64_t capcode, float frequency, bool mail_drop, const ChatGPTQueryResult& result) {
    chatgpt_test.model = result.model;

    if (result.response.length() == 0) {
        chatgpt_test.error = chatgpt_describe_query_error(result);
        chatgpt_test.state = ChatGPTJobState::Failed;
        logMessage("CHATGPT: Test prompt failed - " + chatgpt_test.error);
        return;
    }

    if (!queue_add_message(capcode, frequency, settings.default_txpower, mail_drop, result.response.c_str())) {
        chatgpt_test.error = "Transmission queue is full";
        chatgpt_test.state = ChatGPTJobState::Failed;
        logMessage("CHATGPT: Test prompt failed - " + chatgpt_test.error);
        return;
    }

    chatgpt_test.response = result.response;
    chatgpt_test.state = ChatGPTJobState::Passed;
    logMessage("CHATGPT: Test prompt response queued for transmission to " + String(capcode));
}

bool chatgpt_start_test(const String& prompt_text, const String& override_model, uint64_t capcode, float frequency,
                        bool mail_drop, String& error) {
    if (chatgpt_test.state == ChatGPTJobState::Running) {
        error = "A test is already running";
        return false;
    }

    String api_key = chatgpt_decode_api_key(String(chatgpt_config.api_key_b64));
    if (api_key.length() == 0) {
        error = "No API key configured";
        return false;
    }

    String model = chatgpt_resolve_model(override_model);
    if (model.length() == 0) {
        error = "No default model selected and no model set for this prompt";
        return false;
    }

    chatgpt_test = ChatGPTTestStatus();
    chatgpt_test.state = ChatGPTJobState::Running;
    chatgpt_test.model = model;
    chatgpt_test.capcode = capcode;

    logMessage("CHATGPT: Testing prompt with model '" + model + "'");

    String default_model = chatgpt_config.default_model;
    auto result = std::make_shared<ChatGPTQueryResult>();

    if (!service_worker_submit("ChatGPT test",
            [prompt_text, api_key, override_model, default_model, model, result]() {
                *result = chatgpt_run_query(prompt_text, api_key, override_model, default_model, model, "test prompt");
            },
            [capcode, frequency, mail_drop, result]() { chatgpt_apply_test_result(capcode, frequency, mail_drop, *result); })) {
        chatgpt_test.state = ChatGPTJobState::Failed;
        chatgpt_test.error = "Service worker busy, try again";
        error = chatgpt_test.error;
        return false;
    }

    return true;
}

const ChatGPTTestStatus& chatgpt_test_status() {
    return chatgpt_test;
}

#endif // ENABLE_CHATGPT
