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

## Step 2 (in progress, 2026-12-09): `src/core/` + native tests

- Done: `src/core/` (namespace `bedaya`, `std::string`, ArduinoJson 7,
  no `Arduino.h`) and `test/native/test_*/` (Unity). `pio test -e
  native` from the repo root: 36 tests pass, no warnings, `-std=c++11`.
  - `topics`: `Topics(prefix, id)` builds the 5 topics; `kindOf(topic)`
    → Command / Status / Other; `validDeviceId`, `validPrefix` (empty
    prefix = no prefix, same rule as Dart `_checkPrefix`).
  - `payloads`: `statusJson(online, fw)` (fw left out when empty),
    `ackJson(id, ok, error)`, `isOfflineStatus()` (stale-Will fix),
    `parseCommand()` → `Ok` / `Invalid` (has id: ack ok=false with
    `error`) / `NoId` (ignore). Takes a length: MQTT payloads may lack
    a `'\0'`.
  - `backoff`: `backoffDelayMs(attempt, random, policy)`, same math as
    Dart `ReconnectPolicy.delayFor` (1 s ×2 → 30 s, ±20%); the caller
    passes the random number (`esp_random()` on the board).
  - `seen_ids`: `SeenIds`, last 8 command ids. A duplicate is ignored
    (no second ack); the contract allows this.
- **`relay` is optional** (contract changed in `bedaya_mqtt`, not yet
  committed there, 2026-12-09): a well-known command; boards with a
  relay use `relay` / `{"on": bool}` / state key `relay`, boards without
  one leave it out and ack it `ok: false`. The library does not handle
  `relay` itself: the sketch does, like any command.
- **API names locked (2026-12-09)** with the user: `Bedaya(net, id)`,
  `setFirmwareVersion`, `onCommand` + `BedayaCommand` (`is`, `has`,
  `flag`, `number`, `text`, `ack`, `fail`), `begin`, `loop`, `end`,
  `connected`, `state().set(...)` + `reportState()`,
  `telemetry().set(...)` + `sendTelemetry()`, `every(ms)`. Extras:
  `setPrefix`, `setCredentials`, `setBackoff(BedayaBackoff)`,
  `setDebug(Serial)`, `reconnectNow()` (added 2026-12-10).
- The core namespace is **`bedaya_core`**, not `bedaya`: a namespace
  `bedaya` clashes with the sketch's `Bedaya bedaya(...)` object.

## Step 3 (in progress, 2026-12-09): the `Bedaya` adapter

- Written: `src/Bedaya.h/.cpp`, `examples/Relay`, `examples/Telemetry`,
  `library.json` (0.0.1, deps MQTT + ArduinoJson). Both examples build
  for `esp32dev` with `-Wall -Wextra`, no warnings (flash ~75%).
- Behaviour: first connect try in the first `loop()` after `begin()`;
  backoff after each failure and after a drop; on connect: status
  online, state (if not empty), subscribe command, subscribe status.
  Callback only queues (max 4 commands) or sets the stale-offline flag;
  `loop()` handles one command per call. Unanswered command → library
  sends `ok:false, "command not answered"`. `sendAck` flushes a pending
  state first (state before ack). `end()` unsubscribes status, publishes
  offline, disconnects.
