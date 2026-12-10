// A sensor board: sends readings every 2 seconds and has no relay.
//
// Telemetry is QoS 0 and not retained, and it is dropped while offline:
// a reading replayed later would look current. This board has no state
// to report, and it answers every command with ok=false.

#include <WiFi.h>
#include <Bedaya.h>

#ifndef WIFI_SSID
#define WIFI_SSID "your-wifi-name"
#define WIFI_PASS "your-wifi-password"
#endif
#ifndef BROKER_HOST
#define BROKER_HOST "broker.hivemq.com"
#define BROKER_PORT 1883
#endif

WiFiClient net;
Bedaya bedaya(net, "sensor1");

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  // When the network comes back, connect at once instead of waiting for
  // the rest of the reconnect backoff (up to 30 s).
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { bedaya.reconnectNow(); },
               ARDUINO_EVENT_WIFI_STA_GOT_IP);

  bedaya.setDebug(Serial);
  bedaya.setFirmwareVersion("1.0.0");
  bedaya.onCommand([](BedayaCommand &c) { c.fail("unknown command"); });
  bedaya.begin(BROKER_HOST, BROKER_PORT);
}

void loop() {
  bedaya.loop();

  if (bedaya.every(2000)) {
    // Replace these with real sensors.
    bedaya.telemetry()
        .set("uptime", millis() / 1000)
        .set("heap", ESP.getFreeHeap())
        .set("rssi", WiFi.RSSI());
    bedaya.sendTelemetry();
  }
}
