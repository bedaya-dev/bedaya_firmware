// JSON payloads from the contract: status, ack, and command parsing.
// Plain C++ with ArduinoJson 7: no Arduino.h, so it is tested on the PC.
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <string>

namespace bedaya_core {

// The contract version this library speaks ("v" in the status).
constexpr int kContractVersion = 1;

// {"online": true, "v": 1, "fw": "1.0.0"}. `fw` is left out when it is
// null or empty (the contract makes it optional).
std::string statusJson(bool online, const char *fw);

// {"id": "...", "ok": true} or {"id": "...", "ok": false, "error": "..."}.
// `error` is only sent when ok is false and it is not empty.
std::string ackJson(const char *id, bool ok, const char *error);

// True if a status payload says {"online": false}. The device uses it to
// spot its own stale Last Will while it is connected (see
// docs/how-it-works.md, "stale Last Will").
bool isOfflineStatus(const char *payload, size_t length);

// The result of parseCommand().
enum class CommandParse {
  Ok,       // id and name are set; handle it, then ack.
  Invalid,  // id is set but the rest is wrong: ack with ok=false, `error`.
  NoId,     // no usable id: nothing to ack, ignore it.
};

// One command, as it came from the controller.
struct ParsedCommand {
  std::string id;
  std::string name;
  std::string error;  // why it is Invalid; empty otherwise
  JsonDocument doc;   // the whole payload, so params() stays valid

  // The "params" object. Empty (null) when the command has none.
  JsonObjectConst params() const;
};

// Reads {"id": "...", "name": "...", "params": {...}} into `out`.
CommandParse parseCommand(const char *payload, size_t length,
                          ParsedCommand &out);

}  // namespace bedaya_core