- **Blocking (decision from step 1):** `loop()` is ~0 ms normally; a
  QoS 1 publish waits for PUBACK (~50-100 ms LAN); a connect attempt
  can wait for TCP connect + CONNACK (timeout 2 s + the Client's own),
  at most once per backoff wait. Documented, not "never blocks".
- Build check without a board: `pio ci examples/Relay --lib . --exclude
  spikes --exclude test --exclude tool --exclude .pio --exclude docs
  --board esp32dev -O "lib_deps=256dpi/MQTT@^2.5.2,
  bblanchon/ArduinoJson@^7.4.2"`.
- On the board: `tool/board/` (symlinks the repo, `-include`s
  `spikes/mqtt/src/secrets.h`): `cd tool/board && sg dialout -c "pio
  run -t upload"`.

### Step 3 results on the board (2026-12-09)

All checked on the ESP32 against `tool/broker.sh`:
- Boot: Wi-Fi not up yet → `err -3`, backoff ~1.1 s, 2.3 s, 4.7 s, then
  connected (~8 s after boot). Status online + `fw`, state retained.
- Relay from the Dart controller (3 commands): state before ack every
  time. Command → state 60-280 ms.
- `mosquitto_pub`: duplicate id handled once; unknown → `ok:false
  "unknown command"`; no params → `"missing param: on"` (sketch);
  `params: true` → `"params must be an object"`; no name →
  `"missing name"`; no id / not JSON → ignored.
- Quick reset: the old Will arrives **at the moment** of the new
  connect (lwip seems to reuse the TCP source port, so the broker drops
  the old connection at once); the stale-offline fix republishes online
  in the same loop. Final retained status: online.
- Broker restart: Mosquitto publishes the clients' Wills on shutdown;
  the board saw it, lost the connection, reconnected in 0.8 s, and
  republished status + state (the broker has no persistence).
- Board held in reset 55 s: Last Will `{"online":false,"v":1,"fw":...}`
  after 37 s; back online ~9 s after release.
- Telemetry example: every 2 s, no state, heap steady (229260).
- Seen once: right after Wi-Fi comes up, a CONNACK or PUBACK can miss
  the 2 s timeout (`err -9`); the connection is dropped and the next try
  (~1 s) works. Not a library bug; watch it on slower networks.
- The board now runs the Telemetry example (`sensor1`).
- Wi-Fi drop + `end()`/`begin()` tested 2026-12-10 with
  `tool/board/wifi_test/` (serial: `w` 30 s off, `W` 60 s off, `e`
  end, `b` begin, `s` status; `PLATFORMIO_SRC_DIR=wifi_test pio run -t
  upload`):
  - drop noticed at once (`connection lost`), retries with backoff
    (1, 2, 3, 9, 19 s ...), heap steady (~230 KB);
  - 60 s off: Last Will after ~43 s; 30 s off: Will after ~42 s (the old
    TCP connection is dead even though Wi-Fi came back);
  - back online 4-30 s after Wi-Fi returns: **the backoff wait is the
    cost** (it may be at 30 s). Fixed with **`bedaya.reconnectNow()`**
    (like Dart): sets a volatile flag (safe from the Wi-Fi event task);
    the next `loop()` connects at once and a failure restarts the
    backoff at 1 s. The examples call it on
    `ARDUINO_EVENT_WIFI_STA_GOT_IP`. Tested: 60 s drop, got IP 3.7 s
    after Wi-Fi on (association + DHCP), MQTT connected 0.2 s later
    (without it the next try was 25 s later); boot connect also faster;
  - `end()`: board publishes `online:false` itself; `begin()`: online +
    state again;
  - slowest `bedaya.loop()`: 439 ms (a connect + its publishes).
- Serial logs from the board can start with a NUL byte: use `grep -a`.

## Step 5a: TLS (done 2026-12-10)

- **No library change needed:** the sketch passes a `WiFiClientSecure`
  with `setCACert(...)`. Must also call `net.setHandshakeTimeout(10)`:
  the ESP32 default is **120 s**, which would block `loop()` that long
  if a broker stalls mid-handshake.
- `examples/TLS`: public `broker.hivemq.com:8883`, CA **Amazon Root CA
  1** (the HiveMQ chain, checked with `openssl s_client`), relay logic.
  Macros `TLS_BROKER_HOST/PORT` (not `BROKER_HOST`, so the dev
  `secrets.h` only gives it Wi-Fi). Tested over the internet: connect
  ~2 s (handshake), relay command → state → ack.
- Local TLS broker: `tool/tls/make-certs.sh` → `tool/tls/out/`
  (git-ignored; EC P-256 CA + server cert with the LAN IP in the SAN;
  `ca_cert.h` for sketches). `tool/broker.sh start` adds TLS on 8883
  when the certs exist (`tool/mosquitto-lan-tls.conf`); 1883 stays.
- `tool/board/tls_test` (`g` good CA, `b` wrong CA, `s` heap): dev CA
  connects (handshake ~1.15 s, slowest `loop()` 1250 ms); **wrong CA is
  refused** (err -3 each try, never connects); TLS session costs ~36 KB
  heap (227 → 191 KB, min 168 KB). Flash 82% with TLS (75% without).
- A refused certificate shows as `err -3`, same as "network down": the
  library can't tell (generic `Client&`). The sketch can call
  `net.lastError(buf, len)` on `WiFiClientSecure` if needed.
- The board runs the local Relay example again (not left on the public
  broker, where anyone can switch it).

## Tools

- `tool/usb_monitor/` (Flutter, Linux desktop, 2026-12-10): shows live
  whether the board's USB-serial chip (CP2102, CH340, ...) is on the
  bus, uptime, connects/disconnects, USB signal errors (-71 ...) and a
  60 s colour strip. Sources: `/sys/bus/usb/devices` polled every 250
  ms + `journalctl -k -f` (needs the `adm` group). Made while the user
  re-soldered the board's broken USB port. Start with
  `tool/usb_monitor/run.sh`: it strips the GTK/GIO env vars the VS Code
  snap leaks, which otherwise crash the app at start.

- `tool/mqtt_monitor/` (Flutter, Linux desktop, 2026-12-10): a small
  real Bedaya app on `bedaya_mqtt` (path dependency): broker field
  (default `192.168.1.25:1883`), connection state, every device from
  `client.devices` (online/offline, fw, v, last seen, state, last
  telemetry), relay switch (only when the state has a bool `relay`),
  any command with JSON params + ack/timeout in the log, forget device
  (clears retained). Start with `tool/mqtt_monitor/run.sh` (same snap
  env fix).

## Step 5b: release 0.1.0 (in progress, 2026-12-10)

- Name `Bedaya` is free (2026-12-10): not in the Arduino library index
  (10616 names), `pio pkg search bedaya` finds nothing.
- Written: `README.md` (English, for users), `CHANGELOG.md`,
  `library.properties` (0.1.0, `architectures=esp32`, `depends=MQTT
  (>=2.5.2), ArduinoJson (>=7.0.0)`), `library.json` 0.1.0. Keep the
  version the same in both files and the git tag.
- `library.json` export excludes `.claude`, `docs`, `spikes`, `tool`,
  `test`, CLAUDE.md, platformio.ini: `pio pkg pack` once shipped
  `.claude/settings.local.json`. Check with `pio pkg pack` + `tar tzf`.
- All 3 examples and the README quick start build (`-Wall -Wextra`, no
  warnings). The Relay example now warns that the public broker is
  shared.
- `arduino-lint` could not be downloaded from here; the user runs it.
- Left (user): create the GitHub repo `bedaya-dev/bedaya_firmware`, push,
  tag `0.1.0`, GitHub release; submit to the Arduino Library Manager (PR
  to `arduino/library-registry` adding the repo URL to
  `repositories.txt`); `pio pkg publish` (PlatformIO account, owner
  `bedaya-dev`).
- `docs/how-it-works.md` section 13 explains TLS (dictionary is 14).

## Ideas for later (thought through, not to build yet)

Details in `docs/how-it-works.md` section 12. The board needs no change
for any of these.

- **WebSocket:** `bedaya_mqtt` already supports it (always on the web,
  `useWebSocket` on native). Only `tool/mosquitto-lan.conf` lacks a
  WebSocket listener. wss on 443 passes firewalls.
- **Mobile background:** no OS keeps MQTT open in the background (iOS
  suspends within seconds; Android cuts background network). So: live
  MQTT in the foreground, `reconnectNow()` on resume (retained gives
  status/state at once), and **push notifications (FCM/APNs) from a
  backend** in the background. Notification actions go phone → HTTPS →
  backend → command, backend waits for the ack.
- **Backend size:** tiny traffic (telemetry each minute ~216 KB/day per
  device). A pure Cloud Function can't stay subscribed to the broker;
  it works only if the broker calls it (webhook / rule engine, e.g.
  EMQX; Mosquitto has none) or for the phone → command path. Plan: one
  small always-on server (Raspberry Pi, small VPS or GCP e2-micro) with
  the broker, a small Dart or Node backend and SQLite.
- **More packages:** npm (TypeScript, Node backends + web) first, then
  .NET (NuGet) if asked. Before a second language, add shared JSON test
  vectors next to `contract.yaml` that every package is tested against.
  Firmware (steps 2-5) comes first.
- **Reaching a home server (Pi):** devices behind NAT/CGNAT (home router,
  SIM) can only connect out. So a cloud broker is the meeting point for
  devices and phones anywhere; a Pi at home is optional, bridged out to
  it. No port forwarding of the broker. Tailscale for the owner's own
  phone/laptop only (the ESP32 can't run it easily).
- **AI companion device:** ESP32-S3 + PSRAM is the body (I2S mic and amp,
  screen for a face, on-device wake word via ESP-SR); the backend is the
  brain (STT → Claude → TTS, audio over WebSocket, control over MQTT).
  Every Bedaya command becomes an AI tool; the AI says "done" only after
  the ack. Mood comes back as structured output and goes to the device
  as a command / into `state`. "Instincts" in 3 layers: reflexes on the
  device (instant, offline), habits as backend rules, AI initiative with
  limits. Be clear it is software; no audio leaves before the wake word.
- **Chat access like "Instinct"** (an invite-only AI assistant reached via
  WhatsApp/SMS/calls, Dec 2026): users talk to their home from Telegram
  (start here, free) or WhatsApp Business (templates, paid); WhatsApp
  alerts can replace push notifications.
- **Voice assistants:** Siri via App Intents in our iOS app (runs without
  opening it). Google: Gemini is replacing Google Assistant and the fate
  of App Actions is unclear (no official docs found, Dec 2026), so don't
  build on App Actions; get devices into Google Home instead. Plan a
  **Matter bridge** in the backend (Apple Home, Google Home, Alexa)
  rather than Matter on the ESP32 (flash-heavy). Order after firmware:
  backend + Telegram bot, App Intents, Matter bridge, WhatsApp.

## Language

The user prefers Egyptian Arabic for explanations, with English technical
terms and English code. Keep explanations simple and step by step.
The user may write in English; still answer in Arabic. Mixed
Arabic/English lines must read right-to-left: in Markdown files wrap
Arabic prose in `<div dir="rtl">` and keep diagrams and code blocks
outside it (left-to-right). In chat replies HTML shows as raw text;
the chat sets each paragraph's direction from its first letter, so start
every line with an Arabic word and avoid `-` / `1.` lists. Never use
the invisible RLM mark (U+200F): the chat shows it as text "‏".
