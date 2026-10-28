// Eos OSC: parsing of /eos/out/... messages and the read-only request allow-list.
#pragma once

#include <cstdint>
#include <string>

#include "osc.h"

namespace eos {

// One cue (or cue part) of an Eos cue list. Times in ms, -1 = not set.
struct Cue {
  int list = 0;
  std::string number;
  int part = 0;
  int index = 0;
  std::string uid;
  std::string label;
  int32_t up = -1, upDelay = -1, down = -1, downDelay = -1, follow = -1, hang = -1;
  std::string mark, block, assertFlag, link, notes, scene;

  // Stable key for attaching follow-spot notes: Eos UID, else "list/number".
  std::string key() const;
  static std::string fallbackKey(int list, const std::string &number);
};

struct PatchInfo {
  int channel = 0;
  int part = 0;
  std::string label;
  // Absolute Eos output address (1 = universe 1 / address 1, 513 = 2/1), 0 = unpatched.
  int address = 0;
  int intensityAddress = 0;
};

enum class EventType {
  None, Ping, ShowName, CueCount, Cue, CueListChanged,
  ActiveCue, ActiveCueText, PendingCue, PendingCueText, Patch
};

struct EosEvent {
  EventType type = EventType::None;
  int list = 0;
  bool hasCue = false;    // ActiveCue / PendingCue: false = no cue
  std::string number;     // ActiveCue / PendingCue
  float progress = 0;     // ActiveCue, 0..1
  int count = 0;          // CueCount
  std::string text;       // ShowName, *Text
  Cue cue;                // Cue
  PatchInfo patch;        // Patch
};

EosEvent parseEos(const OscMessage &msg);

// ---- Read-only guarantee -------------------------------------------------
// The bridge may only ask questions. Everything outside this list is refused
// before it reaches the network (no commands, keys, channel selection, users).
bool isAllowedQuery(const std::string &address);

OscMessage querySubscribe();
OscMessage queryPing();
OscMessage queryCueCount(int list);
OscMessage queryCue(int list, int index);
OscMessage queryPatch(int channel);

// Formats ms like Eos: "3", "2.5", "1:05". Empty for -1.
std::string formatTime(int32_t ms);

}  // namespace eos
