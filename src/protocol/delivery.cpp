#include "../protocol/delivery.h"

#include <math.h>
#include <string.h>

static bool id_char_valid(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

bool delivery_id_valid(const char* id) {
    if (id == nullptr || id[0] == '\0') {
        return false;
    }
    size_t len = 0;
    for (const char* p = id; *p != '\0'; ++p) {
        if (!id_char_valid(*p) || ++len > DELIVERY_ID_MAX_LEN) {
            return false;
        }
    }
    return true;
}

void ack_queue_reset(AckQueue* queue) {
    memset(queue, 0, sizeof(*queue));
}

bool ack_queue_push(AckQueue* queue, const AckEvent& event) {
    if (queue->count >= ACK_QUEUE_SIZE) {
        return false;
    }
    queue->events[(queue->head + queue->count) % ACK_QUEUE_SIZE] = event;
    ++queue->count;
    return true;
}

bool ack_queue_peek(const AckQueue* queue, AckEvent* out) {
    if (queue->count == 0) {
        return false;
    }
    *out = queue->events[queue->head];
    return true;
}

void ack_queue_pop(AckQueue* queue) {
    if (queue->count == 0) {
        return;
    }
    queue->head = (uint8_t)((queue->head + 1) % ACK_QUEUE_SIZE);
    --queue->count;
}

bool ack_queue_empty(const AckQueue* queue) {
    return queue->count == 0;
}

MessageAge message_age(uint64_t ts, uint32_t now, bool time_valid) {
    if (ts == 0) {
        return MessageAge::Absent;
    }
    if (!time_valid || now < VALID_EPOCH_MIN) {
        return MessageAge::NoTime;
    }
    if (ts > (uint64_t)now + MESSAGE_TS_FUTURE_SKEW_SECONDS) {
        return MessageAge::Future;
    }
    if ((uint64_t)now > ts && (uint64_t)now - ts > MESSAGE_TTL_SECONDS) {
        return MessageAge::Expired;
    }
    return MessageAge::Fresh;
}

bool delivery_ts_from_number(double value, uint64_t* ts) {
    if (!isfinite(value) || value < 0.0 || value >= 18446744073709551616.0) {
        return false;
    }
    *ts = (uint64_t)value;
    return true;
}

InboundVerdict classify_inbound(bool ts_well_formed, uint64_t ts, uint32_t now, bool time_valid) {
    if (!ts_well_formed) {
        return {false, DeliveryState::Rejected, DeliveryReason::InvalidTs};
    }
    MessageAge age = message_age(ts, now, time_valid);
    if (age == MessageAge::Future) {
        return {false, DeliveryState::Rejected, DeliveryReason::InvalidTs};
    }
    if (age == MessageAge::Expired) {
        return {false, DeliveryState::Rejected, DeliveryReason::Expired};
    }
    return {true, DeliveryState::Queued, DeliveryReason::None};
}

DeliveryState delivery_state_for_failure(DeliveryReason reason) {
    return reason == DeliveryReason::EncodeFailed ? DeliveryState::Rejected : DeliveryState::Failed;
}

DeliveryState delivery_state_for_tx(TxOutcome outcome, DeliveryReason* reason) {
    switch (outcome) {
        case TxOutcome::Sent:
            *reason = DeliveryReason::None;
            return DeliveryState::Transmitted;
        case TxOutcome::StartFailed:
            *reason = DeliveryReason::StartFailed;
            return DeliveryState::Failed;
        case TxOutcome::RefillTimeout:
            *reason = DeliveryReason::RefillTimeout;
            return DeliveryState::Failed;
        case TxOutcome::DrainTimeout:
            *reason = DeliveryReason::DrainTimeout;
            return DeliveryState::Failed;
    }
    *reason = DeliveryReason::None;
    return DeliveryState::Failed;
}

const char* delivery_state_name(DeliveryState state) {
    switch (state) {
        case DeliveryState::Queued:
            return "queued";
        case DeliveryState::Transmitted:
            return "transmitted";
        case DeliveryState::Rejected:
            return "rejected";
        case DeliveryState::Failed:
            return "failed";
        case DeliveryState::None:
            return "";
    }
    return "";
}

const char* delivery_reason_text(DeliveryReason reason) {
    switch (reason) {
        case DeliveryReason::InvalidCapcode:
            return page_error_message(PageError::Capcode);
        case DeliveryReason::InvalidFrequency:
            return page_error_message(PageError::Frequency);
        case DeliveryReason::InvalidPower:
            return page_error_message(PageError::Power);
        case DeliveryReason::InvalidJson:
            return "Invalid JSON";
        case DeliveryReason::MissingMessage:
            return "Missing message";
        case DeliveryReason::Expired:
            return "Message expired";
        case DeliveryReason::InvalidTs:
            return "Invalid ts";
        case DeliveryReason::QueueFull:
            return "Queue full";
        case DeliveryReason::RadioConfig:
            return "Radio rejected frequency or power";
        case DeliveryReason::EncodeFailed:
            return "Encode failed";
        case DeliveryReason::StartFailed:
            return "Transmission failed to start";
        case DeliveryReason::RefillTimeout:
            return "FIFO refill timeout";
        case DeliveryReason::DrainTimeout:
            return "FIFO drain timeout";
        case DeliveryReason::None:
            return "";
    }
    return "";
}

DeliveryReason delivery_reason_from_page_error(PageError error) {
    switch (error) {
        case PageError::Capcode:
            return DeliveryReason::InvalidCapcode;
        case PageError::Frequency:
            return DeliveryReason::InvalidFrequency;
        case PageError::Power:
            return DeliveryReason::InvalidPower;
        case PageError::None:
            return DeliveryReason::None;
    }
    return DeliveryReason::None;
}
