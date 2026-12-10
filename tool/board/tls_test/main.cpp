// Test sketch: TLS against the local broker (tool/broker.sh, port 8883)
// with the dev CA from tool/tls/make-certs.sh (ca_cert.h).
//
//   g   good CA (the dev CA): must connect
//   b   wrong CA (Amazon Root CA 1): must be refused, never connect
//   s   status: heap now and lowest heap so far
//
// Upload: cd tool/board && PLATFORMIO_SRC_DIR=tls_test pio run -t upload
#include <Arduino.h>
#include <Bedaya.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "ca_cert.h"  // BROKER_CA_CERT, from tool/tls/out (-I in platformio.ini)

static const char WRONG_CA[] = R"PEM(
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

WiFiClientSecure net;
Bedaya bedaya(net, "lamp-tls");

void printStatus() {
  Serial.printf("[test] mqtt=%s heap=%lu min_heap=%lu uptime=%lus\n",
                bedaya.connected() ? "up" : "down",
                (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getMinFreeHeap(),
                (unsigned long)(millis() / 1000));
}

void useCa(const char *ca, const char *name) {
  Serial.printf("[test] CA = %s, reconnecting\n", name);
  bedaya.end();
  net.setCACert(ca);
  bedaya.begin(BROKER_HOST, 8883);
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { bedaya.reconnectNow(); },
               ARDUINO_EVENT_WIFI_STA_GOT_IP);

  net.setCACert(BROKER_CA_CERT);
  net.setHandshakeTimeout(10);

  bedaya.setDebug(Serial);
  bedaya.setFirmwareVersion("tls-test-1");
  bedaya.state().set("relay", false);
  bedaya.onCommand([](BedayaCommand &c) {
    if (c.is("relay") && c.has("on")) {
      bedaya.state().set("relay", c.flag("on"));
      bedaya.reportState();
      c.ack();
    } else {
      c.fail("unknown command");
    }
  });
  bedaya.begin(BROKER_HOST, 8883);
}

void loop() {
  while (Serial.available()) {
    switch (Serial.read()) {
      case 'g': useCa(BROKER_CA_CERT, "dev CA (good)"); break;
      case 'b': useCa(WRONG_CA, "Amazon Root CA 1 (wrong)"); break;
      case 's': printStatus(); break;
      default: break;
    }
  }
  static uint32_t worst = 0;
  uint32_t t0 = millis();
  bedaya.loop();
  uint32_t took = millis() - t0;
  if (took > worst) {
    worst = took;
    Serial.printf("[test] slowest bedaya.loop() so far: %lu ms\n",
                  (unsigned long)worst);
  }
}
