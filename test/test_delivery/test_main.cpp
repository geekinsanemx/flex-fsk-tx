#include <unity.h>

#include <stdio.h>
#include <string.h>

#include "delivery.h"

static AckQueue acks;

void setUp() {
    ack_queue_reset(&acks);
}

void tearDown() {}

static AckEvent event(const char* id, DeliveryState state, DeliveryReason reason = DeliveryReason::None) {
    AckEvent e;
    memset(&e, 0, sizeof(e));
    strncpy(e.id, id, DELIVERY_ID_MAX_LEN);
    e.state = state;
    e.reason = reason;
    return e;
}

static void test_id_validation() {
    TEST_ASSERT_TRUE(delivery_id_valid("9f1c2e4a-0b1c-4d2e-8f00-123456789abc"));
    TEST_ASSERT_TRUE(delivery_id_valid("abc_123"));
    TEST_ASSERT_FALSE(delivery_id_valid(""));
    TEST_ASSERT_FALSE(delivery_id_valid(nullptr));
    TEST_ASSERT_FALSE(delivery_id_valid("has space"));
    TEST_ASSERT_FALSE(delivery_id_valid("12345678901234567890123456789012345678901"));
    TEST_ASSERT_TRUE(delivery_id_valid("1234567890123456789012345678901234567890"));
}

static void test_ack_queue_fifo_order() {
    TEST_ASSERT_TRUE(ack_queue_empty(&acks));
    TEST_ASSERT_TRUE(ack_queue_push(&acks, event("a", DeliveryState::Transmitted)));
    TEST_ASSERT_TRUE(ack_queue_push(&acks, event("b", DeliveryState::Rejected, DeliveryReason::InvalidPower)));
    AckEvent out;
    TEST_ASSERT_TRUE(ack_queue_peek(&acks, &out));
    TEST_ASSERT_EQUAL_STRING("a", out.id);
    TEST_ASSERT_EQUAL(DeliveryState::Transmitted, out.state);
    ack_queue_pop(&acks);
    TEST_ASSERT_TRUE(ack_queue_peek(&acks, &out));
    TEST_ASSERT_EQUAL_STRING("b", out.id);
    TEST_ASSERT_EQUAL(DeliveryReason::InvalidPower, out.reason);
    ack_queue_pop(&acks);
    TEST_ASSERT_TRUE(ack_queue_empty(&acks));
    TEST_ASSERT_FALSE(ack_queue_peek(&acks, &out));
}

static void test_ack_queue_holds_a_full_transmit_queue_burst() {
    char id[8];
    TEST_ASSERT_GREATER_OR_EQUAL(25, (int)ACK_QUEUE_SIZE);
    for (int i = 0; i < 25; ++i) {
        snprintf(id, sizeof(id), "m%d", i);
        TEST_ASSERT_TRUE(ack_queue_push(&acks, event(id, DeliveryState::Transmitted)));
    }
    AckEvent out;
    for (int i = 0; i < 25; ++i) {
        snprintf(id, sizeof(id), "m%d", i);
        TEST_ASSERT_TRUE(ack_queue_peek(&acks, &out));
        TEST_ASSERT_EQUAL_STRING(id, out.id);
        TEST_ASSERT_EQUAL(DeliveryState::Transmitted, out.state);
        ack_queue_pop(&acks);
    }
    TEST_ASSERT_TRUE(ack_queue_empty(&acks));
}

static void test_ack_queue_drops_when_full() {
    char id[8];
    for (size_t i = 0; i < ACK_QUEUE_SIZE; ++i) {
        snprintf(id, sizeof(id), "id%u", (unsigned)i);
        TEST_ASSERT_TRUE(ack_queue_push(&acks, event(id, DeliveryState::Transmitted)));
    }
    TEST_ASSERT_FALSE(ack_queue_push(&acks, event("extra", DeliveryState::Transmitted)));
    AckEvent out;
    TEST_ASSERT_TRUE(ack_queue_peek(&acks, &out));
    TEST_ASSERT_EQUAL_STRING("id0", out.id);
}

static void test_ack_queue_wraps_around() {
    AckEvent out;
    for (int round = 0; round < 3; ++round) {
        for (size_t i = 0; i < ACK_QUEUE_SIZE; ++i) {
            TEST_ASSERT_TRUE(ack_queue_push(&acks, event("w", DeliveryState::Transmitted)));
        }
        for (size_t i = 0; i < ACK_QUEUE_SIZE; ++i) {
            TEST_ASSERT_TRUE(ack_queue_peek(&acks, &out));
            ack_queue_pop(&acks);
        }
        TEST_ASSERT_TRUE(ack_queue_empty(&acks));
    }
}

static void test_ack_queue_pop_on_empty_is_safe() {
    ack_queue_pop(&acks);
    TEST_ASSERT_TRUE(ack_queue_empty(&acks));
}

static void test_classify_inbound() {
    const uint32_t now = 1800000000;
    InboundVerdict v;
    v = classify_inbound(true, 0, now, true);
    TEST_ASSERT_TRUE(v.accept);
    v = classify_inbound(true, now - 10, now, false);
    TEST_ASSERT_TRUE(v.accept);
    v = classify_inbound(true, now - 3601, now, true);
    TEST_ASSERT_FALSE(v.accept);
    TEST_ASSERT_EQUAL(DeliveryState::Rejected, v.state);
    TEST_ASSERT_EQUAL(DeliveryReason::Expired, v.reason);
    v = classify_inbound(true, now + 301, now, true);
    TEST_ASSERT_EQUAL(DeliveryReason::InvalidTs, v.reason);
    v = classify_inbound(false, 0, now, true);
    TEST_ASSERT_FALSE(v.accept);
    TEST_ASSERT_EQUAL(DeliveryReason::InvalidTs, v.reason);
    v = classify_inbound(true, now - 10, now, true);
    TEST_ASSERT_TRUE(v.accept);
}

