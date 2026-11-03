#include "eos.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace eos {

namespace {

bool toInt(const std::string &s, int &out) {
  if (s.empty()) return false;
  char *end = nullptr;
  long v = std::strtol(s.c_str(), &end, 10);
  if (*end != '\0') return false;
  out = static_cast<int>(v);
  return true;
}

std::string argStr(const OscMessage &m, size_t i) { return i < m.args.size() ? m.args[i].toString() : ""; }

int32_t argTime(const OscMessage &m, size_t i) {
  long v;
  if (i < m.args.size() && m.args[i].toInt(v) && v >= 0) return static_cast<int32_t>(v);
  return -1;
}

int argInt(const OscMessage &m, size_t i) {
  long v;
  return (i < m.args.size() && m.args[i].toInt(v)) ? static_cast<int>(v) : 0;
}

// Cue "list" reply argument order (Eos Show Control Guide, cue get):
// 0 index, 1 uid, 2 label, 3 up time, 4 up delay, 5 down time, 6 down delay,
// 7 focus time, 8 focus delay, 9 color time, 10 color delay, 11 beam time, 12 beam delay,
// 13 preheat, 14 curve, 15 rate, 16 mark, 17 block, 18 assert, 19 link, 20 follow time,
// 21 hang time, 22 all fade, 23 loop, 24 solo, 25 timecode, 26 part count, 27 notes,
// 28 scene, 29 scene end, 30 cue part index.
// Seen right on a real Nomad: 1 uid, 2 label, 3 up time, 17 block. The rest is UNVERIFIED –
// adjust here if labels/times look shifted.
Cue cueFromArgs(int list, const std::string &number, int part, const OscMessage &m) {
  Cue c;
  c.list = list;
  c.number = number;
  c.part = part;
  c.index = argInt(m, 0);
  c.uid = argStr(m, 1);
  c.label = argStr(m, 2);
  c.up = argTime(m, 3);
  c.upDelay = argTime(m, 4);
  c.down = argTime(m, 5);
  c.downDelay = argTime(m, 6);
  c.mark = argStr(m, 16);
  c.block = argStr(m, 17);
  c.assertFlag = argStr(m, 18);
  c.link = argStr(m, 19);
  c.follow = argTime(m, 20);
  c.hang = argTime(m, 21);
  c.notes = argStr(m, 27);
  c.scene = argStr(m, 28);
  return c;
}

// Patch "list" reply: 0 index, 1 uid, 2 label, 3 manufacturer, 4 model,
// 5 address, 6 intensity parameter address, ... UNVERIFIED.
PatchInfo patchFromArgs(int channel, int part, const OscMessage &m) {
  PatchInfo p;
  p.channel = channel;
  p.part = part;
  p.label = argStr(m, 2);
  p.address = argInt(m, 5);
  p.intensityAddress = argInt(m, 6);
  return p;
}

}  // namespace

std::string Cue::key() const { return uid.empty() ? fallbackKey(list, number) : uid; }

std::string Cue::fallbackKey(int list, const std::string &number) { return std::to_string(list) + "/" + number; }

