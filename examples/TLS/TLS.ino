// A relay over TLS (port 8883): the connection to the broker is
// encrypted, and the board checks the broker's certificate, so nobody on
// the network can read the messages or pretend to be the broker.
//
// The library does nothing special for TLS: you pass a WiFiClientSecure
// instead of a WiFiClient. What you must give it is the root CA that
// signed your broker's certificate.
//
// This sketch uses the public HiveMQ broker (broker.hivemq.com:8883),
// whose certificate chains to "Amazon Root CA 1" (below). For your own
// broker, put its CA here instead. To find it:
//   openssl s_client -connect your.broker:8883 -showcerts
// and take the last certificate of the chain (the root).
//
// A public broker is public: anyone can see and switch this device.
// Change the device id, and use your own broker for anything real.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Bedaya.h>

#ifndef WIFI_SSID
#define WIFI_SSID "your-wifi-name"
#define WIFI_PASS "your-wifi-password"
#endif
#ifndef TLS_BROKER_HOST
#define TLS_BROKER_HOST "broker.hivemq.com"
#define TLS_BROKER_PORT 8883
#endif

// Amazon Root CA 1 (valid until 2038).
static const char ROOT_CA[] = R"PEM(
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
)PEM";

const int RELAY_PIN = 2;

WiFiClientSecure net;
Bedaya bedaya(net, "bedaya-tls-demo-lamp");  // change it: public broker
bool relayOn = false;

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { bedaya.reconnectNow(); },
               ARDUINO_EVENT_WIFI_STA_GOT_IP);

  net.setCACert(ROOT_CA);
  // The default is 120 s: a broker that stops answering mid-handshake
  // would block bedaya.loop() that long. 10 s is plenty.
  net.setHandshakeTimeout(10);

  bedaya.setDebug(Serial);
  bedaya.setFirmwareVersion("1.0.0");
  bedaya.state().set("relay", relayOn);
  bedaya.onCommand([](BedayaCommand &c) {
    if (c.is("relay") && c.has("on")) {
      relayOn = c.flag("on");
      digitalWrite(RELAY_PIN, relayOn ? HIGH : LOW);
      bedaya.state().set("relay", relayOn);
      bedaya.reportState();  // the state first ...
      c.ack();               // ... then the ack
    } else {
      c.fail("unknown command");
    }
  });
  bedaya.begin(TLS_BROKER_HOST, TLS_BROKER_PORT);
}

void loop() {
  bedaya.loop();
}
