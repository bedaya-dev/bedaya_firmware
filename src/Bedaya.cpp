// The Arduino adapter: Client&, millis(), arduino-mqtt. The contract logic
// (topics, JSON, backoff, duplicate ids) is in src/core/ and tested on the
// PC; this file only wires it to the board.
#include "Bedaya.h"

#include <stdarg.h>
#include <stdio.h>

#if defined(ESP32)
#include <esp_random.h>
#endif

namespace {

// Wait for CONNACK / PUBACK / SUBACK at most this long. connect() can
// also wait for the TCP connect (the Client's own timeout).
const int kTimeoutMs = 2000;

uint32_t randomU32() {
#if defined(ESP32)
  return esp_random();
#else
  return (static_cast<uint32_t>(random(0x10000)) << 16) ^
         static_cast<uint32_t>(random(0x10000)) ^ micros();
#endif
}

}  // namespace

// --- BedayaCommand --------------------------------------------------------

bool BedayaCommand::flag(const char *key, bool fallback) const {
  JsonVariantConst v = params()[key];
  return v.is<bool>() ? v.as<bool>() : fallback;
}

double BedayaCommand::number(const char *key, double fallback) const {
  JsonVariantConst v = params()[key];
  return v.is<double>() ? v.as<double>() : fallback;
}

const char *BedayaCommand::text(const char *key, const char *fallback) const {
  JsonVariantConst v = params()[key];
  return v.is<const char *>() ? v.as<const char *>() : fallback;
}

bool BedayaCommand::ack() {
  if (answered_) return false;
  answered_ = true;
  return owner_.sendAck(id(), true, nullptr);
}

bool BedayaCommand::fail(const char *error) {
  if (answered_) return false;
  answered_ = true;
  return owner_.sendAck(id(), false, error);
}

// --- Bedaya: settings -----------------------------------------------------

Bedaya::Bedaya(Client &net, const char *deviceId, int bufferSize)
    : mqtt_(bufferSize),
      net_(net),
      deviceId_(deviceId != nullptr ? deviceId : ""),
      topics_("bedaya", deviceId_.c_str()) {
  mqtt_.ref = this;
}

void Bedaya::setPrefix(const char *prefix) {
  prefix_ = prefix != nullptr ? prefix : "";
}

void Bedaya::setFirmwareVersion(const char *fw) { fw_ = fw != nullptr ? fw : ""; }

void Bedaya::setCredentials(const char *username, const char *password) {
  username_ = username != nullptr ? username : "";
  password_ = password != nullptr ? password : "";
}

void Bedaya::setBackoff(const BedayaBackoff &policy) {
  backoff_ = policy;
}

void Bedaya::setDebug(Print &out) { debug_ = &out; }

void Bedaya::onCommand(CommandHandler handler) { handler_ = handler; }

// --- Bedaya: connection ---------------------------------------------------

bool Bedaya::begin(const char *host, uint16_t port) {
  if (!bedaya_core::validDeviceId(deviceId_.c_str())) {
    log("invalid device id \"%s\" (empty, or has / + #)", deviceId_.c_str());
    return false;
  }
  if (!bedaya_core::validPrefix(prefix_.c_str())) {
    log("invalid prefix \"%s\"", prefix_.c_str());
    return false;
  }
  if (host == nullptr || *host == '\0') {
    log("no broker host");
    return false;
  }
  host_ = host;
  port_ = port;
  topics_ = bedaya_core::Topics(prefix_.c_str(), deviceId_.c_str());

  mqtt_.begin(host_.c_str(), port_, net_);
  mqtt_.onMessageAdvanced(onMessageStatic);
  mqtt_.setOptions(30, true, kTimeoutMs);  // keepAlive 30 s, clean session

  began_ = true;
  wasConnected_ = false;
  attempt_ = 0;
  waitMs_ = 0;  // first try in the next loop()
  lastTryMs_ = millis();
  return true;
}

