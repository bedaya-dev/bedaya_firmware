// Bedaya: makes a board speak the Bedaya MQTT contract, so it shows up in
// any Bedaya app (online/offline, state, telemetry, commands with acks).
//
// The sketch owns the network: connect Wi-Fi (or Ethernet) yourself and
// pass the Client. Call bedaya.loop() in loop(); it reconnects with
// backoff, receives commands and never waits for the network for long.
//
// TLS: pass a WiFiClientSecure with setCACert(your broker's root CA) and
// setHandshakeTimeout(10) (the ESP32 default, 120 s, would block loop()
// that long). See examples/TLS.
//
//   WiFiClient net;
//   Bedaya bedaya(net, "lamp");
//
//   void setup() {
//     WiFi.begin("ssid", "pass");
//     bedaya.setFirmwareVersion("1.0.0");
//     bedaya.onCommand([](BedayaCommand &c) {
//       if (c.is("relay")) {
//         digitalWrite(RELAY_PIN, c.flag("on"));
//         bedaya.state().set("relay", c.flag("on"));
//         bedaya.reportState();  // state first ...
//         c.ack();               // ... then the ack
//       } else {
//         c.fail("unknown command");
//       }
//     });
//     bedaya.begin("broker.example.com", 1883);
//   }
//
//   void loop() {
//     bedaya.loop();
//     if (bedaya.every(2000)) {
//       bedaya.telemetry().set("temp", readTemp());
//       bedaya.sendTelemetry();
//     }
//   }
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Client.h>
#include <MQTT.h>

#include <deque>
#include <functional>
#include <string>

#include "core/backoff.h"
#include "core/payloads.h"
#include "core/seen_ids.h"
#include "core/topics.h"

class Bedaya;

// Reconnect timing: initialMs, maxMs, multiplier, jitter.
using BedayaBackoff = bedaya_core::BackoffPolicy;

// A set of named values: the device's state, or one telemetry reading.
//   bedaya.state().set("relay", true).set("mode", "eco");
class BedayaValues {
 public:
  // By value on purpose: a char buffer decays to char* and is copied
  // (ArduinoJson keeps a char array by pointer, as if it were a literal).
  template <typename T>
  BedayaValues &set(const char *key, T value) {
    doc_[key] = value;
    return *this;
  }
  BedayaValues &remove(const char *key) {
    doc_.remove(key);
    return *this;
  }
  BedayaValues &clear() {
    doc_.clear();
    return *this;
  }
  bool isEmpty() const { return doc_.isNull() || doc_.size() == 0; }

  // The JSON document itself, for nested values or reading back.
  JsonDocument &doc() { return doc_; }
  const JsonDocument &doc() const { return doc_; }

 private:
  JsonDocument doc_;
};

// One command from a controller. Answer it inside onCommand with ack()
// or fail(): every command must get exactly one answer.
class BedayaCommand {
 public:
  const char *id() const { return parsed_.id.c_str(); }
  const char *name() const { return parsed_.name.c_str(); }
  bool is(const char *name) const { return parsed_.name == name; }

  // The "params" object; null when the command has none.
  JsonObjectConst params() const { return parsed_.params(); }
  bool has(const char *key) const { return !params()[key].isNull(); }
  bool flag(const char *key, bool fallback = false) const;
  double number(const char *key, double fallback = 0) const;
  const char *text(const char *key, const char *fallback = "") const;

  // Done: {"id": ..., "ok": true}. Report the new state before this.
  bool ack();
  // Failed: {"id": ..., "ok": false, "error": ...}.
  bool fail(const char *error);
  bool answered() const { return answered_; }

 private:
  friend class Bedaya;
  BedayaCommand(Bedaya &owner, const bedaya_core::ParsedCommand &parsed)
      : owner_(owner), parsed_(parsed) {}
  Bedaya &owner_;
  const bedaya_core::ParsedCommand &parsed_;
  bool answered_ = false;
};

