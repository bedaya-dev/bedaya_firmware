#include "payloads.h"

namespace bedaya_core {

std::string statusJson(bool online, const char *fw) {
  JsonDocument doc;
  doc["online"] = online;
  doc["v"] = kContractVersion;
  if (fw != nullptr && *fw != '\0') doc["fw"] = fw;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string ackJson(const char *id, bool ok, const char *error) {
  JsonDocument doc;
  doc["id"] = id;
  doc["ok"] = ok;
  if (!ok && error != nullptr && *error != '\0') doc["error"] = error;
  std::string out;
  serializeJson(doc, out);
  return out;
}

bool isOfflineStatus(const char *payload, size_t length) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, length)) return false;
  JsonVariantConst online = doc["online"];
  return online.is<bool>() && !online.as<bool>();
}

JsonObjectConst ParsedCommand::params() const {
  return doc["params"].as<JsonObjectConst>();
}

CommandParse parseCommand(const char *payload, size_t length,
                          ParsedCommand &out) {
  out.id.clear();
  out.name.clear();
  out.error.clear();
  out.doc.clear();

  if (deserializeJson(out.doc, payload, length)) return CommandParse::NoId;
  if (!out.doc.is<JsonObject>()) return CommandParse::NoId;

  JsonVariantConst id = out.doc["id"];
  if (!id.is<const char *>() || *id.as<const char *>() == '\0') {
    return CommandParse::NoId;
  }
  out.id = id.as<const char *>();

  JsonVariantConst name = out.doc["name"];
  if (!name.is<const char *>() || *name.as<const char *>() == '\0') {
    out.error = "missing name";
    return CommandParse::Invalid;
  }
  out.name = name.as<const char *>();

  JsonVariantConst params = out.doc["params"];
  if (!params.isNull() && !params.is<JsonObjectConst>()) {
    out.error = "params must be an object";
    return CommandParse::Invalid;
  }
  return CommandParse::Ok;
}

}  // namespace bedaya_core
