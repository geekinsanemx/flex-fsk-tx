#include "../protocol/delivery_arduino.h"

#include <Arduino.h>
#include <string.h>
#include <time.h>

#include "../core/logging.h"
#include "../network/ntp_time.h"

static AckQueue ack_queue;
static portMUX_TYPE ack_mux = portMUX_INITIALIZER_UNLOCKED;

void delivery_init() {
    portENTER_CRITICAL(&ack_mux);
    ack_queue_reset(&ack_queue);
    portEXIT_CRITICAL(&ack_mux);
}

void delivery_ack(const char* id, DeliveryState state, DeliveryReason reason) {
    if (!delivery_id_valid(id)) {
        return;
    }
    AckEvent event;
    memset(&event, 0, sizeof(event));
    strncpy(event.id, id, DELIVERY_ID_MAX_LEN);
    event.state = state;
    event.reason = reason;
    portENTER_CRITICAL(&ack_mux);
    bool queued = ack_queue_push(&ack_queue, event);
    portEXIT_CRITICAL(&ack_mux);
    if (!queued) {
        logMessagef("ACK: Queue full, %s ack for %s dropped", delivery_state_name(state), id);
    }
}

bool delivery_ack_peek(AckEvent* out) {
    portENTER_CRITICAL(&ack_mux);
    bool available = ack_queue_peek(&ack_queue, out);
    portEXIT_CRITICAL(&ack_mux);
    return available;
}

void delivery_ack_pop() {
    portENTER_CRITICAL(&ack_mux);
    ack_queue_pop(&ack_queue);
    portEXIT_CRITICAL(&ack_mux);
}

bool delivery_ack_pending() {
    portENTER_CRITICAL(&ack_mux);
    bool pending = !ack_queue_empty(&ack_queue);
    portEXIT_CRITICAL(&ack_mux);
    return pending;
}

bool delivery_time_valid(uint32_t* now) {
    time_t current = time(nullptr);
    *now = (uint32_t)current;
    return system_time_initialized && (uint32_t)current >= VALID_EPOCH_MIN;
}