void Bedaya::loop() {
  if (!began_) return;
  mqtt_.loop();  // receive; notices a dead connection

  if (!mqtt_.connected()) {
    if (wasConnected_) {
      wasConnected_ = false;
      commands_.clear();  // can't ack them anyway
      staleOfflineSeen_ = false;
      attempt_ = 1;
      waitMs_ = bedaya_core::backoffDelayMs(attempt_, randomU32(), backoff_);
      lastTryMs_ = millis();
      log("connection lost (err %d), retry in %lu ms", (int)mqtt_.lastError(),
          (unsigned long)waitMs_);
    }
    if (reconnectRequested_) {
      reconnectRequested_ = false;
      attempt_ = 0;  // a failure now waits 1 s, not the old long wait
      log("reconnect now (network is back)");
      tryConnect();
    } else if (millis() - lastTryMs_ >= waitMs_) {
      tryConnect();
    }
    return;
  }
  reconnectRequested_ = false;  // already connected: nothing to skip

  // One command per loop(), so the sketch's own work keeps running.
  handleCommands();
  if (!mqtt_.connected()) return;

  if (staleOfflineSeen_) {
    staleOfflineSeen_ = false;
    log("stale offline status seen, publishing online again");
    publish(topics_.status, bedaya_core::statusJson(true, fw_.c_str()), true, 1);
  }
  if (stateDirty_) flushState();
}

void Bedaya::tryConnect() {
  char clientId[64];
  snprintf(clientId, sizeof clientId, "bedaya-%.40s-%08lx", deviceId_.c_str(),
           (unsigned long)randomU32());

  mqtt_.setWill(topics_.status.c_str(),
                bedaya_core::statusJson(false, fw_.c_str()).c_str(), true, 1);

  log("connecting to %s:%u as %s", host_.c_str(), (unsigned)port_, clientId);
  bool ok = username_.empty()
                ? mqtt_.connect(clientId)
                : mqtt_.connect(clientId, username_.c_str(),
                                password_.empty() ? nullptr : password_.c_str());
  lastTryMs_ = millis();

  if (!ok) {
    attempt_++;
    waitMs_ = bedaya_core::backoffDelayMs(attempt_, randomU32(), backoff_);
    log("connect failed (err %d, return code %d), retry %lu in %lu ms",
        (int)mqtt_.lastError(), (int)mqtt_.returnCode(),
        (unsigned long)attempt_, (unsigned long)waitMs_);
    return;
  }
  attempt_ = 0;
  wasConnected_ = true;
  log("connected");
  onConnected();
}

void Bedaya::onConnected() {
  publish(topics_.status, bedaya_core::statusJson(true, fw_.c_str()), true, 1);
  if (!state_.isEmpty()) {
    stateDirty_ = true;
    flushState();
  }
  if (!mqtt_.subscribe(topics_.command.c_str(), 1)) {
    log("subscribe %s failed", topics_.command.c_str());
  }
  // After "online": true is out, so the retained status that comes back
  // is ours; a later "online": false is a stale Last Will.
  if (!mqtt_.subscribe(topics_.status.c_str(), 1)) {
    log("subscribe %s failed", topics_.status.c_str());
  }
}

void Bedaya::end() {
  if (!began_) return;
  if (mqtt_.connected()) {
    // Else our own "offline" would look like a stale Last Will.
    mqtt_.unsubscribe(topics_.status.c_str());
    publish(topics_.status, bedaya_core::statusJson(false, fw_.c_str()), true, 1);
    mqtt_.disconnect();
  }
  began_ = false;
  wasConnected_ = false;
  commands_.clear();
  log("stopped");
}

bool Bedaya::connected() { return mqtt_.connected(); }

bool Bedaya::reconnectNow() {
  if (!began_) return false;
  reconnectRequested_ = true;  // loop() acts on it, in the sketch's task
  return true;
}

// --- Bedaya: data ----------------------------------------------------------

bool Bedaya::reportState() {
  stateDirty_ = true;
  if (!mqtt_.connected()) return false;  // sent after the reconnect
  return flushState();
}

bool Bedaya::flushState() {
  std::string out;
  serializeJson(state_.doc(), out);
  if (out == "null") out = "{}";
  if (!publish(topics_.state, out, true, 1)) return false;
  stateDirty_ = false;
  return true;
}

