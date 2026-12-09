#include "backoff.h"

#include <cmath>

namespace bedaya_core {

uint32_t backoffDelayMs(uint32_t attempt, uint32_t random,
                        const BackoffPolicy &policy) {
  if (attempt < 1) attempt = 1;
  const double maxMs = policy.maxMs;
  const double multiplier = policy.multiplier < 1 ? 1 : policy.multiplier;

  // pow() can reach infinity for a big attempt; the cap below handles it.
  double base = policy.initialMs * std::pow(multiplier, attempt - 1.0);
  if (!(base < maxMs)) base = maxMs;

  double jitter = policy.jitter;
  if (jitter < 0) jitter = 0;
  if (jitter > 1) jitter = 1;
  const double r = random / 4294967296.0;  // 0 <= r < 1
  double ms = base * (1 + jitter * (2 * r - 1)) + 0.5;

  if (ms < 0) ms = 0;
  if (ms > maxMs) ms = maxMs;
  return static_cast<uint32_t>(ms);
}

}  // namespace bedaya_core
