// Step 1 spike: a hand-written Bedaya device on arduino-mqtt.
//
// Checks that arduino-mqtt can do what the contract needs, before the
// library is built on it:
//   - a retained QoS 1 Last Will      -> status {"online":false,"v":1,"fw":...}
//   - retained QoS 1 publishes        -> status online, state
//   - QoS 1 subscribe                 -> commands
//   - QoS 1 ack after the state       -> command/ack
//   - QoS 0 telemetry every 2 s
// and measures how long connect() and a QoS 1 publish block.
//
// Commands are NOT handled in the MQTT callback: arduino-mqtt says a QoS 1
// publish inside it can deadlock. The callback copies the command; loop()
// handles it.
//
// Stale Last Will fix: after a quick reset the device is back (new client
// id, "online": true) before the broker notices the old connection is dead.
// ~45 s later the broker publishes the old connection's Will and the
// retained status says "offline" although the device is online. So the
// device also listens to its own status topic and, when it sees
// "online": false while connected, publishes "online": true again (from
// loop(), not from the callback).
#include <Arduino.h>
#include <ArduinoJson.h>
#include <MQTTClient.h>
#include <WiFi.h>

#include "secrets.h"

static const char *DEVICE_ID = "spike1";
static const char *PREFIX = "bedaya";
static const char *FW = "spike-0.2";

WiFiClient net;
MQTTClient mqtt(512);  // read and write buffers, bytes

String topicStatus, topicState, topicTelemetry, topicCommand, topicAck;
bool relayOn = false;

// One pending command, copied from the callback.
String pendingCommand;
bool hasPendingCommand = false;

// Set by the callback when our own status topic says "offline".
bool staleOfflineSeen = false;

String statusJson(bool online) {
  JsonDocument doc;
  doc["online"] = online;
  doc["v"] = 1;
  doc["fw"] = FW;
  String out;
  serializeJson(doc, out);
  return out;
}

bool publishLogged(const String &topic, const String &payload, bool retained,
                   int qos) {
  uint32_t t0 = millis();
  bool ok = mqtt.publish(topic, payload, retained, qos);
  Serial.printf("  publish qos%d%s %s %s -> %s (%lu ms, err %d)\n", qos,
                retained ? " retained" : "", topic.c_str(), payload.c_str(),
                ok ? "ok" : "FAILED", (unsigned long)(millis() - t0),
                (int)mqtt.lastError());
  return ok;
}

void reportState() {
  JsonDocument doc;
  doc["relay"] = relayOn;
  String out;
  serializeJson(doc, out);
  publishLogged(topicState, out, true, 1);
}

void onMessage(String &topic, String &payload) {
  // Only copy here; see the note at the top.
  if (topic == topicCommand) {
    pendingCommand = payload;
    hasPendingCommand = true;
  } else if (topic == topicStatus) {
    JsonDocument doc;
    if (!deserializeJson(doc, payload) && doc["online"] == false) {
      staleOfflineSeen = true;
    }
  }
}

void handleCommand(const String &payload) {
  Serial.printf("command: %s\n", payload.c_str());
  JsonDocument cmd;
  if (deserializeJson(cmd, payload) || !cmd["id"].is<const char *>() ||
      !cmd["name"].is<const char *>()) {
    Serial.println("  bad command, ignored (no id to ack)");
    return;
  }
  JsonDocument ack;
  ack["id"] = cmd["id"].as<const char *>();
  if (strcmp(cmd["name"], "relay") == 0 && cmd["params"]["on"].is<bool>()) {
    relayOn = cmd["params"]["on"].as<bool>();
    Serial.printf("  RELAY -> %s (no hardware: serial only)\n",
                  relayOn ? "ON" : "OFF");
    reportState();  // state first ...
    ack["ok"] = true;
  } else {
    ack["ok"] = false;
    ack["error"] = String("unknown command ") + cmd["name"].as<const char *>();
  }
  String out;
  serializeJson(ack, out);
  publishLogged(topicAck, out, false, 1);  // ... then the ack
}

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.printf("Wi-Fi: connecting to %s", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.printf(" ok, IP %s, RSSI %d dBm\n",
                WiFi.localIP().toString().c_str(), WiFi.RSSI());
}

void connectMqtt() {
  char clientId[40];
  snprintf(clientId, sizeof clientId, "bedaya-%s-%08lx", DEVICE_ID,
           (unsigned long)esp_random());

  mqtt.setKeepAlive(30);
  mqtt.setCleanSession(true);
  mqtt.setWill(topicStatus.c_str(), statusJson(false).c_str(), true, 1);

  Serial.printf("MQTT: connecting to %s:%d as %s\n", BROKER_HOST, BROKER_PORT,
                clientId);
  uint32_t t0 = millis();
  bool ok = mqtt.connect(clientId);
  Serial.printf("  connect -> %s (%lu ms, err %d, return code %d)\n",
                ok ? "ok" : "FAILED", (unsigned long)(millis() - t0),
                (int)mqtt.lastError(), (int)mqtt.returnCode());
  if (!ok) return;

  publishLogged(topicStatus, statusJson(true), true, 1);
  reportState();
  uint32_t t1 = millis();
  bool sub = mqtt.subscribe(topicCommand, 1);
  Serial.printf("  subscribe qos1 %s -> %s (%lu ms)\n", topicCommand.c_str(),
                sub ? "ok" : "FAILED", (unsigned long)(millis() - t1));
  // After "online": true is out, so the retained copy we get back is ours.
  bool subStatus = mqtt.subscribe(topicStatus, 1);
  Serial.printf("  subscribe qos1 %s -> %s\n", topicStatus.c_str(),
                subStatus ? "ok" : "FAILED");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nBedaya MQTT spike");

  String base = String(PREFIX) + "/" + DEVICE_ID + "/";
  topicStatus = base + "status";
  topicState = base + "state";
  topicTelemetry = base + "telemetry";
  topicCommand = base + "command";
  topicAck = base + "command/ack";

  connectWiFi();
  mqtt.begin(BROKER_HOST, BROKER_PORT, net);
  mqtt.onMessage(onMessage);
  connectMqtt();
}

void loop() {
  mqtt.loop();

  static uint32_t lastTry = 0;
  if (!mqtt.connected() && millis() - lastTry > 2000) {
    lastTry = millis();
    Serial.println("MQTT: not connected");
    connectWiFi();
    connectMqtt();
  }

  if (hasPendingCommand) {
    hasPendingCommand = false;
    handleCommand(pendingCommand);
  }

  if (staleOfflineSeen) {
    staleOfflineSeen = false;
    if (mqtt.connected()) {
      Serial.println("status: stale \"offline\" seen while connected, "
                     "publishing online again");
      publishLogged(topicStatus, statusJson(true), true, 1);
    }
  }

  static uint32_t lastTelemetry = 0;
  if (mqtt.connected() && millis() - lastTelemetry > 2000) {
    lastTelemetry = millis();
    JsonDocument doc;
    doc["uptime"] = millis() / 1000;
    doc["heap"] = ESP.getFreeHeap();
    doc["rssi"] = WiFi.RSSI();
    String out;
    serializeJson(doc, out);
    mqtt.publish(topicTelemetry, out, false, 0);
  }
}
