#include "osc.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace eos {

namespace {

constexpr uint8_t kEnd = 0xC0, kEsc = 0xDB, kEscEnd = 0xDC, kEscEsc = 0xDD;

void appendPadding(std::vector<uint8_t> &d, size_t count) {
  size_t pad = (4 - count % 4) % 4;
  d.insert(d.end(), pad, 0);
}

void appendString(std::vector<uint8_t> &d, const std::string &s) {
  d.insert(d.end(), s.begin(), s.end());
  d.push_back(0);
  appendPadding(d, s.size() + 1);
}

void appendU32(std::vector<uint8_t> &d, uint32_t v) {
  d.push_back(v >> 24);
  d.push_back(v >> 16);
  d.push_back(v >> 8);
  d.push_back(v);
}

struct Reader {
  const uint8_t *data;
  size_t len;
  size_t pos = 0;

  bool atEnd() const { return pos >= len; }

  bool u32(uint32_t &v) {
    if (pos + 4 > len) return false;
    v = (uint32_t(data[pos]) << 24) | (uint32_t(data[pos + 1]) << 16) | (uint32_t(data[pos + 2]) << 8) | data[pos + 3];
    pos += 4;
    return true;
  }

  bool u64(uint64_t &v) {
    uint32_t hi, lo;
    if (!u32(hi) || !u32(lo)) return false;
    v = (uint64_t(hi) << 32) | lo;
    return true;
  }

  bool str(std::string &s) {
    if (pos >= len) return false;
    const void *end = std::memchr(data + pos, 0, len - pos);
    if (!end) return false;
    size_t n = static_cast<const uint8_t *>(end) - (data + pos);
    s.assign(reinterpret_cast<const char *>(data + pos), n);
    pos += (n + 1 + 3) & ~size_t(3);
    return pos <= len;
  }

  bool bytes(size_t n, std::string &s) {
    if (pos + n > len) return false;
    s.assign(reinterpret_cast<const char *>(data + pos), n);
    pos += n;
    pos += (4 - n % 4) % 4;
    return pos <= len;
  }
};

bool decodeMessage(const uint8_t *data, size_t len, OscMessage &msg) {
  Reader r{data, len};
  if (!r.str(msg.address) || msg.address.empty() || msg.address[0] != '/') return false;
  if (r.atEnd()) return true;
  std::string tags;
  if (!r.str(tags) || tags.empty() || tags[0] != ',') return false;
  for (size_t t = 1; t < tags.size(); ++t) {
    OscArg a;
    uint32_t u;
    uint64_t u64;
    switch (tags[t]) {
      case 'i':
        if (!r.u32(u)) return false;
        a.type = OscArg::Int;
        a.i = static_cast<int32_t>(u);
        break;
      case 'f':
        if (!r.u32(u)) return false;
        a.type = OscArg::Float;
        std::memcpy(&a.f, &u, 4);
        break;
      case 's':
      case 'S':
        a.type = OscArg::String;
        if (!r.str(a.s)) return false;
        break;
      case 'b':
        if (!r.u32(u)) return false;
        a.type = OscArg::Blob;
        if (!r.bytes(u, a.s)) return false;
        break;
      case 'h':
        if (!r.u64(u64)) return false;
        a.type = OscArg::Int;
        a.i = static_cast<int32_t>(static_cast<int64_t>(u64));
        break;
      case 'd': {
        if (!r.u64(u64)) return false;
        double d;
        std::memcpy(&d, &u64, 8);
        a.type = OscArg::Float;
        a.f = static_cast<float>(d);
        break;
      }
      case 'T': a.type = OscArg::True; break;
      case 'F': a.type = OscArg::False; break;
      case 'N':
      case 'I': a.type = OscArg::Nil; break;
      default: return false;
    }
    msg.args.push_back(std::move(a));
  }
  return true;
}

}  // namespace

bool OscArg::toInt(long &out) const {
  switch (type) {
    case Int: out = i; return true;
    case Float: out = static_cast<long>(f); return true;
    case True: out = 1; return true;
    case False: out = 0; return true;
    case String: {
      if (s.empty()) return false;
      char *end = nullptr;
      long v = std::strtol(s.c_str(), &end, 10);
      if (*end != '\0') return false;
      out = v;
      return true;
    }
    default: return false;
  }
}