static void test_ts_from_number() {
    uint64_t ts = 0;
    TEST_ASSERT_TRUE(delivery_ts_from_number(1766300000.0, &ts));
    TEST_ASSERT_EQUAL_UINT64(1766300000ULL, ts);
    TEST_ASSERT_TRUE(delivery_ts_from_number(1766300000.987, &ts));
    TEST_ASSERT_EQUAL_UINT64(1766300000ULL, ts);
    TEST_ASSERT_FALSE(delivery_ts_from_number(-5.0, &ts));
    TEST_ASSERT_FALSE(delivery_ts_from_number(1.0 / 0.0, &ts));
    TEST_ASSERT_FALSE(delivery_ts_from_number(0.0 / 0.0, &ts));
}

static void test_encode_failure_is_rejected() {
    TEST_ASSERT_EQUAL(DeliveryState::Rejected, delivery_state_for_failure(DeliveryReason::EncodeFailed));
    TEST_ASSERT_EQUAL(DeliveryState::Failed, delivery_state_for_failure(DeliveryReason::RadioConfig));
    TEST_ASSERT_EQUAL(DeliveryState::Failed, delivery_state_for_failure(DeliveryReason::QueueFull));
}

static void test_message_age() {
    const uint32_t now = 1800000000;
    TEST_ASSERT_EQUAL(MessageAge::Absent, message_age(0, now, true));
    TEST_ASSERT_EQUAL(MessageAge::NoTime, message_age(now, now, false));
    TEST_ASSERT_EQUAL(MessageAge::NoTime, message_age(now, 1000, true));
    TEST_ASSERT_EQUAL(MessageAge::Fresh, message_age(now - 3600, now, true));
    TEST_ASSERT_EQUAL(MessageAge::Expired, message_age(now - 3601, now, true));
    TEST_ASSERT_EQUAL(MessageAge::Fresh, message_age(now + 300, now, true));
    TEST_ASSERT_EQUAL(MessageAge::Future, message_age(now + 301, now, true));
    TEST_ASSERT_EQUAL(MessageAge::Future, message_age((uint64_t)now * 1000ULL, now, true));
}

static void test_tx_result_mapping() {
    DeliveryReason reason = DeliveryReason::None;
    TEST_ASSERT_EQUAL(DeliveryState::Transmitted, delivery_state_for_tx(TxOutcome::Sent, &reason));
    TEST_ASSERT_EQUAL(DeliveryReason::None, reason);
    TEST_ASSERT_EQUAL(DeliveryState::Failed, delivery_state_for_tx(TxOutcome::StartFailed, &reason));
    TEST_ASSERT_EQUAL(DeliveryReason::StartFailed, reason);
    TEST_ASSERT_EQUAL(DeliveryState::Failed, delivery_state_for_tx(TxOutcome::RefillTimeout, &reason));
    TEST_ASSERT_EQUAL(DeliveryReason::RefillTimeout, reason);
    TEST_ASSERT_EQUAL(DeliveryState::Failed, delivery_state_for_tx(TxOutcome::DrainTimeout, &reason));
    TEST_ASSERT_EQUAL(DeliveryReason::DrainTimeout, reason);
}

static void test_names_and_reasons() {
    TEST_ASSERT_EQUAL_STRING("queued", delivery_state_name(DeliveryState::Queued));
    TEST_ASSERT_EQUAL_STRING("transmitted", delivery_state_name(DeliveryState::Transmitted));
    TEST_ASSERT_EQUAL_STRING("rejected", delivery_state_name(DeliveryState::Rejected));
    TEST_ASSERT_EQUAL_STRING("failed", delivery_state_name(DeliveryState::Failed));
    TEST_ASSERT_EQUAL_STRING("Queue full", delivery_reason_text(DeliveryReason::QueueFull));
    TEST_ASSERT_EQUAL_STRING("Message expired", delivery_reason_text(DeliveryReason::Expired));
    TEST_ASSERT_EQUAL_STRING("Invalid ts", delivery_reason_text(DeliveryReason::InvalidTs));
    TEST_ASSERT_EQUAL_STRING("Invalid TX power. Valid: 2-17 or 20 dBm", delivery_reason_text(DeliveryReason::InvalidPower));
    TEST_ASSERT_EQUAL(DeliveryReason::InvalidCapcode, delivery_reason_from_page_error(PageError::Capcode));
    TEST_ASSERT_EQUAL(DeliveryReason::InvalidFrequency, delivery_reason_from_page_error(PageError::Frequency));
    TEST_ASSERT_EQUAL(DeliveryReason::InvalidPower, delivery_reason_from_page_error(PageError::Power));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_id_validation);
    RUN_TEST(test_ack_queue_fifo_order);
    RUN_TEST(test_ack_queue_holds_a_full_transmit_queue_burst);
    RUN_TEST(test_ack_queue_drops_when_full);
    RUN_TEST(test_ack_queue_wraps_around);
    RUN_TEST(test_ack_queue_pop_on_empty_is_safe);
    RUN_TEST(test_classify_inbound);
    RUN_TEST(test_ts_from_number);
    RUN_TEST(test_encode_failure_is_rejected);
    RUN_TEST(test_message_age);
    RUN_TEST(test_tx_result_mapping);
    RUN_TEST(test_names_and_reasons);
    return UNITY_END();
}
