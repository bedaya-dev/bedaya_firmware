#include <unity.h>

#include <string>

#include "core/seen_ids.h"

using namespace bedaya_core;

void setUp() {}
void tearDown() {}

void test_new_id_is_not_seen() {
  SeenIds s;
  TEST_ASSERT_FALSE(s.contains("a1"));
}

void test_remembered_id_is_seen() {
  SeenIds s;
  s.remember("a1");
  TEST_ASSERT_TRUE(s.contains("a1"));
  TEST_ASSERT_FALSE(s.contains("a2"));
}

void test_keeps_the_last_eight() {
  SeenIds s;
  for (int i = 0; i < 10; i++) s.remember(std::to_string(i).c_str());
  TEST_ASSERT_FALSE(s.contains("0"));
  TEST_ASSERT_FALSE(s.contains("1"));
  for (int i = 2; i < 10; i++) {
    TEST_ASSERT_TRUE(s.contains(std::to_string(i).c_str()));
  }
}

void test_remembering_twice_takes_one_slot() {
  SeenIds s;
  s.remember("a");
  s.remember("a");
  for (int i = 0; i < 7; i++) s.remember(std::to_string(i).c_str());
  TEST_ASSERT_TRUE(s.contains("a"));  // 8 different ids: still there
}

void test_clear_forgets_all() {
  SeenIds s;
  s.remember("a1");
  s.clear();
  TEST_ASSERT_FALSE(s.contains("a1"));
}

void test_empty_and_null() {
  SeenIds s;
  TEST_ASSERT_FALSE(s.contains(""));  // empty slots don't count as ""
  TEST_ASSERT_FALSE(s.contains(nullptr));
  s.remember(nullptr);
  TEST_ASSERT_FALSE(s.contains(nullptr));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_new_id_is_not_seen);
  RUN_TEST(test_remembered_id_is_seen);
  RUN_TEST(test_keeps_the_last_eight);
  RUN_TEST(test_remembering_twice_takes_one_slot);
  RUN_TEST(test_clear_forgets_all);
  RUN_TEST(test_empty_and_null);
  return UNITY_END();
}
