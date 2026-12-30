// Bridge data: settings, follow-spot notes, and per-spot progress through the notes.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace eos {

constexpr int kSpots = 10;
constexpr size_t kMaxText = 200;
constexpr size_t kMaxStepsPerCue = 40;
constexpr size_t kMaxNotedCues = 2000;
constexpr size_t kMaxChannels = 96;
constexpr size_t kMaxConsoles = 8;
constexpr size_t kMaxLightManagers = 4;

// ---- Settings (config.json) ------------------------------------------------

struct ChannelConfig {
  int channel = 0;
  std::string label;
  int address = 0;     // Eos absolute address of the intensity (513 = 2/1), 0 = unknown
  bool wide = false;   // 16-bit intensity (address = coarse, address+1 = fine)
};

struct ConsoleEntry {
  std::string name, ip;
};

// A person who logs in by name: a follow-spot operator (spots follow the list order) or a light manager.
struct User {
  std::string name;
  bool lightManager = false;
  std::string token;  // given to the device at login; secret
};

struct Config {
  std::string eosIp;
  std::string eosName;                 // name of the console in use (may be empty)
  std::vector<ConsoleEntry> consoles;  // saved consoles to choose from
  int cueList = 0;  // 0 = follow the list of the active cue
  bool dhcp = true;
  std::string ip = "10.101.50.50", mask = "255.255.0.0", gateway = "0.0.0.0";
  std::vector<ChannelConfig> channels;

  // Users and admin. The admin password is stored as sha256(salt + password); no hash = default "password".
  std::vector<User> users;
  std::string adminName = "admin";
  std::string adminSalt, adminHash, adminToken;

  // secrets = false: the API view (no tokens, no hash; users as {name, role, spot}). Reading with
  // secrets = false ignores users and admin fields, which only change through their own API calls.
  std::string toJson(bool secrets = true) const;
  bool fromJson(const std::string &json, std::string &error, bool secrets = true);

  int spotUsers() const;                    // number of follow-spot users
  int spotOf(const User &u) const;          // 0-based spot of a follow-spot user, -1 for a light manager
  bool checkAdminPassword(const std::string &password) const;
  bool defaultPassword() const { return adminHash.empty(); }
};

// ---- Follow-spot notes (shows/<show>.json) -------------------------------

// One thing a follow-spot operator does inside an Eos cue.
struct Step {
  std::string action;  // "in", "out", "change", "note"
  std::string target, size, color, intensity, text;
  std::string when;    // "go" (with the Eos GO), "cue" (later within the cue) or empty (UI default by position)
};

struct Spot {
  std::string name, op, color;
};

class NotesBook {
 public:
  struct Entry {
    int list = 0;
    std::string number, label;  // for display / orphan detection
    std::array<std::vector<Step>, kSpots> steps;
    bool empty() const;
  };

  NotesBook();

  std::array<Spot, kSpots> spots;
  std::map<std::string, Entry> cues;  // by cue key (Eos UID or "list/number")

  const std::vector<Step> &steps(const std::string &key, int spot) const;

  // Replaces one spot's steps for one cue from a JSON body
  // {"list":1,"number":"10","label":"...","steps":[{...}]}. spot is 0-based.
  bool setStepsJson(const std::string &key, int spot, const std::string &json, std::string &error);
  bool setSpotsJson(const std::string &json, std::string &error);

  std::string toJson() const;
  bool fromJson(const std::string &json, std::string &error);
  void clear();
};

// ---- Live progress of each spot through its steps ------------------------

class SpotTracker {
 public:
  struct State {
    int step = 0;        // last step reached in the active cue, -1 = none yet (first step is "in cue")
    int start = 0;       // where the cue started: 0, or -1 when its first step is "in cue"
    bool on = false;     // spot should be lit
    bool onAtCueStart = false;
  };

  // Active Eos cue changed: every spot starts at its first step, or before it when that step is "in cue".
  void cueChanged(const std::string &key, const NotesBook &book);
  // Notes edited: keep position (a spot not stepped yet goes to the new start), re-evaluate.
  void notesChanged(const NotesBook &book);
  bool next(int spot, const NotesBook &book);
  bool prev(int spot, const NotesBook &book);
  void reset(int spot, const NotesBook &book);

  const State &state(int spot) const { return states_[spot]; }
  const std::string &cueKey() const { return key_; }

 private:
  void recompute(int spot, const NotesBook &book);
  std::string key_;
  std::array<State, kSpots> states_{};
};

std::string sanitizeFileName(const std::string &name);

}  // namespace eos
