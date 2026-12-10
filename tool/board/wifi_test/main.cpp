// Test sketch: the Relay example plus serial commands that break the
// network on purpose, to check that the library recovers by itself.
//
//   w   Wi-Fi off for 30 s, then back on
//   W   Wi-Fi off for 60 s (longer than 1.5 × keepAlive: the Last Will fires)
//   e   bedaya.end(): clean offline, no Last Will
//   b   bedaya.begin() again after e
//   s   print the status line now
//
// Upload: cd tool/board && PLATFORMIO_SRC_DIR=wifi_test pio run -t upload
// Wi-Fi and broker come from spikes/mqtt/src/secrets.h (-include).
#include <Arduino.h>
#include <Bedaya.h>
#include <WiFi.h>

WiFiClient net;
Bedaya bedaya(net, "lamp");
bool relayOn = false;
uint32_t wifiBackAt = 0;  // 0 = Wi-Fi not held off

void printStatus() {
  Serial.printf("[test] wifi=%s mqtt=%s heap=%lu uptime=%lus\n",
                WiFi.status() == WL_CONNECTED ? "up" : "down",
                bedaya.connected() ? "up" : "down", (unsigned long)ESP.getFreeHeap(),
                (unsigned long)(millis() / 1000));
}

void dropWifi(uint32_t seconds) {
  Serial.printf("[test] Wi-Fi OFF for %lu s\n", (unsigned long)seconds);
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false);
  wifiBackAt = millis() + seconds * 1000;
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'w': dropWifi(30); break;
      case 'W': dropWifi(60); break;
      case 'e':
        Serial.println("[test] end()");
        bedaya.end();
        break;
      case 'b':
        Serial.println("[test] begin()");
        bedaya.begin(BROKER_HOST, BROKER_PORT);
        break;
      case 's': printStatus(); break;
      default: break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(2, OUTPUT);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.onEvent(
      [](WiFiEvent_t, WiFiEventInfo_t) {
        Serial.println("[test] got IP -> reconnectNow()");
        bedaya.reconnectNow();
      },
      ARDUINO_EVENT_WIFI_STA_GOT_IP);

  bedaya.setDebug(Serial);
  bedaya.setFirmwareVersion("wifi-test-2");
  bedaya.state().set("relay", relayOn);
  bedaya.onCommand([](BedayaCommand &c) {
    if (c.is("relay") && c.has("on")) {
      relayOn = c.flag("on");
      digitalWrite(2, relayOn);
      bedaya.state().set("relay", relayOn);
      bedaya.reportState();
      c.ack();
    } else {
      c.fail("unknown command");
    }
  });
  bedaya.begin(BROKER_HOST, BROKER_PORT);
}

void loop() {
  handleSerial();
  if (wifiBackAt != 0 && (int32_t)(millis() - wifiBackAt) >= 0) {
    wifiBackAt = 0;
    Serial.println("[test] Wi-Fi ON again");
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }

  // Measure how long loop() takes while the network is down.
  static uint32_t worst = 0;
  uint32_t t0 = millis();
  bedaya.loop();
  uint32_t took = millis() - t0;
  if (took > worst) {
    worst = took;
    Serial.printf("[test] slowest bedaya.loop() so far: %lu ms\n",
                  (unsigned long)worst);
  }

  if (bedaya.every(5000)) printStatus();
}
