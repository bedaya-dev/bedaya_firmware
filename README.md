# Bedaya for Arduino

Make your ESP32 a Bedaya device. It shows up in any Bedaya app as
online or offline, with its firmware version, state and telemetry, and
it answers commands with acks.

This is the board side of [Bedaya](https://github.com/bedaya-dev/bedaya_mqtt).
The app side is the Dart package [`bedaya_mqtt`](https://pub.dev/packages/bedaya_mqtt).
Both follow the same MQTT contract
([`contract.yaml`](https://github.com/bedaya-dev/bedaya_mqtt/blob/main/contract/contract.yaml)),
so a board running this library works with any app built on it.

What the library does for you:

- **Online/offline status.** A retained status with a Last Will, so the
  app sees the board go offline even when it loses power. Every status
  carries the contract version and your firmware version.
- **Reconnect.** Exponential backoff (1 s to 30 s, with jitter), and
  `reconnectNow()` to skip the wait when the network comes back.
- **State.** The whole state, retained, after every connect and every
  change. Only the latest state is kept while offline.
- **Telemetry.** Readings, sent only while connected (an old reading
  replayed later would look current).
- **Commands with acks.** Every command gets an ack, also unknown and
  failed ones. Duplicates (QoS 1 can deliver twice) are ignored. State
  is published before the ack, so the app sees the new state when the
  command succeeds.
- **Any network.** You connect the network and pass an Arduino `Client`:
  `WiFiClient`, `WiFiClientSecure` for TLS, `EthernetClient`, ...

Boards: **ESP32** (tested on an ESP32-D0WD-V3). More boards later.

## Install

**Arduino IDE:** Library Manager, search for `Bedaya`, install. It asks
to install the dependencies too (`MQTT` by Joel Gaehwiler and
`ArduinoJson`): say yes.

**PlatformIO:**

```ini
lib_deps = bedaya-dev/Bedaya@^0.1.0
```

## Quick start

```cpp
#include <WiFi.h>
#include <Bedaya.h>

const int RELAY_PIN = 2;

WiFiClient net;
Bedaya bedaya(net, "lamp");  // the device id

void setup() {
  pinMode(RELAY_PIN, OUTPUT);
  WiFi.begin("your-wifi", "your-password");  // the sketch owns Wi-Fi
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { bedaya.reconnectNow(); },
               ARDUINO_EVENT_WIFI_STA_GOT_IP);

  bedaya.setFirmwareVersion("1.0.0");
  bedaya.state().set("relay", false);

  bedaya.onCommand([](BedayaCommand &c) {
    if (c.is("relay")) {
      bool on = c.flag("on");
      digitalWrite(RELAY_PIN, on);
      bedaya.state().set("relay", on);
      bedaya.reportState();  // state first ...
      c.ack();               // ... then the ack
    } else {
      c.fail("unknown command");
    }
  });

  bedaya.begin("your-broker", 1883);
}

void loop() {
  bedaya.loop();  // connect, reconnect, receive, answer

  if (bedaya.every(2000)) {
    bedaya.telemetry().set("rssi", WiFi.RSSI());
    bedaya.sendTelemetry();
  }
}
```

Call `bedaya.loop()` often and don't block `loop()` with long
`delay()`s: commands are handled inside it.

**Public brokers are shared.** If you try this on `broker.hivemq.com`,
anyone can see your device and switch it. Use a unique device id or
`bedaya.setPrefix("your-name")`, and your own broker for anything real.

## Examples

| Example | What it shows |
|---|---|
| [Relay](examples/Relay/Relay.ino) | A relay (or the built-in LED) you switch from an app. State and acks. |
| [Telemetry](examples/Telemetry/Telemetry.ino) | A sensor that sends readings every 2 s and has no commands. |
| [TLS](examples/TLS/TLS.ino) | The relay over TLS on port 8883, checking the broker's certificate. |

## API

### Setup (before `begin`)

| Call | |
|---|---|
| `Bedaya(Client &net, const char *deviceId, int bufferSize = 1024)` | The device id: not empty, no `/`, `+` or `#`. `bufferSize` is the largest MQTT message in or out. |
| `setFirmwareVersion("1.0.0")` | Sent in every status as `fw`. |
| `setPrefix("bedaya")` | Topic prefix. Default `bedaya`; `""` for none. Must match the app. |
| `setCredentials(user, pass)` | Broker username and password. |
| `setBackoff(BedayaBackoff{...})` | Reconnect delays: `initialMs`, `maxMs`, `multiplier`, `jitter`. |
| `setDebug(Serial)` | Log what happens to any `Print`. |
| `onCommand(handler)` | Called from `loop()` with a `BedayaCommand &`. |

### Running

| Call | |
|---|---|
| `begin(host, port = 1883)` | Start. The first connect try happens in the next `loop()`. `false` if the device id or prefix is invalid. |
| `loop()` | Call it in every `loop()`. |
| `connected()` | Connected to the broker right now. |
| `reconnectNow()` | Connect at the next `loop()` instead of waiting for the backoff. Safe to call from a Wi-Fi event. |
| `end()` | Publish `online: false` and disconnect cleanly. |
| `every(ms)` | `true` once every `ms` milliseconds (the first call too). Up to 4 different intervals; calls with the same `ms` share one timer. |

### State and telemetry

```cpp
bedaya.state().set("relay", true);    // bool, numbers, text
bedaya.reportState();                 // publishes the whole state (retained)

bedaya.telemetry().set("temp", 21.5);
bedaya.sendTelemetry();               // dropped while offline
```

Both also have `remove(key)`, `clear()` and `isEmpty()`. `doc()` gives
the ArduinoJson document for nested values.

### Commands

| Call | |
|---|---|
| `c.is("relay")`, `c.name()`, `c.id()` | Which command. |
| `c.has("on")` | The param is there. |
| `c.flag("on")`, `c.number("level")`, `c.text("mode")` | Read a param, with an optional fallback. |
| `c.params()` | All params as a `JsonObjectConst`. |
| `c.ack()` | Success. |
| `c.fail("why")` | Failure, with an error the app shows. |

A command the handler doesn't answer gets `ok: false, "command not
answered"`. A command without a handler gets `"unknown command"`.

## Topics

All under `{prefix}/{deviceId}/`, prefix `bedaya` by default:

| Topic | QoS | Retained | Payload |
|---|---|---|---|
| `status` | 1 | yes | `{"online": true, "v": 1, "fw": "1.0.0"}` (also the Last Will, with `false`) |
| `state` | 1 | yes | your whole state, e.g. `{"relay": true}` |
| `telemetry` | 0 | no | your readings, e.g. `{"temp": 21.5}` |
| `command` | 1 | | `{"id": "...", "name": "relay", "params": {"on": true}}` (from the app) |
| `command/ack` | 1 | | `{"id": "...", "ok": true}` or `{"id": "...", "ok": false, "error": "..."}` |

## TLS

The library does nothing special for TLS: pass a `WiFiClientSecure`.

```cpp
#include <WiFiClientSecure.h>

WiFiClientSecure net;
Bedaya bedaya(net, "lamp");

void setup() {
  net.setCACert(ROOT_CA);       // the root CA that signed your broker's certificate
  net.setHandshakeTimeout(10);  // seconds; see below
  // ...
  bedaya.begin("your-broker", 8883);
}
```

- **Always set the CA.** `setInsecure()` encrypts but doesn't check who
  is on the other side, so anyone can pretend to be your broker.
- **Set the handshake timeout.** The ESP32 default is 120 s: a broker
  that stalls mid-handshake would block `loop()` that long.
- To find your broker's root CA:
  `openssl s_client -connect your.broker:8883 -showcerts`, and take the
  last certificate.
- TLS costs about 36 KB of heap while connected, and a TLS connect
  takes about 1-2 s.
- A rejected certificate and a missing network look the same to the
  library (the connect fails). `net.lastError(buf, len)` tells you why.

## Timing

`loop()` returns at once almost always. It waits only:

- for the broker's PUBACK after a QoS 1 publish (status, state, ack):
  tens of milliseconds on a LAN;
- during a connect try: the TCP connect (and TLS handshake) plus the
  broker's CONNACK, at most once per backoff wait.

## License

BSD-3-Clause. See [LICENSE](LICENSE).
