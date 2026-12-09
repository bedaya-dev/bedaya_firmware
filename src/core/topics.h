// Topic names for one device: {prefix}/{deviceId}/... from the contract.
// Plain C++: no Arduino.h, so it is tested on the PC.
#pragma once

#include <string>

namespace bedaya_core {

// True if `id` can be a device id: not empty, no "/", "+" or "#".
bool validDeviceId(const char *id);

// True if `prefix` can be a topic prefix: empty (no prefix at all), or no
// "+" / "#" and not starting or ending with "/". Same rule as the Dart
// package's ClientConfig.topicPrefix.
bool validPrefix(const char *prefix);

// What an incoming topic is, for this device.
enum class TopicKind { Command, Status, Other };

// All topics of one device, built once.
struct Topics {
  std::string status;     // {prefix}/{id}/status
  std::string state;      // {prefix}/{id}/state
  std::string telemetry;  // {prefix}/{id}/telemetry
  std::string command;    // {prefix}/{id}/command
  std::string ack;        // {prefix}/{id}/command/ack

  // Check the inputs with validPrefix() and validDeviceId() first.
  Topics(const char *prefix, const char *deviceId);

  // Which of our topics `topic` is (the device only subscribes to command
  // and status).
  TopicKind kindOf(const char *topic) const;
};

}  // namespace bedaya_core
