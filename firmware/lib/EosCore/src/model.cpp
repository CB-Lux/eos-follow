#include "model.h"

#include <ArduinoJson.h>

#include <cstdlib>

#include "sha256.h"

namespace eos {

namespace {

const char *const kDefaultColors[kSpots] = {"#f59e0b", "#38bdf8", "#f472b6", "#a3e635", "#c084fc",
                                            "#fb923c", "#2dd4bf", "#f87171", "#facc15", "#94a3b8"};

std::string text(JsonVariantConst v, size_t max = kMaxText) {
  std::string s;
  if (v.is<const char *>()) {
    s = v.as<const char *>();
  } else if (v.is<long>()) {
    s = std::to_string(v.as<long>());
  }
  if (s.size() > max) s.resize(max);
  return s;
}

bool validAction(const std::string &a) { return a == "in" || a == "out" || a == "change" || a == "note"; }

void readSteps(JsonArrayConst arr, std::vector<Step> &out) {
  out.clear();
  for (JsonVariantConst v : arr) {
    if (out.size() >= kMaxStepsPerCue) break;
    Step s;
    s.action = text(v["action"], 10);
    if (!validAction(s.action)) s.action = "note";
    s.target = text(v["target"]);
    s.size = text(v["size"]);
    s.color = text(v["color"]);
    s.intensity = text(v["intensity"]);
    s.text = text(v["text"]);
    s.when = text(v["when"], 3);
    if (s.when != "go" && s.when != "cue") s.when.clear();
    out.push_back(std::move(s));
  }
}

void writeSteps(JsonArray arr, const std::vector<Step> &steps) {
  for (const Step &s : steps) {
    JsonObject o = arr.add<JsonObject>();
    o["action"] = s.action;
    if (!s.target.empty()) o["target"] = s.target;
    if (!s.size.empty()) o["size"] = s.size;
    if (!s.color.empty()) o["color"] = s.color;
    if (!s.intensity.empty()) o["intensity"] = s.intensity;
    if (!s.text.empty()) o["text"] = s.text;
    if (!s.when.empty()) o["when"] = s.when;
  }
}

void readSpots(JsonArrayConst arr, std::array<Spot, kSpots> &spots) {
  size_t i = 0;
  for (JsonVariantConst v : arr) {
    if (i >= kSpots) break;
    Spot &s = spots[i];
    if (!v["name"].isNull()) s.name = text(v["name"], 40);
    if (!v["op"].isNull()) s.op = text(v["op"], 40);
    if (!v["color"].isNull()) s.color = text(v["color"], 16);
    ++i;
  }
}

bool parse(JsonDocument &doc, const std::string &json, std::string &error) {
  DeserializationError err = deserializeJson(doc, json);
  if (err) {
    error = std::string("invalid JSON: ") + err.c_str();
    return false;
  }
  return true;
}

}  // namespace

// ---- Config --------------------------------------------------------------

int Config::spotUsers() const {
  int n = 0;
  for (const auto &u : users) n += !u.lightManager;
  return n;
}

int Config::spotOf(const User &u) const {
  if (u.lightManager) return -1;
  int n = 0;
  for (const auto &x : users) {
    if (&x == &u) return n;
    n += !x.lightManager;
  }
  return -1;
}

bool Config::checkAdminPassword(const std::string &password) const {
  if (adminHash.empty()) return password == "password";
  return sha256Hex(adminSalt + password) == adminHash;
}

std::string Config::toJson(bool secrets) const {
  JsonDocument doc;
  doc["eosIp"] = eosIp;
  doc["eosName"] = eosName;
  JsonArray cons = doc["consoles"].to<JsonArray>();
  for (const auto &c : consoles) {
    JsonObject o = cons.add<JsonObject>();
    o["name"] = c.name;
    o["ip"] = c.ip;
  }
  doc["cueList"] = cueList;
  doc["dhcp"] = dhcp;
  doc["ip"] = ip;
  doc["mask"] = mask;
  doc["gateway"] = gateway;
  JsonArray chans = doc["channels"].to<JsonArray>();
  for (const auto &c : channels) {
    JsonObject o = chans.add<JsonObject>();
    o["channel"] = c.channel;
    o["label"] = c.label;
    o["address"] = c.address;
    o["wide"] = c.wide;
  }
  JsonArray us = doc["users"].to<JsonArray>();
  for (const auto &u : users) {
    JsonObject o = us.add<JsonObject>();
    o["name"] = u.name;
    if (secrets) {
      o["lm"] = u.lightManager;
      o["token"] = u.token;
    } else {
      o["role"] = u.lightManager ? "lm" : "spot";
      if (!u.lightManager) o["spot"] = spotOf(u) + 1;
    }
  }
  doc["adminName"] = adminName;
  if (secrets) {
    doc["adminSalt"] = adminSalt;
    doc["adminHash"] = adminHash;
    doc["adminToken"] = adminToken;
  } else {
    doc["defaultPassword"] = defaultPassword();
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}

bool Config::fromJson(const std::string &json, std::string &error, bool secrets) {
  JsonDocument doc;
  if (!parse(doc, json, error)) return false;
  if (!doc.is<JsonObject>()) {
    error = "expected an object";
    return false;
  }
  if (!doc["eosIp"].isNull()) eosIp = text(doc["eosIp"], 64);
  if (!doc["eosName"].isNull()) eosName = text(doc["eosName"], 40);
  if (doc["consoles"].is<JsonArrayConst>()) {
    consoles.clear();
    for (JsonVariantConst v : doc["consoles"].as<JsonArrayConst>()) {
      if (consoles.size() >= kMaxConsoles) break;
      ConsoleEntry c{text(v["name"], 40), text(v["ip"], 64)};
      if (c.ip.empty()) continue;
      consoles.push_back(std::move(c));
    }
  }
  if (!doc["cueList"].isNull()) cueList = doc["cueList"].as<int>() < 0 ? 0 : doc["cueList"].as<int>();
  if (!doc["dhcp"].isNull()) dhcp = doc["dhcp"].as<bool>();
  if (!doc["ip"].isNull()) ip = text(doc["ip"], 16);
  if (!doc["mask"].isNull()) mask = text(doc["mask"], 16);
  if (!doc["gateway"].isNull()) gateway = text(doc["gateway"], 16);
  if (doc["channels"].is<JsonArrayConst>()) {
    channels.clear();
    for (JsonVariantConst v : doc["channels"].as<JsonArrayConst>()) {
      if (channels.size() >= kMaxChannels) break;
      ChannelConfig c;
      c.channel = v["channel"].as<int>();
      if (c.channel <= 0) continue;
      c.label = text(v["label"], 40);
      c.address = v["address"].as<int>();
      if (c.address < 0 || c.address > 63999 * 512) c.address = 0;
      c.wide = v["wide"].as<bool>();
      channels.push_back(std::move(c));
    }
  }
  if (secrets) {
    if (doc["users"].is<JsonArrayConst>()) {
      users.clear();
      int spots = 0, lms = 0;
      for (JsonVariantConst v : doc["users"].as<JsonArrayConst>()) {
        User u{text(v["name"], 40), v["lm"].as<bool>(), text(v["token"], 64)};
        if (u.name.empty()) continue;
        if (u.lightManager ? lms >= static_cast<int>(kMaxLightManagers) : spots >= kSpots) continue;
        (u.lightManager ? lms : spots)++;
        users.push_back(std::move(u));
      }
    }
    if (!doc["adminName"].isNull()) adminName = text(doc["adminName"], 40);
    if (adminName.empty()) adminName = "admin";
    if (!doc["adminSalt"].isNull()) adminSalt = text(doc["adminSalt"], 64);
    if (!doc["adminHash"].isNull()) adminHash = text(doc["adminHash"], 64);
    if (!doc["adminToken"].isNull()) adminToken = text(doc["adminToken"], 64);
  }
  return true;
}

// ---- NotesBook -----------------------------------------------------------

bool NotesBook::Entry::empty() const {
  for (const auto &s : steps) {
    if (!s.empty()) return false;
  }
  return true;
}

NotesBook::NotesBook() { clear(); }

void NotesBook::clear() {
  cues.clear();
  for (int i = 0; i < kSpots; ++i) {
    spots[i] = Spot{"Follow " + std::to_string(i + 1), "", kDefaultColors[i]};
  }
}

const std::vector<Step> &NotesBook::steps(const std::string &key, int spot) const {
  static const std::vector<Step> kNone;
  auto it = cues.find(key);
  if (it == cues.end() || spot < 0 || spot >= kSpots) return kNone;
  return it->second.steps[spot];
}

bool NotesBook::setStepsJson(const std::string &key, int spot, const std::string &json, std::string &error) {
  if (key.empty() || key.size() > 64 || spot < 0 || spot >= kSpots) {
    error = "bad cue key or spot";
    return false;
  }
  JsonDocument doc;
  if (!parse(doc, json, error)) return false;
  if (!doc["steps"].is<JsonArrayConst>()) {
    error = "missing steps array";
    return false;
  }
  if (!cues.count(key) && cues.size() >= kMaxNotedCues) {
    error = "too many cues with notes";
    return false;
  }
  Entry &e = cues[key];
  if (!doc["list"].isNull()) e.list = doc["list"].as<int>();
  if (!doc["number"].isNull()) e.number = text(doc["number"], 16);
  if (!doc["label"].isNull()) e.label = text(doc["label"], 80);
  readSteps(doc["steps"].as<JsonArrayConst>(), e.steps[spot]);
  if (e.empty()) cues.erase(key);
  return true;
}

bool NotesBook::setSpotsJson(const std::string &json, std::string &error) {
  JsonDocument doc;
  if (!parse(doc, json, error)) return false;
  if (!doc.is<JsonArrayConst>()) {
    error = "expected an array of spots";
    return false;
  }
  readSpots(doc.as<JsonArrayConst>(), spots);
  return true;
}

std::string NotesBook::toJson() const {
  JsonDocument doc;
  doc["format"] = "eos-follow-notes";
  doc["version"] = 1;
  JsonArray sp = doc["spots"].to<JsonArray>();
  for (const Spot &s : spots) {
    JsonObject o = sp.add<JsonObject>();
    o["name"] = s.name;
    o["op"] = s.op;
    o["color"] = s.color;
  }
  JsonObject cs = doc["cues"].to<JsonObject>();
  for (const auto &kv : cues) {
    JsonObject o = cs[kv.first].to<JsonObject>();
    o["list"] = kv.second.list;
    o["number"] = kv.second.number;
    o["label"] = kv.second.label;
    JsonObject st = o["steps"].to<JsonObject>();
    for (int i = 0; i < kSpots; ++i) {
      if (!kv.second.steps[i].empty()) writeSteps(st[std::to_string(i + 1)].to<JsonArray>(), kv.second.steps[i]);
    }
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}

bool NotesBook::fromJson(const std::string &json, std::string &error) {
  JsonDocument doc;
  if (!parse(doc, json, error)) return false;
  if (doc["format"] != "eos-follow-notes") {
    error = "not an Eos Follow notes file";
    return false;
  }
  clear();
  readSpots(doc["spots"].as<JsonArrayConst>(), spots);
  for (JsonPairConst kv : doc["cues"].as<JsonObjectConst>()) {
    if (cues.size() >= kMaxNotedCues) break;
    Entry e;
    e.list = kv.value()["list"].as<int>();
    e.number = text(kv.value()["number"], 16);
    e.label = text(kv.value()["label"], 80);
    for (JsonPairConst s : kv.value()["steps"].as<JsonObjectConst>()) {
      int spot = std::atoi(s.key().c_str()) - 1;
      if (spot >= 0 && spot < kSpots) readSteps(s.value().as<JsonArrayConst>(), e.steps[spot]);
    }
    if (!e.empty()) cues[kv.key().c_str()] = std::move(e);
  }
  return true;
}

// ---- SpotTracker ---------------------------------------------------------

// 0, or -1 when the first step waits for the operator ("in cue").
static int startStep(const std::vector<Step> &steps) {
  return !steps.empty() && steps[0].when == "cue" ? -1 : 0;
}

void SpotTracker::cueChanged(const std::string &key, const NotesBook &book) {
  key_ = key;
  for (int i = 0; i < kSpots; ++i) {
    states_[i].onAtCueStart = states_[i].on;
    states_[i].step = states_[i].start = startStep(book.steps(key, i));
    recompute(i, book);
  }
}

void SpotTracker::notesChanged(const NotesBook &book) {
  for (int i = 0; i < kSpots; ++i) recompute(i, book);
}

bool SpotTracker::next(int spot, const NotesBook &book) {
  if (spot < 0 || spot >= kSpots) return false;
  int count = static_cast<int>(book.steps(key_, spot).size());
  if (states_[spot].step >= count - 1) return false;
  states_[spot].step++;
  recompute(spot, book);
  return true;
}

bool SpotTracker::prev(int spot, const NotesBook &book) {
  if (spot < 0 || spot >= kSpots || states_[spot].step <= states_[spot].start) return false;
  states_[spot].step--;
  recompute(spot, book);
  return true;
}

void SpotTracker::reset(int spot, const NotesBook &book) {
  if (spot < 0 || spot >= kSpots) return;
  states_[spot].step = startStep(book.steps(key_, spot));
  recompute(spot, book);
}

void SpotTracker::recompute(int spot, const NotesBook &book) {
  State &s = states_[spot];
  const auto &steps = book.steps(key_, spot);
  int start = startStep(steps);
  if (s.step == s.start || s.step < start) s.step = start;
  s.start = start;
  if (s.step >= static_cast<int>(steps.size())) s.step = steps.empty() ? 0 : static_cast<int>(steps.size()) - 1;
  s.on = s.onAtCueStart;
  for (int i = 0; i <= s.step && i < static_cast<int>(steps.size()); ++i) {
    if (steps[i].action == "in") s.on = true;
    if (steps[i].action == "out") s.on = false;
  }
}

std::string sanitizeFileName(const std::string &name) {
  std::string out;
  for (char c : name) {
    if (out.size() >= 40) break;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
      out += c;
    } else if (!out.empty() && out.back() != '_') {
      out += '_';
    }
  }
  while (!out.empty() && out.back() == '_') out.pop_back();
  return out.empty() ? "default" : out;
}

}  // namespace eos
