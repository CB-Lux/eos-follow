// sACN (ANSI E1.31) receiver: packet parsing and per-universe source selection.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>

namespace eos {

constexpr uint16_t kSacnPort = 5568;

struct SacnPacket {
  uint16_t universe = 0;
  uint8_t priority = 100;
  uint8_t sequence = 0;
  bool preview = false;
  bool terminated = false;
  uint8_t startCode = 0;
  uint8_t cid[16] = {};
  const uint8_t *data = nullptr;  // DMX slots (after start code), points into the buffer
  uint16_t count = 0;
};

// Parses an E1.31 data packet. Returns false for anything else (sync, discovery, garbage).
bool parseSacn(const uint8_t *buf, size_t len, SacnPacket &out);

// Multicast group for a universe: 239.255.hi.lo
inline void sacnMulticast(uint16_t universe, uint8_t ip[4]) {
  ip[0] = 239; ip[1] = 255; ip[2] = universe >> 8; ip[3] = universe & 0xFF;
}

// Keeps the latest levels of the watched universes. The highest-priority source wins;
// a source that stops for 2.5 s (or sends "terminated") is dropped.
class SacnUniverses {
 public:
  void watch(uint16_t universe);
  void clear() { universes_.clear(); }
  bool isWatched(uint16_t universe) const { return universes_.count(universe) != 0; }

  // Returns true if levels changed.
  bool feed(const SacnPacket &p, uint32_t nowMs);
  void expire(uint32_t nowMs);

  // address 1..512; returns -1 when there is no live data.
  int level(uint16_t universe, uint16_t address) const;
  bool hasData(uint16_t universe) const;

 private:
  struct Universe {
    uint8_t data[512] = {};
    uint8_t cid[16] = {};
    uint8_t priority = 0;
    uint32_t lastMs = 0;
    bool live = false;
  };
  std::map<uint16_t, Universe> universes_;
};

// Eos absolute address (1-based, 513 = universe 2 address 1) -> universe/address.
inline uint16_t eosUniverse(int absolute) { return absolute > 0 ? (absolute - 1) / 512 + 1 : 0; }
inline uint16_t eosAddress(int absolute) { return absolute > 0 ? (absolute - 1) % 512 + 1 : 0; }

}  // namespace eos
