#ifndef DELIVERY_ARDUINO_H
#define DELIVERY_ARDUINO_H

#include "../protocol/delivery.h"

void delivery_init();
void delivery_ack(const char* id, DeliveryState state, DeliveryReason reason);
bool delivery_ack_peek(AckEvent* out);
void delivery_ack_pop();
bool delivery_ack_pending();
bool delivery_time_valid(uint32_t* now);

#endif