bool Bedaya::sendTelemetry() {
  bool ok = false;
  if (mqtt_.connected() && !telemetry_.isEmpty()) {
    std::string out;
    serializeJson(telemetry_.doc(), out);
    ok = publish(topics_.telemetry, out, false, 0);
  }
  telemetry_.clear();
  return ok;
}

bool Bedaya::every(uint32_t ms) {
  uint32_t now = millis();
  for (Timer &t : timers_) {
    if (t.interval == ms && t.last != 0) {
      if (now - t.last < ms) return false;
      t.last = now;
      return true;
    }
  }
  for (Timer &t : timers_) {
    if (t.last == 0) {  // free slot: fire now, then every `ms`
      t.interval = ms;
      t.last = now != 0 ? now : 1;
      return true;
    }
  }
  return false;  // more than 4 different intervals
}

// --- Bedaya: commands -------------------------------------------------------

void Bedaya::onMessageStatic(MQTTClient *client, char topic[], char bytes[],
                             int length) {
  static_cast<Bedaya *>(client->ref)->onMessage(topic, bytes, length);
}

// Runs inside mqtt_.loop() (or while a QoS 1 publish waits). Never publish
// or subscribe here: it can deadlock. Only copy, loop() does the rest.
void Bedaya::onMessage(const char *topic, const char *bytes, int length) {
  switch (topics_.kindOf(topic)) {
    case bedaya_core::TopicKind::Command:
      if (commands_.size() >= kMaxQueuedCommands) {
        log("too many commands at once, one dropped");
        return;
      }
      commands_.emplace_back(bytes, static_cast<size_t>(length));
      break;
    case bedaya_core::TopicKind::Status:
      if (bedaya_core::isOfflineStatus(bytes, static_cast<size_t>(length))) {
        staleOfflineSeen_ = true;
      }
      break;
    case bedaya_core::TopicKind::Other:
      break;
  }
}

void Bedaya::handleCommands() {
  if (commands_.empty()) return;
  std::string payload = std::move(commands_.front());
  commands_.pop_front();

  bedaya_core::ParsedCommand parsed;
  bedaya_core::CommandParse result =
      bedaya_core::parseCommand(payload.data(), payload.size(), parsed);
  if (result == bedaya_core::CommandParse::NoId) {
    log("command without an id, ignored: %.80s", payload.c_str());
    return;
  }
  if (seen_.contains(parsed.id.c_str())) {
    log("command %s already handled, ignored", parsed.id.c_str());
    return;
  }
  seen_.remember(parsed.id.c_str());
  if (result == bedaya_core::CommandParse::Invalid) {
    log("bad command %s: %s", parsed.id.c_str(), parsed.error.c_str());
    sendAck(parsed.id.c_str(), false, parsed.error.c_str());
    return;
  }

  log("command %s %s", parsed.id.c_str(), parsed.name.c_str());
  BedayaCommand command(*this, parsed);
  if (handler_) {
    handler_(command);
  } else {
    command.fail("unknown command");
  }
  if (!command.answered()) {
    log("onCommand did not answer %s, sending ok=false", parsed.id.c_str());
    command.fail("command not answered");
  }
}

bool Bedaya::sendAck(const char *id, bool ok, const char *error) {
  // The contract: the state goes out before the ack.
  if (stateDirty_ && mqtt_.connected()) flushState();
  return publish(topics_.ack, bedaya_core::ackJson(id, ok, error), false, 1);
}

// --- Bedaya: helpers --------------------------------------------------------

bool Bedaya::publish(const std::string &topic, const std::string &payload,
                     bool retained, int qos) {
  if (!mqtt_.connected()) return false;
  bool ok = mqtt_.publish(topic.c_str(), payload.c_str(),
                          static_cast<int>(payload.size()), retained, qos);
  if (!ok) {
    log("publish %s failed (err %d)", topic.c_str(), (int)mqtt_.lastError());
  }
  return ok;
}

void Bedaya::log(const char *format, ...) {
  if (debug_ == nullptr) return;
  char line[192];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof line, format, args);
  va_end(args);
  debug_->print("[bedaya] ");
  debug_->println(line);
}