float OscArg::toFloat(float fallback) const {
  switch (type) {
    case Int: return static_cast<float>(i);
    case Float: return f;
    case String: {
      char *end = nullptr;
      float v = std::strtof(s.c_str(), &end);
      return (end != s.c_str()) ? v : fallback;
    }
    default: return fallback;
  }
}

std::string OscArg::toString() const {
  switch (type) {
    case String: return s;
    case Int: return std::to_string(i);
    case Float: {
      char buf[32];
      std::snprintf(buf, sizeof buf, "%g", static_cast<double>(f));
      return buf;
    }
    default: return "";
  }
}

std::vector<std::string> OscMessage::parts() const {
  std::vector<std::string> out;
  size_t start = 0;
  while (start < address.size()) {
    size_t slash = address.find('/', start);
    if (slash == std::string::npos) slash = address.size();
    if (slash > start) out.push_back(address.substr(start, slash - start));
    start = slash + 1;
  }
  return out;
}

std::vector<uint8_t> oscEncode(const OscMessage &msg) {
  std::vector<uint8_t> d;
  appendString(d, msg.address);
  std::string tags = ",";
  for (const auto &a : msg.args) tags += static_cast<char>(a.type);
  appendString(d, tags);
  for (const auto &a : msg.args) {
    switch (a.type) {
      case OscArg::Int: appendU32(d, static_cast<uint32_t>(a.i)); break;
      case OscArg::Float: {
        uint32_t u;
        std::memcpy(&u, &a.f, 4);
        appendU32(d, u);
        break;
      }
      case OscArg::String: appendString(d, a.s); break;
      case OscArg::Blob:
        appendU32(d, a.s.size());
        d.insert(d.end(), a.s.begin(), a.s.end());
        appendPadding(d, a.s.size());
        break;
      default: break;
    }
  }
  return d;
}

bool oscDecodePacket(const uint8_t *data, size_t len, std::vector<OscMessage> &out) {
  static const char kBundle[] = "#bundle";
  if (len >= 8 && std::memcmp(data, kBundle, 8) == 0) {
    Reader r{data, len};
    std::string tag;
    uint64_t timetag;
    if (!r.str(tag) || !r.u64(timetag)) return false;
    while (!r.atEnd()) {
      uint32_t size;
      if (!r.u32(size) || r.pos + size > len) return false;
      if (!oscDecodePacket(data + r.pos, size, out)) return false;
      r.pos += size;
    }
    return true;
  }
  OscMessage msg;
  if (!decodeMessage(data, len, msg)) return false;
  out.push_back(std::move(msg));
  return true;
}

std::vector<uint8_t> slipEncode(const std::vector<uint8_t> &packet) {
  std::vector<uint8_t> out;
  out.reserve(packet.size() + 4);
  out.push_back(kEnd);
  for (uint8_t b : packet) {
    if (b == kEnd) {
      out.push_back(kEsc);
      out.push_back(kEscEnd);
    } else if (b == kEsc) {
      out.push_back(kEsc);
      out.push_back(kEscEsc);
    } else {
      out.push_back(b);
    }
  }
  out.push_back(kEnd);
  return out;
}

bool SlipDecoder::feed(uint8_t b) {
  if (escaping_) {
    escaping_ = false;
    b = (b == kEscEnd) ? kEnd : (b == kEscEsc) ? kEsc : b;
  } else if (b == kEnd) {
    bool complete = !buf_.empty() && !overflow_;
    if (complete) done_.swap(buf_);
    buf_.clear();
    overflow_ = false;
    return complete;
  } else if (b == kEsc) {
    escaping_ = true;
    return false;
  }
  if (buf_.size() < max_) {
    buf_.push_back(b);
  } else {
    overflow_ = true;  // drop oversized packet
  }
  return false;
}

void SlipDecoder::reset() {
  buf_.clear();
  done_.clear();
  escaping_ = false;
  overflow_ = false;
}

}  // namespace eos
