// A relay you can switch from any Bedaya app.
//
// The board reports {"relay": true/false} as its state and answers the
// "relay" command ({"on": true}) with an ack. Without a relay module, the
// ESP32's built-in LED (GPIO 2) shows the position.
//
// Try it with the Dart controller from bedaya_mqtt:
//   dart run example/controller.dart lamp bedaya <broker-ip>:1883
//
// The default broker, broker.hivemq.com, is public and shared: anyone
// can see and switch a device called "lamp". Use your own broker, or at
// least a unique device id or bedaya.setPrefix("your-name").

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

const int RELAY_PIN = 2;

WiFiClient net;
Bedaya bedaya(net, "lamp");
bool relayOn = false;

void setRelay(bool on) {
  relayOn = on;
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);
  bedaya.state().set("relay", on);
  bedaya.reportState();  // the state first ...
}

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);

  // The sketch owns Wi-Fi. No waiting here: bedaya.loop() connects to
  // the broker as soon as the network is up, and again after a drop.
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  // When the network comes back, connect at once instead of waiting for
  // the rest of the reconnect backoff (up to 30 s).
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { bedaya.reconnectNow(); },
               ARDUINO_EVENT_WIFI_STA_GOT_IP);

  bedaya.setDebug(Serial);
  bedaya.setFirmwareVersion("1.0.0");
  bedaya.state().set("relay", relayOn);  // reported on every connect

  bedaya.onCommand([](BedayaCommand &c) {
    if (c.is("relay")) {
      if (!c.has("on")) {
        c.fail("missing param: on");
        return;
      }
      setRelay(c.flag("on"));
      c.ack();  // ... then the ack
    } else {
      c.fail("unknown command");
    }
  });

  bedaya.begin(BROKER_HOST, BROKER_PORT);
}

void loop() {
  bedaya.loop();  // reconnect, receive, answer; never waits long
}
