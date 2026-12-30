/*
 * FLEX Paging Message Transmitter - ESP32 FSK Transceiver
 * ChatGPT Module - scheduled prompt execution via OpenAI API
 */

#ifndef CHATGPT_H
#define CHATGPT_H

#include <Arduino.h>
#include "../core/config.h"

#ifdef ENABLE_CHATGPT

#include <vector>

// =============================================================================
// STRUCTS
// =============================================================================
struct ChatGPTPrompt {
    uint8_t id;
    char name[32];
    char prompt[251];
    char model[CHATGPT_MODEL_MAX_LEN];
    bool days[7];
    uint8_t hour;
    uint8_t minute;
    uint64_t capcode;
    float frequency;
    bool mail_drop;
    bool enabled;
    uint8_t retry_count = 0;
    unsigned long next_retry_time = 0;
    unsigned long postponed_since = 0;

    void clear_retry() {
        retry_count = 0;
        next_retry_time = 0;
        postponed_since = 0;
    }
};

struct ChatGPTConfig {
    bool enabled;
    char api_key_b64[300];
    char default_model[CHATGPT_MODEL_MAX_LEN];
    bool chatgpt_notify_failures;
    std::vector<ChatGPTPrompt> prompts;
    uint8_t prompt_count;
};

enum class ChatGPTJobState : uint8_t {
    Idle,
    Running,
    Passed,
    Failed
};

struct ChatGPTTestStatus {
    ChatGPTJobState state = ChatGPTJobState::Idle;
    String model;
    String response;
    String error;
    uint64_t capcode = 0;
};

struct ChatGPTModelsStatus {
    ChatGPTJobState state = ChatGPTJobState::Idle;
    std::vector<String> models;
    String error;
};

struct ChatGPTActivity {
    unsigned long timestamp;
    char prompt_name[51];
    char query[101];
    char response[101];
    char model[CHATGPT_MODEL_MAX_LEN];
    char datetime[20];
    bool query_success;
    bool transmission_success;
    uint64_t capcode;
    float frequency;
    int prompt_index;
    bool mail_drop;
};

// =============================================================================
// GLOBALS
// =============================================================================
extern ChatGPTConfig chatgpt_config;
extern ChatGPTActivity chatgpt_activity_log[10];
extern int chatgpt_activity_count;
extern unsigned long last_chatgpt_check;

// =============================================================================
// FUNCTIONS (implemented in Batch 4)
// =============================================================================
bool chatgpt_load_config();
bool chatgpt_save_config();
void chatgpt_check_schedules();
String sanitize_chatgpt_prompt(String input);
String chatgpt_encode_api_key(String api_key);
String chatgpt_decode_api_key(String encoded_key);
bool chatgpt_validate_api_key(String api_key);
String chatgpt_format_next_execution(ChatGPTPrompt& prompt);
bool chatgpt_validate_model_name(const String& model);
bool chatgpt_request_models(bool refresh, String& error);
const ChatGPTModelsStatus& chatgpt_models_status();
bool chatgpt_start_test(const String& prompt_text, const String& override_model, uint64_t capcode, float frequency,
                        bool mail_drop, String& error);
const ChatGPTTestStatus& chatgpt_test_status();

#endif // ENABLE_CHATGPT

#endif // CHATGPT_H
