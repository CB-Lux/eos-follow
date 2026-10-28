// OSC 1.0/1.1 messages and SLIP framing (Eos OSC over TCP, port 3037).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace eos {

struct OscArg {
  enum Type : char { Int = 'i', Float = 'f', String = 's', Blob = 'b', True = 'T', False = 'F', Nil = 'N' };

  Type type = Nil;
  int32_t i = 0;
  float f = 0;
  std::string s;  // string or blob bytes

  static OscArg ofInt(int32_t v) { OscArg a; a.type = Int; a.i = v; return a; }
  static OscArg ofFloat(float v) { OscArg a; a.type = Float; a.f = v; return a; }
  static OscArg ofString(const std::string &v) { OscArg a; a.type = String; a.s = v; return a; }

  // Numeric value from int, float, bool or numeric string. Returns false if none.
  bool toInt(long &out) const;
  float toFloat(float fallback = 0) const;
  std::string toString() const;
};

struct OscMessage {
  std::string address;
  std::vector<OscArg> args;

  // "/eos/out/ping" -> {"eos", "out", "ping"}
  std::vector<std::string> parts() const;
};

std::vector<uint8_t> oscEncode(const OscMessage &msg);

// Decodes one OSC packet and appends its messages to `out` (bundles are flattened).
// Returns false if the packet is malformed.
bool oscDecodePacket(const uint8_t *data, size_t len, std::vector<OscMessage> &out);

// Double-END SLIP frame (OSC 1.1 over TCP).
std::vector<uint8_t> slipEncode(const std::vector<uint8_t> &packet);

// Streaming SLIP decoder: feed bytes one at a time.
class SlipDecoder {
 public:
  explicit SlipDecoder(size_t maxPacket = 65536) : max_(maxPacket) {}

  // Returns true when `packet()` holds a complete packet.
  bool feed(uint8_t byte);
  const std::vector<uint8_t> &packet() const { return done_; }
  void reset();

 private:
  std::vector<uint8_t> buf_, done_;
  bool escaping_ = false;
  bool overflow_ = false;
  size_t max_;
};

}  // namespace eos
