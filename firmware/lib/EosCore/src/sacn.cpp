#include "sacn.h"

#include <cstring>

namespace eos {

namespace {

constexpr uint8_t kAcnId[12] = {'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0, 0, 0};
constexpr uint32_t kSourceTimeoutMs = 2500;

uint16_t be16(const uint8_t *p) { return (uint16_t(p[0]) << 8) | p[1]; }
uint32_t be32(const uint8_t *p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }

}  // namespace

bool parseSacn(const uint8_t *b, size_t len, SacnPacket &out) {
  if (len < 126) return false;
  if (be16(b) != 0x0010 || be16(b + 2) != 0) return false;   // preamble / postamble
  if (std::memcmp(b + 4, kAcnId, 12) != 0) return false;     // ACN packet identifier
  if (be32(b + 18) != 0x00000004) return false;              // root vector: E1.31 data
  if (be32(b + 40) != 0x00000002) return false;              // framing vector: DMP
  if (b[117] != 0x02 || b[118] != 0xA1) return false;        // DMP set property, address/data type
  uint16_t props = be16(b + 123);                            // start code + slots
  if (props < 1 || props > 513 || 125 + size_t(props) > len) return false;

  std::memcpy(out.cid, b + 22, 16);
  out.priority = b[108];
  out.sequence = b[111];
  out.preview = b[112] & 0x80;
  out.terminated = b[112] & 0x40;
  out.universe = be16(b + 113);
  out.startCode = b[125];
  out.data = b + 126;
  out.count = props - 1;
  return out.universe >= 1 && out.universe <= 63999;
}

void SacnUniverses::watch(uint16_t universe) { universes_[universe]; }

bool SacnUniverses::feed(const SacnPacket &p, uint32_t nowMs) {
  auto it = universes_.find(p.universe);
  if (it == universes_.end() || p.startCode != 0 || p.preview) return false;
  Universe &u = it->second;
  const bool sameSource = u.live && std::memcmp(u.cid, p.cid, 16) == 0;

  if (p.terminated) {
    if (sameSource) u.live = false;
    return false;
  }
  // Another source only takes over with a higher priority (or after the current one times out).
  if (u.live && !sameSource && p.priority <= u.priority) return false;

  std::memcpy(u.cid, p.cid, 16);
  u.priority = p.priority;
  u.lastMs = nowMs;
  const bool wasLive = u.live;
  u.live = true;

  uint8_t next[512] = {};
  std::memcpy(next, p.data, p.count > 512 ? 512 : p.count);
  bool changed = !wasLive || std::memcmp(next, u.data, 512) != 0;
  if (changed) std::memcpy(u.data, next, 512);
  return changed;
}

void SacnUniverses::expire(uint32_t nowMs) {
  for (auto &kv : universes_) {
    if (kv.second.live && nowMs - kv.second.lastMs > kSourceTimeoutMs) kv.second.live = false;
  }
}

int SacnUniverses::level(uint16_t universe, uint16_t address) const {
  auto it = universes_.find(universe);
  if (it == universes_.end() || !it->second.live || address < 1 || address > 512) return -1;
  return it->second.data[address - 1];
}

bool SacnUniverses::hasData(uint16_t universe) const {
  auto it = universes_.find(universe);
  return it != universes_.end() && it->second.live;
}

}  // namespace eos
