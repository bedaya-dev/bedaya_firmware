#include "seen_ids.h"

namespace bedaya_core {

bool SeenIds::contains(const char *id) const {
  if (id == nullptr) return false;
  for (size_t i = 0; i < count_; i++) {
    if (ids_[i] == id) return true;
  }
  return false;
}

void SeenIds::remember(const char *id) {
  if (id == nullptr || contains(id)) return;
  ids_[next_] = id;
  next_ = (next_ + 1) % kCapacity;
  if (count_ < kCapacity) count_++;
}

void SeenIds::clear() {
  for (size_t i = 0; i < kCapacity; i++) ids_[i].clear();
  next_ = 0;
  count_ = 0;
}

}  // namespace bedaya_core
