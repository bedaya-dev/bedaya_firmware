// How long to wait before reconnect attempt n. Same math as
// ReconnectPolicy.delayFor() in the Dart package.
// Plain C++: no Arduino.h, so it is tested on the PC.
#pragma once

#include <cstdint>

namespace bedaya_core {

struct BackoffPolicy {
  uint32_t initialMs = 1000;  // wait before the first retry
  uint32_t maxMs = 30000;     // longest wait
  float multiplier = 2.0f;    // each wait is this much longer (>= 1)
  float jitter = 0.2f;        // 0.2 = up to 20% shorter or longer (0..1)
};

// The wait before retry `attempt` (1 for the first): initialMs *
// multiplier^(attempt-1), capped at maxMs, then moved by up to `jitter`.
// With the defaults: about 1 s, 2 s, 4 s, 8 s, 16 s, 30 s, 30 s, ...
//
// `random` is any 32-bit random number (esp_random() on the board); the
// caller passes it so tests can pick it. 0 gives the shortest wait,
// 0xFFFFFFFF the longest, 0x80000000 the exact one.
uint32_t backoffDelayMs(uint32_t attempt, uint32_t random,
                        const BackoffPolicy &policy = BackoffPolicy());

}  // namespace bedaya_core
