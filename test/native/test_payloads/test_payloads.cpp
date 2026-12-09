#include <unity.h>

#include <cstring>

#include "core/payloads.h"

using namespace bedaya_core;

void setUp() {}
void tearDown() {}

static CommandParse parse(const char *json, ParsedCommand &out) {
  return parseCommand(json, std::strlen(json), out);
}

// --- status -----------------------------------------------------------

void test_status_online_with_fw() {
  TEST_ASSERT_EQUAL_STRING(R"({"online":true,"v":1,"fw":"1.0.0"})",
                           statusJson(true, "1.0.0").c_str());
}

void test_status_offline_keeps_v_and_fw() {
  TEST_ASSERT_EQUAL_STRING(R"({"online":false,"v":1,"fw":"1.0.0"})",
                           statusJson(false, "1.0.0").c_str());
}

void test_status_without_fw() {
  TEST_ASSERT_EQUAL_STRING(R"({"online":true,"v":1})",
                           statusJson(true, nullptr).c_str());
  TEST_ASSERT_EQUAL_STRING(R"({"online":true,"v":1})",
                           statusJson(true, "").c_str());
}

void test_offline_status_detection() {
  const char *off = R"({"online":false,"v":1,"fw":"1.0.0"})";
  const char *on = R"({"online":true,"v":1})";
  TEST_ASSERT_TRUE(isOfflineStatus(off, std::strlen(off)));
  TEST_ASSERT_FALSE(isOfflineStatus(on, std::strlen(on)));
  TEST_ASSERT_FALSE(isOfflineStatus("", 0));  // retained status cleared
  TEST_ASSERT_FALSE(isOfflineStatus("nope", 4));
  TEST_ASSERT_FALSE(isOfflineStatus(R"({"online":0})", 12));
}

// --- ack --------------------------------------------------------------

void test_ack_ok() {
  TEST_ASSERT_EQUAL_STRING(R"({"id":"9f1c","ok":true})",
                           ackJson("9f1c", true, nullptr).c_str());
}

void test_ack_ok_ignores_error_text() {
  TEST_ASSERT_EQUAL_STRING(R"({"id":"9f1c","ok":true})",
                           ackJson("9f1c", true, "ignored").c_str());
}

void test_ack_failed_with_error() {
  TEST_ASSERT_EQUAL_STRING(
      R"({"id":"9f1c","ok":false,"error":"unknown command"})",
      ackJson("9f1c", false, "unknown command").c_str());
}

void test_ack_escapes_json() {
  TEST_ASSERT_EQUAL_STRING(R"({"id":"a\"b","ok":false,"error":"x\ny"})",
                           ackJson("a\"b", false, "x\ny").c_str());
}

// --- command ----------------------------------------------------------

void test_command_with_params() {
  ParsedCommand c;
  TEST_ASSERT(parse(R"({"id":"9f1c2a7b04de8361","name":"relay",)"
                    R"("params":{"on":true}})",
                    c) == CommandParse::Ok);
  TEST_ASSERT_EQUAL_STRING("9f1c2a7b04de8361", c.id.c_str());
  TEST_ASSERT_EQUAL_STRING("relay", c.name.c_str());
  TEST_ASSERT_TRUE(c.params()["on"].is<bool>());
  TEST_ASSERT_TRUE(c.params()["on"].as<bool>());
}

void test_command_without_params() {
  ParsedCommand c;
  TEST_ASSERT(parse(R"({"id":"a1","name":"reboot"})", c) == CommandParse::Ok);
  TEST_ASSERT_TRUE(c.params().isNull());
  TEST_ASSERT_TRUE(c.params()["on"].isNull());
}

void test_command_extra_fields_are_ignored() {
  ParsedCommand c;
  TEST_ASSERT(parse(R"({"id":"a1","name":"x","later":1})", c) ==
              CommandParse::Ok);
}

void test_command_without_id_is_ignored() {
  ParsedCommand c;
  TEST_ASSERT(parse(R"({"name":"relay"})", c) == CommandParse::NoId);
  TEST_ASSERT(parse(R"({"id":"","name":"relay"})", c) == CommandParse::NoId);
  TEST_ASSERT(parse(R"({"id":7,"name":"relay"})", c) == CommandParse::NoId);
  TEST_ASSERT(parse("not json", c) == CommandParse::NoId);
  TEST_ASSERT(parse(R"(["a1"])", c) == CommandParse::NoId);
  TEST_ASSERT(parse("", c) == CommandParse::NoId);
}

void test_command_without_name_gets_an_error_ack() {
  ParsedCommand c;
  TEST_ASSERT(parse(R"({"id":"a1"})", c) == CommandParse::Invalid);
  TEST_ASSERT_EQUAL_STRING("a1", c.id.c_str());
  TEST_ASSERT_EQUAL_STRING("missing name", c.error.c_str());
  TEST_ASSERT(parse(R"({"id":"a1","name":3})", c) == CommandParse::Invalid);
}

void test_command_with_bad_params_gets_an_error_ack() {
  ParsedCommand c;
  TEST_ASSERT(parse(R"({"id":"a1","name":"relay","params":true})", c) ==
              CommandParse::Invalid);
  TEST_ASSERT_EQUAL_STRING("a1", c.id.c_str());
  TEST_ASSERT_EQUAL_STRING("params must be an object", c.error.c_str());
}

void test_parse_reuses_the_struct() {
  ParsedCommand c;
  parse(R"({"id":"a1","name":"relay","params":true})", c);
  TEST_ASSERT(parse(R"({"id":"b2","name":"x"})", c) == CommandParse::Ok);
  TEST_ASSERT_EQUAL_STRING("", c.error.c_str());
  TEST_ASSERT_TRUE(c.params().isNull());
}

void test_payload_without_terminator() {
  // MQTT payloads come with a length and may have no '\0' after them.
  const char buf[] = R"({"id":"a1","name":"x"}GARBAGE)";
  ParsedCommand c;
  TEST_ASSERT(parseCommand(buf, 22, c) == CommandParse::Ok);
  TEST_ASSERT_EQUAL_STRING("x", c.name.c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_status_online_with_fw);
  RUN_TEST(test_status_offline_keeps_v_and_fw);
  RUN_TEST(test_status_without_fw);
  RUN_TEST(test_offline_status_detection);
  RUN_TEST(test_ack_ok);
  RUN_TEST(test_ack_ok_ignores_error_text);
  RUN_TEST(test_ack_failed_with_error);
  RUN_TEST(test_ack_escapes_json);
  RUN_TEST(test_command_with_params);
  RUN_TEST(test_command_without_params);
  RUN_TEST(test_command_extra_fields_are_ignored);
  RUN_TEST(test_command_without_id_is_ignored);
  RUN_TEST(test_command_without_name_gets_an_error_ack);
  RUN_TEST(test_command_with_bad_params_gets_an_error_ack);
  RUN_TEST(test_parse_reuses_the_struct);
  RUN_TEST(test_payload_without_terminator);
  return UNITY_END();
}
