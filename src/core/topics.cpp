#include "topics.h"

#include <cstring>

namespace bedaya_core {

bool validDeviceId(const char *id) {
  if (id == nullptr || *id == '\0') return false;
  return std::strpbrk(id, "/+#") == nullptr;
}

bool validPrefix(const char *prefix) {
  if (prefix == nullptr) return false;
  size_t len = std::strlen(prefix);
  if (len == 0) return true;
  if (std::strpbrk(prefix, "+#") != nullptr) return false;
  return prefix[0] != '/' && prefix[len - 1] != '/';
}

Topics::Topics(const char *prefix, const char *deviceId) {
  std::string base;
  if (prefix != nullptr && *prefix != '\0') {
    base = prefix;
    base += '/';
  }
  base += deviceId;
  base += '/';
  status = base + "status";
  state = base + "state";
  telemetry = base + "telemetry";
  command = base + "command";
  ack = base + "command/ack";
}

TopicKind Topics::kindOf(const char *topic) const {
  if (topic == nullptr) return TopicKind::Other;
  if (command == topic) return TopicKind::Command;
  if (status == topic) return TopicKind::Status;
  return TopicKind::Other;
}

}  // namespace bedaya_core
