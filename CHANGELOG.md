# Changelog

## 0.1.0

First release. Speaks version 1 of the Bedaya contract.

- `Bedaya(net, deviceId)` with any Arduino `Client`: `WiFiClient`,
  `WiFiClientSecure` (TLS), `EthernetClient`, ...
- Status `{"online", "v", "fw"}`: retained, QoS 1, on every connect, as
  the Last Will, and before a clean `end()`.
- Stale Last Will fix: the board watches its own status, and if an old
  connection's Will marks it offline while it is connected, it publishes
  `online: true` again.
- Reconnect with backoff (1 s to 30 s, ×2, ±20% jitter), `setBackoff`,
  and `reconnectNow()` for when the network comes back.
- State: `state().set(...)` + `reportState()`, the whole state, retained,
  after every connect and change; only the latest kept while offline.
- Telemetry: `telemetry().set(...)` + `sendTelemetry()`, QoS 0, dropped
  while offline.
- Commands: `onCommand` + `BedayaCommand` (`is`, `has`, `flag`,
  `number`, `text`, `params`, `ack`, `fail`). Every command gets one ack,
  state before ack; duplicates ignored (last 8 ids); invalid commands
  answered with an error; unanswered ones with `"command not answered"`.
- `setPrefix`, `setCredentials`, `setDebug`, `every(ms)`.
- Examples: Relay, Telemetry, TLS.
- Boards: ESP32.
