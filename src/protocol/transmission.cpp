#include "../protocol/transmission.h"

#include "../core/config.h"
#include "../../include/boards/boards.h"
#include "../core/logging.h"
#include "../core/storage.h"
#include "../core/hardware.h"
#include "../core/display.h"
#include "../core/tx_lock.h"
#include "../protocol/flex_protocol.h"
#include "../protocol/delivery_arduino.h"

static_assert(ACK_QUEUE_SIZE >= MAX_QUEUE_SIZE, "every queued message needs a slot for its delivery ack");

volatile device_state_t device_state = STATE_IDLE;
device_state_t previous_state = STATE_IDLE;
unsigned long state_timeout = 0;

QueuedMessage message_queue[MAX_QUEUE_SIZE];
volatile int queue_head = 0;
volatile int queue_tail = 0;
volatile int queue_count = 0;
portMUX_TYPE queue_mux = portMUX_INITIALIZER_UNLOCKED;

SX1276 radio = new Module(LORA_CS_PIN, LORA_IRQ_PIN, LORA_RST_PIN, LORA_GPIO_PIN);
float tx_power = 0;
volatile bool tx_power_change_pending = false;
volatile float tx_power_pending = 0;
int8_t current_tx_power = 0;
float current_tx_frequency = 0;
uint64_t current_tx_capcode = 0;

uint8_t tx_data_buffer[2048] = {0};
int current_tx_total_length = 0;
int current_tx_remaining_length = 0;
volatile bool fifo_empty = false;
int16_t radio_start_transmit_status = RADIOLIB_ERR_NONE;

uint8_t raw_tx_buffer[2048] = {0};
volatile bool raw_tx_pending = false;
volatile int raw_tx_length = 0;

TaskHandle_t tx_task_handle = NULL;
volatile unsigned long core0_last_heartbeat = 0;
volatile bool display_update_requested = false;

// =============================================================================
// DEVICE STATE MACHINE
// =============================================================================
const char* state_to_string(device_state_t state) {
    switch(state) {
        case STATE_IDLE: return "IDLE";
        case STATE_WAITING_FOR_DATA: return "WAITING_FOR_DATA";
        case STATE_WAITING_FOR_MSG: return "WAITING_FOR_MSG";
        case STATE_TRANSMITTING: return "TRANSMITTING";
        case STATE_ERROR: return "ERROR";
        case STATE_WIFI_CONNECTING: return "WIFI_CONNECTING";
        case STATE_WIFI_AP_MODE: return "WIFI_AP_MODE";
        case STATE_IMAP_PROCESSING: return "IMAP_PROCESSING";
        case STATE_NTP_SYNC: return "NTP_SYNC";
        case STATE_MQTT_CONNECTING: return "MQTT_CONNECTING";
        case STATE_GSM_INITIALIZING: return "GSM_INITIALIZING";
        case STATE_GSM_CONNECTING: return "GSM_CONNECTING";
        case STATE_GSM_REGISTERING: return "GSM_REGISTERING";
        default: return "UNKNOWN";
    }
}

void change_device_state(device_state_t new_state) {
    if (!is_valid_state_transition(device_state, new_state)) {
        logMessagef("STATE: Invalid transition %s -> %s", state_to_string(device_state), state_to_string(new_state));
        return;
    }

    previous_state = device_state;
    device_state = new_state;
    logMessagef("STATE: %s -> %s", state_to_string(previous_state), state_to_string(new_state));

    if (new_state != STATE_IDLE &&
        new_state != STATE_NTP_SYNC &&
        new_state != STATE_IMAP_PROCESSING) {
        reset_oled_timeout();
    }

    display_status();
}

bool is_valid_state_transition(device_state_t from, device_state_t to) {
    switch(from) {
        case STATE_IDLE:
            return true;
        case STATE_TRANSMITTING:
            return (to == STATE_IDLE || to == STATE_ERROR);
        case STATE_WAITING_FOR_DATA:
        case STATE_WAITING_FOR_MSG:
            return (to == STATE_TRANSMITTING || to == STATE_IDLE || to == STATE_ERROR);
        case STATE_ERROR:
            return (to == STATE_IDLE);
        default:
            return true;
    }
}

// =============================================================================
// MESSAGE QUEUE
// =============================================================================
bool queue_is_empty() {
    return queue_count == 0;
}

bool queue_is_full() {
    return queue_count >= MAX_QUEUE_SIZE;
}

