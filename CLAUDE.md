# bedaya_firmware

Context for AI assistants working on this project. Decisions below were
made in a planning session; follow them unless the user changes them.

## What this is

The **board side** of Bedaya: an Arduino library (C++) that lets an ESP32
(and later other boards) speak the Bedaya MQTT contract. It is the twin of
the Dart package `bedaya_mqtt` (`../bedaya_mqtt`, on pub.dev), which is
the app side. Free, open source, BSD-3 like the Dart package.

A board running this library shows up in any Bedaya app: online/offline,
telemetry, state, commands with acks, firmware version.

**The contract is the spec:** `../bedaya_mqtt/contract/contract.yaml`
(version 1). Everything this library sends must match it. When the
contract and this file disagree, the contract wins; tell the user.

## Key decisions

1. **Arduino framework**, one library for Arduino IDE, PlatformIO and
   arduino-cli. Published to the Arduino Library Manager
   (`library.properties`) and the PlatformIO Registry (`library.json`)
   from the same repo.
2. **First board: ESP32** (the user has one). ESP8266, Pico W, UNO R4 WiFi
   later. **AVR boards (UNO, Nano) are not supported**: no Wi-Fi, 2 KB RAM.
3. **The library never touches Wi-Fi.** The user connects the network and
   passes an Arduino `Client&` (`WiFiClient`, `WiFiClientSecure` for TLS,
   `EthernetClient`, ...). That is what makes it work on every board.
4. **Core / adapter split** (same idea as `transport/` in Dart):
   - `src/core/`: plain C++, **no `Arduino.h`**. Topics, payloads (JSON),
     backoff math, command parsing, duplicate-command filter. Unit-tested
     on the PC (PlatformIO `native`), no board needed.
   - `src/Bedaya.h/.cpp`: the Arduino adapter: `Client&`, `millis()`, the
     MQTT library. Thin.
   - Later an ESP-IDF adapter can reuse the core.
5. **MQTT library: `arduino-mqtt` (256dpi, `MQTTClient`)**, not
   PubSubClient: the contract needs **QoS 1 publishes** (status, state,
   ack) and PubSubClient publishes QoS 0 only. To verify in step 1:
   QoS 1 publish, retained Last Will with QoS 1, buffer size, MQTT 3.1.1.
6. **JSON: ArduinoJson 7.** Works without Arduino, so the core can use it
   in native tests.
7. **C++11 is the floor** for the public headers. `std::function`
   callbacks are fine (all supported boards are 32-bit).
8. **Non-blocking.** `bedaya.loop()` in the sketch's `loop()` does
   everything (reconnect with backoff, receive). Nothing in the library
   calls `delay()` or waits for the network.
9. **Configurable topic prefix**, default `bedaya`, never hardcoded (same
   rule as the Dart package).

## Target usage

```cpp
#include <WiFi.h>
#include <Bedaya.h>

WiFiClient net;
Bedaya bedaya(net, "lamp");          // device id

void setup() {
  WiFi.begin("ssid", "pass");        // the sketch owns Wi-Fi
  bedaya.setFirmwareVersion("1.0.0");
  bedaya.onCommand([](BedayaCommand& c) {
    if (c.is("relay")) {
      bool on = c.flag("on");
      digitalWrite(RELAY_PIN, on);
      bedaya.state().set("relay", on);
      bedaya.reportState();           // state first ...
      c.ack();                        // ... then the ack
    } else {
      c.fail("unknown command");
    }
  });
  bedaya.begin("broker.hivemq.com", 1883);
}

void loop() {
  bedaya.loop();                      // reconnect, receive; never blocks
  if (bedaya.every(2000)) {
    bedaya.telemetry().set("temp", readTemp());
    bedaya.sendTelemetry();
  }
}
```

The names above are a draft; settle them in step 2.

## What the library does for the user (from the contract)

- **Status** `{prefix}/{id}/status`, QoS 1, retained:
  `{"online": true, "v": 1, "fw": "..."}` on every connect; the same with
  `"online": false` as the **Last Will**; and published before a clean
  `bedaya.end()`. All three carry `v` and `fw`.
- **State** `{prefix}/{id}/state`, QoS 1, retained: the **whole** state
  each time. Reported once after every connect and after every change.
  While offline only the **latest** state is kept (one slot, not a queue)
  and sent after the reconnect.
