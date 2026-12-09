#include <unity.h>

#include "core/topics.h"

using namespace bedaya_core;

void setUp() {}
void tearDown() {}

void test_builds_all_topics_with_default_prefix() {
  Topics t("bedaya", "lamp");
  TEST_ASSERT_EQUAL_STRING("bedaya/lamp/status", t.status.c_str());
  TEST_ASSERT_EQUAL_STRING("bedaya/lamp/state", t.state.c_str());
  TEST_ASSERT_EQUAL_STRING("bedaya/lamp/telemetry", t.telemetry.c_str());
  TEST_ASSERT_EQUAL_STRING("bedaya/lamp/command", t.command.c_str());
  TEST_ASSERT_EQUAL_STRING("bedaya/lamp/command/ack", t.ack.c_str());
}

void test_custom_prefix_with_levels() {
  Topics t("home/v1", "a1");
  TEST_ASSERT_EQUAL_STRING("home/v1/a1/status", t.status.c_str());
}

void test_empty_prefix_means_no_prefix() {
  Topics t("", "a1");
  TEST_ASSERT_EQUAL_STRING("a1/status", t.status.c_str());
  TEST_ASSERT_EQUAL_STRING("a1/command/ack", t.ack.c_str());
}

void test_device_id_rules() {
  TEST_ASSERT_TRUE(validDeviceId("lamp"));
  TEST_ASSERT_TRUE(validDeviceId("A4:CF:12:9B:00:01"));
  TEST_ASSERT_FALSE(validDeviceId(""));
  TEST_ASSERT_FALSE(validDeviceId(nullptr));
  TEST_ASSERT_FALSE(validDeviceId("a/b"));
  TEST_ASSERT_FALSE(validDeviceId("a+"));
  TEST_ASSERT_FALSE(validDeviceId("#"));
}

void test_prefix_rules() {
  TEST_ASSERT_TRUE(validPrefix("bedaya"));
  TEST_ASSERT_TRUE(validPrefix("home/v1"));
  TEST_ASSERT_TRUE(validPrefix(""));
  TEST_ASSERT_FALSE(validPrefix(nullptr));
  TEST_ASSERT_FALSE(validPrefix("/bedaya"));
  TEST_ASSERT_FALSE(validPrefix("bedaya/"));
  TEST_ASSERT_FALSE(validPrefix("be+daya"));
  TEST_ASSERT_FALSE(validPrefix("bedaya/#"));
}

void test_kind_of_incoming_topics() {
  Topics t("bedaya", "lamp");
  TEST_ASSERT(t.kindOf("bedaya/lamp/command") == TopicKind::Command);
  TEST_ASSERT(t.kindOf("bedaya/lamp/status") == TopicKind::Status);
  TEST_ASSERT(t.kindOf("bedaya/lamp/command/ack") == TopicKind::Other);
  TEST_ASSERT(t.kindOf("bedaya/other/command") == TopicKind::Other);
  TEST_ASSERT(t.kindOf("bedaya/lamp/commandx") == TopicKind::Other);
  TEST_ASSERT(t.kindOf(nullptr) == TopicKind::Other);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_builds_all_topics_with_default_prefix);
  RUN_TEST(test_custom_prefix_with_levels);
  RUN_TEST(test_empty_prefix_means_no_prefix);
  RUN_TEST(test_device_id_rules);
  RUN_TEST(test_prefix_rules);
  RUN_TEST(test_kind_of_incoming_topics);
  return UNITY_END();
}
