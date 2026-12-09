// The last few command ids, so a command delivered twice (QoS 1 can do
// that) is handled once. Plain C++: no Arduino.h, so it is tested on the PC.
#pragma once

#include <cstddef>
#include <string>

namespace bedaya_core {

class SeenIds {
 public:
  static constexpr size_t kCapacity = 8;

  // True if `id` was remembered and is still among the last kCapacity ids.
  bool contains(const char *id) const;

  // Remembers `id`, forgetting the oldest one when full.
  void remember(const char *id);

  // Forgets everything.
  void clear();

 private:
  std::string ids_[kCapacity];
  size_t next_ = 0;  // where the next id goes (the oldest when full)
  size_t count_ = 0;
};

}  // namespace bedaya_core