class Bedaya {
 public:
  using CommandHandler = std::function<void(BedayaCommand &)>;

  // `deviceId`: unique per board, no "/", "+" or "#". `bufferSize`: the
  // largest MQTT message in or out (a bigger command is dropped).
  Bedaya(Client &net, const char *deviceId, int bufferSize = 1024);

  // --- settings: call before begin() ---------------------------------
  void setPrefix(const char *prefix);  // default "bedaya"; "" = none
  void setFirmwareVersion(const char *fw);
  void setCredentials(const char *username, const char *password);
  void setBackoff(const BedayaBackoff &policy);
  void setDebug(Print &out);  // log what happens, e.g. setDebug(Serial)
  void onCommand(CommandHandler handler);

  // --- connection ------------------------------------------------------
  // Checks the settings and starts connecting (the first try happens in
  // the next loop()). False if the device id or prefix is invalid.
  bool begin(const char *host, uint16_t port = 1883);
  // Call it in every loop(). Reconnects, receives, answers commands.
  void loop();
  // Clean stop: publishes {"online": false} itself, then disconnects.
  void end();
  bool connected();
  // Skip the backoff wait: the next loop() tries to connect at once, and
  // a failed try restarts the backoff at 1 s. Call it when the network
  // comes back. Safe from another task (a Wi-Fi event): it only sets a
  // flag. False if begin() was not called.
  //   WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) {
  //     bedaya.reconnectNow();
  //   }, ARDUINO_EVENT_WIFI_STA_GOT_IP);
  bool reconnectNow();

  // --- data -------------------------------------------------------------
  // The whole state. Change it, then reportState(). While offline only
  // the latest state is kept and sent after the reconnect.
  BedayaValues &state() { return state_; }
  bool reportState();

  // One reading. Fill it, then sendTelemetry(); it is cleared after.
  // Dropped while offline (an old reading would look current).
  BedayaValues &telemetry() { return telemetry_; }
  bool sendTelemetry();

  // True once every `ms` milliseconds, for timed work in loop():
  //   if (bedaya.every(2000)) { ... }
  // Each interval has its own timer (up to 4 different intervals).
  bool every(uint32_t ms);

  const char *deviceId() const { return deviceId_.c_str(); }

 private:
  friend class BedayaCommand;

  void tryConnect();
  void onConnected();
  void handleCommands();
  bool publish(const std::string &topic, const std::string &payload,
               bool retained, int qos);
  bool sendAck(const char *id, bool ok, const char *error);
  bool flushState();
  void log(const char *format, ...);
  static void onMessageStatic(MQTTClient *client, char topic[], char bytes[],
                              int length);
  void onMessage(const char *topic, const char *bytes, int length);

  MQTTClient mqtt_;
  Client &net_;
  std::string deviceId_;
  std::string prefix_ = "bedaya";
  std::string fw_;
  std::string username_, password_;
  std::string host_;
  uint16_t port_ = 1883;
  bedaya_core::Topics topics_;
  bedaya_core::BackoffPolicy backoff_;
  CommandHandler handler_;
  Print *debug_ = nullptr;

  bool began_ = false;
  volatile bool reconnectRequested_ = false;  // set by reconnectNow()
  bool wasConnected_ = false;
  uint32_t attempt_ = 0;       // failed tries since the last connection
  uint32_t lastTryMs_ = 0;
  uint32_t waitMs_ = 0;        // wait before the next try

  BedayaValues state_;
  BedayaValues telemetry_;
  bool stateDirty_ = false;    // changed and not yet published

  std::deque<std::string> commands_;  // copied in the callback
  static const size_t kMaxQueuedCommands = 4;
  bedaya_core::SeenIds seen_;
  bool staleOfflineSeen_ = false;

  struct Timer {
    uint32_t interval = 0;
    uint32_t last = 0;
  };
  Timer timers_[4];
};