bool queue_add_message(uint64_t capcode, float frequency, int power, bool mail_drop, const char* message,
                       const char* message_id) {

    if (!validate_flex_capcode(capcode)) {
        logMessagef("QUEUE: Rejected message - invalid capcode %llu", capcode);
        return false;
    }

    portENTER_CRITICAL(&queue_mux);

    if (queue_count >= MAX_QUEUE_SIZE) {
        portEXIT_CRITICAL(&queue_mux);
        return false;
    }

    QueuedMessage* msg = &message_queue[queue_tail];
    msg->capcode = capcode;
    msg->frequency = frequency;
    msg->power = power;
    msg->mail_drop = mail_drop;

    String converted_message = convert_unicode_to_ascii(String(message));
    converted_message = truncate_message_with_ellipsis(converted_message);
    strncpy(msg->message, converted_message.c_str(), MAX_FLEX_MESSAGE_LENGTH);
    msg->message[MAX_FLEX_MESSAGE_LENGTH] = '\0';
    strncpy(msg->message_id, message_id != nullptr ? message_id : "", DELIVERY_ID_MAX_LEN);
    msg->message_id[DELIVERY_ID_MAX_LEN] = '\0';

    queue_tail = (queue_tail + 1) % MAX_QUEUE_SIZE;
    queue_count = queue_count + 1;

    portEXIT_CRITICAL(&queue_mux);

    if (tx_task_handle != NULL) {
        xTaskNotifyGive(tx_task_handle);
    }

    return true;
}

struct QueuedMessage* queue_get_next_message() {
    portENTER_CRITICAL(&queue_mux);
    if (queue_count == 0) {
        portEXIT_CRITICAL(&queue_mux);
        return nullptr;
    }
    QueuedMessage* msg = &message_queue[queue_head];
    portEXIT_CRITICAL(&queue_mux);
    return msg;
}

void queue_remove_message() {
    portENTER_CRITICAL(&queue_mux);
    if (queue_count > 0) {
        queue_head = (queue_head + 1) % MAX_QUEUE_SIZE;
        queue_count = queue_count - 1;
    }
    portEXIT_CRITICAL(&queue_mux);
}

bool queue_add_raw_buffer(int length) {
    if (length <= 0 || length > (int)sizeof(raw_tx_buffer)) {
        return false;
    }
    if (raw_tx_pending) {
        return false;
    }

    raw_tx_length  = length;
    raw_tx_pending = true;

    if (tx_task_handle != NULL) {
        xTaskNotifyGive(tx_task_handle);
    }

    return true;
}

// =============================================================================
// CORE 0 TX TASK
// =============================================================================
#if defined(ESP8266) || defined(ESP32)
  IRAM_ATTR
#endif
void on_interrupt_fifo_has_space() {
    fifo_empty = true;
}

static void apply_pending_tx_power() {
    if (!tx_power_change_pending) {
        return;
    }

    tx_power_change_pending = false;
    float pending = tx_power_pending;

    int state = radio.setOutputPower(pending);
    if (state == RADIOLIB_ERR_NONE) {
        tx_power = pending;
    } else {
        logMessagef("TX: Deferred power change to %.1f dBm failed (status=%d)", pending, state);
    }
}

static TxOutcome transmit_current_buffer(int total_length) {
    current_tx_total_length = total_length;

    LED_ON();
    display_update_requested = true;

    flash_guard_take(FLASH_GUARD_WAIT_FOREVER);

    device_state = STATE_TRANSMITTING;

    rfamp_enable();

    current_tx_total_length = prepend_emr_if_needed(current_tx_total_length);

    bool long_packet = current_tx_total_length > RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK;

    fifo_empty = long_packet;
    current_tx_remaining_length = long_packet ? current_tx_total_length : 0;
    radio_start_transmit_status = radio.startTransmit(tx_data_buffer, current_tx_total_length);

    bool refill_timed_out = false;
    bool drain_timed_out  = false;

    if (radio_start_transmit_status == RADIOLIB_ERR_NONE) {
        if (long_packet) {
            unsigned long refill_limit = TX_DRAIN_TIMEOUT_MS(current_tx_total_length);
            unsigned long refill_start = millis();
            bool transmission_complete = false;
            while (!transmission_complete) {
                if (fifo_empty && current_tx_remaining_length > 0) {
                    fifo_empty = false;
                    transmission_complete = radio.fifoAdd(tx_data_buffer, current_tx_total_length, &current_tx_remaining_length);
                }
                if ((unsigned long)(millis() - refill_start) >= refill_limit) {
                    refill_timed_out = true;
                    break;
                }
                delay(1);
            }
        }

        int pending_bytes = long_packet ? TX_SHIFT_REGISTER_BYTES
                                        : current_tx_total_length + TX_SHIFT_REGISTER_BYTES;
        unsigned long drain_limit = TX_DRAIN_TIMEOUT_MS(pending_bytes);
        unsigned long drain_start = millis();
        while (!(radio.getIRQFlags() & (RADIOLIB_SX127X_FLAG_FIFO_EMPTY << 8))) {
            if ((unsigned long)(millis() - drain_start) >= drain_limit) {
                drain_timed_out = true;
                break;
            }
            delay(1);
        }

        delay(TX_AIRTIME_MS(TX_SHIFT_REGISTER_BYTES));
    }

    radio.finishTransmit();

    rfamp_disable();

    device_state = STATE_IDLE;
    LED_OFF();

    flash_guard_give();
    TxOutcome outcome = TxOutcome::Sent;
    if (radio_start_transmit_status != RADIOLIB_ERR_NONE) {
        logMessagef("FLEX: Transmission failed to start (status=%d)", radio_start_transmit_status);
        outcome = TxOutcome::StartFailed;
    } else if (refill_timed_out) {
        logMessagef("FLEX: FIFO refill timed out (%d of %d bytes unsent)",
                  current_tx_remaining_length, current_tx_total_length);
        outcome = TxOutcome::RefillTimeout;
    } else if (drain_timed_out) {
        logMessagef("FLEX: FIFO drain timed out (len=%d) - transmission may be truncated",
                  current_tx_total_length);
        outcome = TxOutcome::DrainTimeout;
    } else {
        logMessagef("FLEX: Message sent successfully (capcode=%llu, freq=%.4f MHz, power=%.1f dBm)",
                  current_tx_capcode, current_tx_frequency, tx_power);
    }

    display_update_requested = true;
    return outcome;
}

