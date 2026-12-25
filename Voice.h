#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace radio {
constexpr unsigned kHz = 16000;
constexpr unsigned kSamples = 240;
constexpr uint8_t kChannel = 1;
constexpr uint8_t kTag[] = { 'W', 'T', 'B', '1' };
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kMaxTalkMs = 60000;
struct Audio {
  uint8_t pcm[kSamples];
};
struct Packet {
  uint8_t tag[sizeof(kTag)];
  Audio audio;
};
static_assert(sizeof(Packet) == 244 && sizeof(Packet) <= 250, "ESP-NOW v1 payload");

inline bool matches(const uint8_t *data, int length) {
  return data && length == int(sizeof(Packet)) && memcmp(kTag, data, sizeof(kTag)) == 0;
}

// Adapted from atomic14/esp32-walkie-talkie
inline uint8_t encode(int32_t raw) {
  const int32_t scaled = raw >> 11;
  const int32_t limited = scaled > 32767 ? 32767 : (scaled < -32767 ? -32767 : scaled);
  return uint8_t((limited + 32768) / 256);
}
// Adapted from atomic14/esp32-walkie-talkie
inline int32_t decode(uint8_t pcm) {
  return (int32_t(pcm) - 128) * 32 * 65536;
}

struct TalkSwitch {
  bool sampledLow = false;
  bool initialized = false;
  bool armed = false;
  bool active = false;
  uint32_t changedAt = 0;
  uint32_t startedAt = 0;
  bool update(bool low, uint32_t now) {
    if (!initialized || sampledLow != low) {
      initialized = true;
      sampledLow = low;
      changedAt = now;
    }
    if (active && uint32_t(now - startedAt) >= kMaxTalkMs) {
      active = false;
      armed = false;
    }
    if (uint32_t(now - changedAt) >= kDebounceMs) {
      if (!low) {
        active = false;
        armed = true;
      } else if (armed && !active) {
        startedAt = now;
        active = true;
        armed = false;
      }
    }
    return active;
  }
};
}