EosEvent parseEos(const OscMessage &msg) {
  EosEvent ev;
  const auto p = msg.parts();
  if (p.size() < 3 || p[0] != "eos" || p[1] != "out") return ev;
  const std::string &kind = p[2];

  if (kind == "ping") {
    ev.type = EventType::Ping;
  } else if (kind == "show" && p.size() == 4 && p[3] == "name") {
    ev.type = EventType::ShowName;
    ev.text = argStr(msg, 0);
  } else if (kind == "notify" && p.size() >= 5 && p[3] == "cue") {
    // /eos/out/notify/cue/<list>
    if (toInt(p[4], ev.list)) ev.type = EventType::CueListChanged;
  } else if (kind == "get" && p.size() >= 6) {
    int list;
    if (p[3] == "cue" && toInt(p[4], list)) {
      if (p.size() == 6 && p[5] == "count") {
        // /eos/out/get/cue/<list>/count = n
        ev.type = EventType::CueCount;
        ev.list = list;
        ev.count = argInt(msg, 0);
      } else if (p.size() >= 8 && p[7] == "list") {
        // /eos/out/get/cue/<list>/<cue>/<part>/list/<i>/<n>: <i>/<n> page the reply itself (a real Eos
        // always sends 0), so the cue's position in the list is argument 0, never the address.
        int part = 0;
        toInt(p[6], part);
        ev.type = EventType::Cue;
        ev.list = list;
        ev.cue = cueFromArgs(list, p[5], part, msg);
      }
    } else if (p[3] == "patch" && p.size() >= 7 && p[6] == "list") {
      // /eos/out/get/patch/<chan>/<part>/list/<index>/<count>
      int chan, part = 0;
      if (toInt(p[4], chan)) {
        toInt(p[5], part);
        ev.type = EventType::Patch;
        ev.patch = patchFromArgs(chan, part, msg);
      }
    }
  } else if ((kind == "active" || kind == "pending") && p.size() >= 4 && p[3] == "cue") {
    const bool active = kind == "active";
    if (p.size() == 5 && p[4] == "text") {
      ev.type = active ? EventType::ActiveCueText : EventType::PendingCueText;
      ev.text = argStr(msg, 0);
    } else {
      ev.type = active ? EventType::ActiveCue : EventType::PendingCue;
      // /eos/out/active/cue/<list>/<cue> = progress ; /eos/out/active/cue = no cue.
      // A bare /eos/out/active/cue *with* an argument only repeats the progress: it must not clear the cue.
      if (p.size() == 4 && !msg.args.empty()) {
        ev.type = EventType::None;
      } else if (p.size() >= 6 && toInt(p[4], ev.list)) {
        ev.hasCue = true;
        ev.number = p[5];
        if (active && !msg.args.empty()) {
          float f = msg.args[0].toFloat(0);
          ev.progress = f < 0 ? 0 : (f > 1 ? 1 : f);
        }
      }
    }
  }
  return ev;
}

bool isAllowedQuery(const std::string &a) {
  if (a == "/eos/subscribe" || a == "/eos/ping") return true;
  static const std::string kGet = "/eos/get/";
  if (a.compare(0, kGet.size(), kGet) != 0) return false;
  // Plain path characters only: no OSC wildcards that could match other methods.
  for (char c : a) {
    if (c == '*' || c == '?' || c == '[' || c == '{' || c == ' ' || c == '#') return false;
  }
  return true;
}

OscMessage querySubscribe() { return OscMessage{"/eos/subscribe", {OscArg::ofInt(1)}}; }
OscMessage queryPing() { return OscMessage{"/eos/ping", {}}; }
OscMessage queryCueCount(int list) { return OscMessage{"/eos/get/cue/" + std::to_string(list) + "/count", {}}; }
OscMessage queryCue(int list, int index) {
  return OscMessage{"/eos/get/cue/" + std::to_string(list) + "/index/" + std::to_string(index), {}};
}
OscMessage queryPatch(int channel) { return OscMessage{"/eos/get/patch/" + std::to_string(channel), {}}; }

std::string formatTime(int32_t ms) {
  if (ms < 0) return "";
  char buf[24];
  if (ms >= 60000) {
    int minutes = ms / 60000;
    int restMs = ms - minutes * 60000;
    if (restMs % 1000 == 0) {
      std::snprintf(buf, sizeof buf, "%d:%02d", minutes, restMs / 1000);
    } else {
      std::snprintf(buf, sizeof buf, "%d:%04.1f", minutes, restMs / 1000.0);
    }
  } else if (ms % 1000 == 0) {
    std::snprintf(buf, sizeof buf, "%d", static_cast<int>(ms / 1000));
  } else {
    std::snprintf(buf, sizeof buf, "%g", std::round(ms / 10.0) / 100.0);
  }
  return buf;
}

}  // namespace eos