- **Telemetry** `{prefix}/{id}/telemetry`, QoS 0, not retained. Dropped
  while offline (a replayed reading looks current).
- **Commands** `{prefix}/{id}/command`: parse `id`, `name`, `params`.
  Ignore an `id` already handled (QoS 1 can deliver twice): remember the
  last few ids.
- **Ack** `{prefix}/{id}/command/ack`, QoS 1: `{"id", "ok", "error"?}`.
  Every command gets one, also unknown or failed ones. Not queued while
  offline (the controller's `send()` gives up after 10 s anyway).
- **Connection:** MQTT 3.1.1, clean session, keepAlive 30 s, client id
  unique per connection (default `bedaya-{id}-{random hex}`), reconnect
  with backoff 1 s → 30 s with jitter, like `ReconnectPolicy` in Dart.

## Planned structure

```
bedaya_firmware/
├── library.properties        # Arduino Library Manager
├── library.json              # PlatformIO Registry
├── platformio.ini            # native tests + ESP32 example builds
├── README.md
├── CHANGELOG.md
├── LICENSE                   # BSD-3, same as bedaya_mqtt
├── src/
│   ├── Bedaya.h              # public API (the only header users include)
│   ├── Bedaya.cpp            # Arduino adapter: Client&, millis, MQTTClient
│   └── core/                 # no Arduino.h
│       ├── topics.h/.cpp     # prefix + id + topic names
│       ├── payloads.h/.cpp   # status, ack, command parsing (ArduinoJson)
│       ├── backoff.h/.cpp    # delay for attempt n, jitter, max
│       └── seen_ids.h/.cpp   # last N command ids
├── examples/
│   ├── Relay/Relay.ino       # the target usage above
│   └── Telemetry/Telemetry.ino
└── test/
    └── native/               # Unity tests for src/core, run on the PC
```

## How to check it works

1. **Unit tests on the PC:** `pio test -e native` for `src/core`.
2. **Real board against a real broker:** the local Mosquitto from
   `../bedaya_mqtt/tool/mosquitto.sh start` (TCP 18830), and the Dart
   controller from `../bedaya_mqtt/example/controller.dart` as the other
   side: it must see online + `fw`, telemetry, state, and get acks.
   Unplug the board: the Last Will must arrive with `v` and `fw`.
3. Later, maybe: Wokwi (ESP32 simulator) in CI.

## Build order

0. **Setup:** install PlatformIO Core (`pipx install platformio`, or the
   VS Code extension), check the ESP32 builds and uploads a blink sketch.
1. **Spike:** a raw sketch with `arduino-mqtt` that connects, sets a
   retained QoS 1 Last Will and publishes a QoS 1 status. Confirms
   decision 5 before building on it.
2. **`src/core/` + native tests:** topics, payloads, backoff, seen ids.
   Settle the public API names.
3. **`Bedaya` adapter:** connect, status + Last Will, telemetry, state,
   commands + ack, non-blocking reconnect.
4. **Examples + check against the Dart controller** on the real ESP32.
5. **TLS** (`WiFiClientSecure` + CA), then **release 0.1.0**: README,
   `library.properties`, `library.json`, Library Manager + PlatformIO.
6. Later: more boards, OTA updates (signed), ESP-IDF adapter.

## Done: step 0 (setup)

- Board: **ESP32-D0WD-V3 rev 3.1**, dual core 240 MHz, 4 MB flash,
  40 MHz crystal, CP2102 USB-serial on `/dev/ttyUSB0`. PlatformIO
  `board = esp32dev`. (esptool warned about a 15 MHz crystal; it is
  40 MHz, the warning was noise.)
- PlatformIO Core 6.2.0 via pipx (`~/.local/bin/pio`). The first build
  downloads ~5 GB; `/home` was full once (cleared caches).
- `spikes/blink/`: blinks GPIO 2 and prints chip info at 115200. Built,
  uploaded and read back over serial: works.
- The user is in `dialout`, but processes started by the old systemd user
  manager don't have it until a reboot. Until then run serial commands as
  `sg dialout -c "pio run -t upload"`.
- Reading serial without a terminal: pyserial from the PlatformIO venv
  (`~/.local/share/pipx/venvs/platformio/bin/python`).

## Step 1 (spike, in progress): `spikes/mqtt/`

- `arduino-mqtt` 2.5.x API confirmed from its header: `setWill(topic,
  payload, retained, qos)`, `publish(topic, payload, retained, qos)`,
  `subscribe(topic, qos)`, `setKeepAlive`, `setCleanSession`,
  `MQTTClient(bufSize)`, `lastError()`, `returnCode()`.
- **Design rule from its README:** never `publish` QoS > 0 (or
  subscribe) inside the message callback: it can deadlock. The callback
  only copies the command; `bedaya.loop()` calls the user's `onCommand`.
- `connect()` and QoS 1 `publish()` block (until CONNACK / PUBACK, up to
  `setTimeout`). The spike measures how long; decide in step 2 whether
  `loop()` stays "never blocks" or "blocks at most ~1 s".
- Flash 74% of the default 1.25 MB app partition (Wi-Fi stack is most of
  it). OTA later needs a partition plan.
- Broker for the board: `tool/broker.sh start` (anonymous, bound to the
  LAN IP; bedaya_mqtt's broker is localhost-only). Watch with
  `tool/broker.sh watch`.
- Wi-Fi + broker IP go in `spikes/mqtt/src/secrets.h` (git-ignored; copy
  `secrets.example.h`).
- **Status (2026-12-02):** uploaded to the board. It stops at
  `Wi-Fi: connecting to your-wifi-name...` because `secrets.h` still has
  the example values. The user fills in the Wi-Fi (2.4 GHz). Never ask for
  the password in chat. Then upload again and check:
  1. serial: Wi-Fi + MQTT connect, timings, no drops over a few minutes;
  2. `tool/broker.sh watch`: status `{"online":true,"v":1,"fw":"spike-0.1"}`,
     state, telemetry every 2 s;
  3. relay command (`dart run ../bedaya_mqtt/example/controller.dart spike1
     bedaya 192.168.1.25:1883`): state arrives before the ack;
  4. reset the board abruptly: Last Will with `v`/`fw` after ~45 s.
- The broker (`tool/broker.sh start`) has been started on 192.168.1.25:1883.
- Upload sometimes fails with "Failed to start stub flasher". Just run it
  again (it worked on the second try).
- Reading serial: `spikes/` has no script yet. Use pyserial from the
  PlatformIO venv under `sg dialout`, opening the port with `dtr=False,
  rts=False` and pulsing `rts` to reset. Output without a newline (the
  Wi-Fi dots) only shows up once a newline arrives.
- Lesson for step 2: the spike's `connectWiFi()` blocks forever when the
  network is missing. The library must never do this (decision 3).

### Step 1 results (2026-12-03)

- Checked on the board against `tool/broker.sh`: status online + `fw`,
  state, telemetry every 2 s, Last Will with `v`/`fw`, and 5 relay
  commands from the Dart controller: **state arrives before the ack**
  every time. QoS 1 publish ~50-80 ms, connect ~85 ms on the LAN.
- **Stale Last Will (design rule for step 3):** after a quick reset the
  board is back (new client id, `online: true`) before the broker notices
  the old connection is dead; ~45 s later the old Will overwrites the
  retained status with `online: false`. Fix, tested in
  `spikes/mqtt` (fw `spike-0.2`): the device also subscribes to its own
  `status`; seeing `online: false` while connected sets a flag and
  `loop()` republishes `online: true`. The library must unsubscribe from
  `status` before the clean `end()` publishes its own offline. Worth a
  note in the contract in `bedaya_mqtt`.
- USB: the cable/port dropped once (kernel `status: -71`, the board
  rebooted). Re-plugging fixed it; try another cable if it returns.
- Full explanation with diagrams (Arabic): `docs/how-it-works.md`. Keep
  it updated when the design changes.

## Open

- Check the name `Bedaya` is free in the Arduino Library Manager and the
  PlatformIO Registry before the first release.
- GitHub repo: `bedaya-dev/bedaya_firmware` (the user creates it).

## Language

The user prefers Egyptian Arabic for explanations, with English technical
terms and English code. Keep explanations simple and step by step.
The user may write in English; still answer in Arabic. Mixed
Arabic/English lines must read right-to-left: in Markdown files wrap
Arabic prose in `<div dir="rtl">` and keep diagrams and code blocks
outside it (left-to-right). In chat replies HTML shows as raw text;
the chat sets each paragraph's direction from its first letter, so start
every line with an Arabic word and avoid `-` / `1.` lists.
