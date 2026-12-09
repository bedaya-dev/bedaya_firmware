#include <unity.h>

#include "core/backoff.h"

using namespace bedaya_core;

void setUp() {}
void tearDown() {}

static const uint32_t kExact = 0x80000000u;  // no jitter
static const uint32_t kLow = 0;              // most negative jitter
static const uint32_t kHigh = 0xFFFFFFFFu;   // most positive jitter

void test_doubles_from_one_second_to_thirty() {
  TEST_ASSERT_EQUAL_UINT32(1000, backoffDelayMs(1, kExact));
  TEST_ASSERT_EQUAL_UINT32(2000, backoffDelayMs(2, kExact));
  TEST_ASSERT_EQUAL_UINT32(4000, backoffDelayMs(3, kExact));
  TEST_ASSERT_EQUAL_UINT32(8000, backoffDelayMs(4, kExact));
  TEST_ASSERT_EQUAL_UINT32(16000, backoffDelayMs(5, kExact));
  TEST_ASSERT_EQUAL_UINT32(30000, backoffDelayMs(6, kExact));
  TEST_ASSERT_EQUAL_UINT32(30000, backoffDelayMs(7, kExact));
}

void test_huge_attempt_stays_at_max() {
  TEST_ASSERT_EQUAL_UINT32(30000, backoffDelayMs(1000, kExact));
  TEST_ASSERT_EQUAL_UINT32(30000, backoffDelayMs(0xFFFFFFFFu, kExact));
}

void test_attempt_zero_counts_as_first() {
  TEST_ASSERT_EQUAL_UINT32(1000, backoffDelayMs(0, kExact));
}

void test_jitter_is_twenty_percent() {
  TEST_ASSERT_EQUAL_UINT32(800, backoffDelayMs(1, kLow));
  TEST_ASSERT_UINT32_WITHIN(1, 1200, backoffDelayMs(1, kHigh));
  TEST_ASSERT_EQUAL_UINT32(3200, backoffDelayMs(3, kLow));
}

void test_jitter_never_goes_above_max() {
  TEST_ASSERT_EQUAL_UINT32(30000, backoffDelayMs(10, kHigh));
  TEST_ASSERT_EQUAL_UINT32(24000, backoffDelayMs(10, kLow));
}

void test_no_jitter() {
  BackoffPolicy p;
  p.jitter = 0;
  TEST_ASSERT_EQUAL_UINT32(1000, backoffDelayMs(1, kLow, p));
  TEST_ASSERT_EQUAL_UINT32(1000, backoffDelayMs(1, kHigh, p));
}

void test_custom_policy() {
  BackoffPolicy p;
  p.initialMs = 500;
  p.maxMs = 60000;
  p.multiplier = 3;
  p.jitter = 0;
  TEST_ASSERT_EQUAL_UINT32(500, backoffDelayMs(1, 0, p));
  TEST_ASSERT_EQUAL_UINT32(1500, backoffDelayMs(2, 0, p));
  TEST_ASSERT_EQUAL_UINT32(4500, backoffDelayMs(3, 0, p));
  TEST_ASSERT_EQUAL_UINT32(60000, backoffDelayMs(9, 0, p));
}

void test_multiplier_below_one_counts_as_one() {
  BackoffPolicy p;
  p.multiplier = 0.5f;
  p.jitter = 0;
  TEST_ASSERT_EQUAL_UINT32(1000, backoffDelayMs(5, 0, p));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_doubles_from_one_second_to_thirty);
  RUN_TEST(test_huge_attempt_stays_at_max);
  RUN_TEST(test_attempt_zero_counts_as_first);
  RUN_TEST(test_jitter_is_twenty_percent);
  RUN_TEST(test_jitter_never_goes_above_max);
  RUN_TEST(test_no_jitter);
  RUN_TEST(test_custom_policy);
  RUN_TEST(test_multiplier_below_one_counts_as_one);
  return UNITY_END();
}