static void finish_delivery(const QueuedMessage* msg, DeliveryState state, DeliveryReason reason) {
    if (msg->message_id[0] != '\0') {
        delivery_ack(msg->message_id, state, reason);
    }
}

void transmission_task(void* parameter) {
    while (true) {
        core0_last_heartbeat = millis();

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));

        apply_pending_tx_power();

        if (raw_tx_pending) {
            raw_tx_pending = false;
            int raw_length = raw_tx_length;

            if (raw_length > 0 && raw_length <= (int)sizeof(tx_data_buffer)) {
                memcpy(tx_data_buffer, raw_tx_buffer, raw_length);
                transmit_current_buffer(raw_length);
            }
        }

        while (true) {
            core0_last_heartbeat = millis();
            if (device_state == STATE_WAITING_FOR_DATA ||
                device_state == STATE_WAITING_FOR_MSG) {
                break;
            }

            QueuedMessage* msg = queue_get_next_message();
            if (msg == nullptr) {
                break;
            }

            if (abs(msg->frequency - current_tx_frequency) > 0.0001) {
                int state = radio.setFrequency(apply_frequency_correction(msg->frequency));
                if (state != RADIOLIB_ERR_NONE) {
                    logMessagef("TX: setFrequency %.4f MHz failed (status=%d), message dropped (capcode=%llu)",
                                msg->frequency, state, msg->capcode);
                    finish_delivery(msg, DeliveryState::Failed, DeliveryReason::RadioConfig);
                    queue_remove_message();
                    continue;
                }
                current_tx_frequency = msg->frequency;
            }

            if (abs(msg->power - tx_power) > 0.1) {
                int state = radio.setOutputPower(msg->power);
                if (state != RADIOLIB_ERR_NONE) {
                    logMessagef("TX: setOutputPower %d dBm failed (status=%d), message dropped (capcode=%llu)",
                                msg->power, state, msg->capcode);
                    finish_delivery(msg, DeliveryState::Failed, DeliveryReason::RadioConfig);
                    queue_remove_message();
                    continue;
                }
                tx_power = msg->power;
            }

            if (!flex_encode_and_store(msg->capcode, msg->message, msg->mail_drop)) {
                logMessagef("TX: encode failed, message dropped (capcode=%llu)", msg->capcode);
                finish_delivery(msg, delivery_state_for_failure(DeliveryReason::EncodeFailed), DeliveryReason::EncodeFailed);
                queue_remove_message();
                continue;
            }

            current_tx_capcode = msg->capcode;

            DeliveryReason reason = DeliveryReason::None;
            DeliveryState state = delivery_state_for_tx(transmit_current_buffer(current_tx_total_length), &reason);
            finish_delivery(msg, state, reason);

            queue_remove_message();
        }
    }
}

void init_transmission_core() {
    xTaskCreatePinnedToCore(
        transmission_task,
        "TX_Core0",
        4096,
        NULL,
        configMAX_PRIORITIES - 1,
        &tx_task_handle,
        0
    );

    logMessage("TX: Core 0 task created - isolated transmission");
}

void check_transmission_task_health() {
    static unsigned long last_check = 0;

    if (millis() - last_check > 10000) {
        if (millis() - core0_last_heartbeat > 15000) {
            logMessage("CRITICAL: Core 0 transmission task unresponsive for 15s");
        }
        last_check = millis();
    }
}
