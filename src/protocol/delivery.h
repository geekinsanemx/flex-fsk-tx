#ifndef DELIVERY_H
#define DELIVERY_H

#include <stddef.h>
#include <stdint.h>

#include "page.h"

constexpr size_t DELIVERY_ID_MAX_LEN = 40;
constexpr size_t ACK_QUEUE_SIZE = 25;
constexpr uint32_t MESSAGE_TTL_SECONDS = 3600;
constexpr uint32_t MESSAGE_TS_FUTURE_SKEW_SECONDS = 300;
constexpr uint32_t VALID_EPOCH_MIN = 1600000000UL;

enum class DeliveryState : uint8_t { None = 0, Queued, Transmitted, Rejected, Failed };
enum class DeliveryReason : uint8_t {
    None = 0,
    InvalidCapcode,
    InvalidFrequency,
    InvalidPower,
    InvalidJson,
    MissingMessage,
    Expired,
    InvalidTs,
    QueueFull,
    RadioConfig,
    EncodeFailed,
    StartFailed,
    RefillTimeout,
    DrainTimeout,
};
enum class MessageAge : uint8_t { Fresh, Absent, NoTime, Expired, Future };
enum class TxOutcome : uint8_t { Sent, StartFailed, RefillTimeout, DrainTimeout };

struct AckEvent {
    char id[DELIVERY_ID_MAX_LEN + 1];
    DeliveryState state;
    DeliveryReason reason;
};

struct AckQueue {
    uint8_t head;
    uint8_t count;
    AckEvent events[ACK_QUEUE_SIZE];
};

struct InboundVerdict {
    bool accept;
    DeliveryState state;
    DeliveryReason reason;
};

bool delivery_id_valid(const char* id);
void ack_queue_reset(AckQueue* queue);
bool ack_queue_push(AckQueue* queue, const AckEvent& event);
bool ack_queue_peek(const AckQueue* queue, AckEvent* out);
void ack_queue_pop(AckQueue* queue);
bool ack_queue_empty(const AckQueue* queue);
MessageAge message_age(uint64_t ts, uint32_t now, bool time_valid);
bool delivery_ts_from_number(double value, uint64_t* ts);
InboundVerdict classify_inbound(bool ts_well_formed, uint64_t ts, uint32_t now, bool time_valid);
DeliveryState delivery_state_for_tx(TxOutcome outcome, DeliveryReason* reason);
DeliveryState delivery_state_for_failure(DeliveryReason reason);
const char* delivery_state_name(DeliveryState state);
const char* delivery_reason_text(DeliveryReason reason);
DeliveryReason delivery_reason_from_page_error(PageError error);

#endif
