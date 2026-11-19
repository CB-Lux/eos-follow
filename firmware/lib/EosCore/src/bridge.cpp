#include "bridge.h"

#include <cstdio>

#include "sha256.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdlib>
#include <set>

namespace eos {

namespace {

constexpr const char *kConfigPath = "/config.json";
constexpr uint32_t kPingMs = 5000;
constexpr uint32_t kStaleMs = 15000;
constexpr uint32_t kFetchTimeoutMs = 5000;
constexpr int kFetchWindow = 16;  // outstanding cue requests
constexpr size_t kOscLogSize = 100;
constexpr uint32_t kLiveMinMs = 100;
constexpr uint32_t kLevelsMinMs = 200;
constexpr uint32_t kHeartbeatMs = 15000;
constexpr uint32_t kSaveDelayMs = 1000;
constexpr uint32_t kSaveRetryMs = 5000;
constexpr uint32_t kFirmwareIdleMs = 60000;   // upload given up after this long without a chunk
constexpr uint32_t kInstallDelayMs = 1500;    // time for the "rebooting" reply to reach the browser

std::string notesPath(const std::string &show) { return "/shows/" + sanitizeFileName(show) + ".json"; }

std::string event(const char *name, const std::string &data) {
  return std::string("event: ") + name + "\ndata: " + data + "\n\n";
}

std::string versionJson(uint32_t v) { return "{\"version\":" + std::to_string(v) + "}"; }

int spotParam(const HttpRequest &req) {
  int spot = std::atoi(req.param("spot").c_str());
  return (spot >= 1 && spot <= kSpots) ? spot - 1 : -1;
}

}  // namespace

// ---- Lifecycle -----------------------------------------------------------

void Bridge::begin(uint32_t now, uint64_t seed) {
  now_ = now;
  rng_.seed(seed ^ (uint64_t(now) << 32) ^ 0x9E3779B97F4A7C15ull);
  std::string json, error;
  if (storage_.read(kConfigPath, json)) config_.fromJson(json, error);
  ensureTokens();
  displayedList_ = config_.cueList > 0 ? config_.cueList : 1;
  rebuildUniverses();
  loadNotesFor("");
}

void Bridge::tick(uint32_t now) {
  now_ = now;
  if (eosConnected_) {
    if (now - lastPing_ >= kPingMs) {
      lastPing_ = now;
      queue(queryPing());
    }
    if (loading_ && expected_ >= 0) {
      while (nextIndex_ < expected_ && nextIndex_ - static_cast<int>(incoming_.size()) < kFetchWindow) {
        queue(queryCue(displayedList_, nextIndex_++));
      }
    }
    if (loading_ && now - fetchActivity_ > kFetchTimeoutMs) {
      if (expected_ < 0) {
        loading_ = false;  // no answer to the count request
        liveDirty_ = true;
      } else {
        publishCues();     // show what arrived
      }
    }
    if (refetchAt_ && now >= refetchAt_) {
      refetchAt_ = 0;
      startCueFetch(now);
    }
  }

  size_t liveBefore = 0, liveAfter = 0;
  for (uint16_t u : universes()) liveBefore += sacn_.hasData(u);
  sacn_.expire(now);
  for (uint16_t u : universes()) liveAfter += sacn_.hasData(u);
  if (liveAfter != liveBefore) levelsDirty_ = true;

  if (fwState_ == FwState::Receiving && now - fwActivity_ > kFirmwareIdleMs) {  // upload stopped half-way
    updater_->abort();
    fwState_ = FwState::Idle;
  }
  if (notesUnsaved_ && now - notesChangedAt_ >= kSaveDelayMs &&
      (saveRetryAt_ == 0 || static_cast<int32_t>(now - saveRetryAt_) >= 0))
    saveNotes();
}

// ---- Eos -----------------------------------------------------------------

bool Bridge::queue(const OscMessage &msg) {
  if (!isAllowedQuery(msg.address)) {
    ++refused_;
    return false;
  }
  if (queries_.size() < 512) queries_.push_back(msg);
  return true;
}

bool Bridge::nextQuery(std::vector<uint8_t> &frame) {
  while (!queries_.empty()) {
    OscMessage msg = std::move(queries_.front());
    queries_.pop_front();
    if (!isAllowedQuery(msg.address)) {  // belt and braces
      ++refused_;
      continue;
    }
    frame = slipEncode(oscEncode(msg));
    ++sent_;
    return true;
  }
  return false;
}

void Bridge::eosConnected(uint32_t now) {
  eosConnected_ = true;
  lastRx_ = lastPing_ = now;
  queries_.clear();
  queue(querySubscribe());
  queue(queryPing());
  startCueFetch(now);
  liveDirty_ = true;
}

void Bridge::eosDisconnected() {
  if (!eosConnected_) return;
  eosConnected_ = false;
  queries_.clear();
  loading_ = false;
  liveDirty_ = true;
}

bool Bridge::eosStale(uint32_t now) const { return eosConnected_ && now - lastRx_ > kStaleMs; }

void Bridge::eosPacket(const uint8_t *data, size_t len, uint32_t now) {
  now_ = now;
  lastRx_ = now;
  std::vector<OscMessage> msgs;
  oscDecodePacket(data, len, msgs);
  for (const auto &m : msgs) {
    if (m.address != "/eos/out/ping") {
      std::string line = std::to_string(now) + " " + m.address;
      for (const auto &a : m.args) line += " " + std::string(1, static_cast<char>(a.type)) + ":" + a.toString();
      oscLog_.push_back(line);
      if (oscLog_.size() > kOscLogSize) oscLog_.pop_front();
    }
    handleEvent(parseEos(m), now);
  }
}

void Bridge::startCueFetch(uint32_t now) {
  if (!eosConnected_) return;
  incoming_.clear();
  expected_ = -1;
  nextIndex_ = 0;
  loading_ = true;
  fetchActivity_ = now;
  queue(queryCueCount(displayedList_));
  liveDirty_ = true;
}

void Bridge::publishCues() {
  cues_.clear();
  for (auto &kv : incoming_) cues_.push_back(kv.second);
  incoming_.clear();
  loading_ = false;
  expected_ = -1;
  ++cuesVersion_;
  cuesDirty_ = liveDirty_ = true;
  // UIDs are known now: re-key the active cue.
  if (hasActive_) setActiveKey(keyFor(activeList_, activeNumber_));
}

std::string Bridge::keyFor(int list, const std::string &number) const {
  for (const auto &c : cues_) {
    if (c.list == list && c.number == number && c.part == 0) return c.key();
  }
  return Cue::fallbackKey(list, number);
}

void Bridge::setActiveKey(const std::string &key) {
  if (key != tracker_.cueKey()) tracker_.cueChanged(key, notes_);
}

void Bridge::handleEvent(const EosEvent &ev, uint32_t now) {
  switch (ev.type) {
    case EventType::ShowName:
      if (ev.text != showName_) {
        if (notesUnsaved_) saveNotes();
        showName_ = ev.text;
        loadNotesFor(showName_);
        liveDirty_ = true;
      }
      break;
    case EventType::CueCount:
      if (loading_ && ev.list == displayedList_) {
        expected_ = ev.count;
        fetchActivity_ = now;
        if (expected_ == 0) publishCues();
      }
      break;
    case EventType::Cue:
      if (ev.list != displayedList_) break;
      if (loading_) {
        incoming_[ev.cue.index] = ev.cue;
        fetchActivity_ = now;
        if (expected_ >= 0 && static_cast<int>(incoming_.size()) >= expected_) publishCues();
      } else {
        auto it = std::find_if(cues_.begin(), cues_.end(), [&](const Cue &c) { return c.index == ev.cue.index; });
        if (it != cues_.end()) *it = ev.cue; else cues_.push_back(ev.cue);
        ++cuesVersion_;
        cuesDirty_ = true;
      }
      break;
    case EventType::CueListChanged:
      if (ev.list == displayedList_) refetchAt_ = now + 300;
      break;
    case EventType::ActiveCue:
      hasActive_ = ev.hasCue;
      if (ev.hasCue) {
        activeList_ = ev.list;
        activeNumber_ = ev.number;
        progress_ = ev.progress;
        setActiveKey(keyFor(ev.list, ev.number));
        if (config_.cueList == 0 && ev.list != displayedList_) {
          displayedList_ = ev.list;
          startCueFetch(now);
        }
      } else {
        progress_ = 0;
      }
      liveDirty_ = true;
      break;
    case EventType::PendingCue:
      hasPending_ = ev.hasCue;
      pendingList_ = ev.list;
      pendingNumber_ = ev.number;
      liveDirty_ = true;
      break;
    case EventType::ActiveCueText:
      activeText_ = ev.text;
      liveDirty_ = true;
      break;
    case EventType::PendingCueText:
      pendingText_ = ev.text;
      liveDirty_ = true;
      break;
    case EventType::Patch: {
      auto want = patchWanted_.find(ev.patch.channel);
      if (want == patchWanted_.end() || ev.patch.part > 1) break;
      patchWanted_.erase(want);
      int address = ev.patch.intensityAddress > 0 ? ev.patch.intensityAddress : ev.patch.address;
      for (auto &c : config_.channels) {
        if (c.channel != ev.patch.channel) continue;
        c.address = address;
        if (c.label.empty()) c.label = ev.patch.label;
      }
      saveConfig();
      rebuildUniverses();
      break;
    }
    default:
      break;
  }
}

// ---- sACN ----------------------------------------------------------------

void Bridge::sacnPacket(const uint8_t *data, size_t len, uint32_t now) {
  SacnPacket p;
  if (parseSacn(data, len, p) && sacn_.feed(p, now)) levelsDirty_ = true;
}

std::vector<uint16_t> Bridge::universes() const {
  std::set<uint16_t> set;
  for (const auto &c : config_.channels) {
    if (c.address > 0) set.insert(eosUniverse(c.address));
  }
  return std::vector<uint16_t>(set.begin(), set.end());
}

void Bridge::rebuildUniverses() {
  sacn_.clear();
  for (uint16_t u : universes()) sacn_.watch(u);
  ++connectionVersion_;
  levelsDirty_ = true;
}

int Bridge::levelPercent(const ChannelConfig &c) const {
  if (c.address <= 0) return -1;
  uint16_t u = eosUniverse(c.address), a = eosAddress(c.address);
  int coarse = sacn_.level(u, a);
  if (coarse < 0) return -1;
  if (c.wide && a < 512) {
    int fine = sacn_.level(u, a + 1);
    if (fine >= 0) return ((coarse * 256 + fine) * 100 + 32767) / 65535;
  }
  return (coarse * 100 + 127) / 255;
}

// ---- Users ----------------------------------------------------------------

std::string Bridge::newToken() {
  char buf[33];
  std::snprintf(buf, sizeof buf, "%016llx%016llx", static_cast<unsigned long long>(rng_()),
                static_cast<unsigned long long>(rng_()));
  return buf;
}

// Every user and the admin need a token; missing ones (new install, old config) are made and saved.
void Bridge::ensureTokens() {
  bool changed = false;
  if (config_.adminToken.empty()) {
    config_.adminToken = newToken();
    changed = true;
  }
  for (auto &u : config_.users) {
    if (u.token.empty()) {
      u.token = newToken();
      changed = true;
    }
  }
  if (changed) saveConfig();
}

void Bridge::resetAdmin() {
  config_.adminName = "admin";
  config_.adminSalt.clear();
  config_.adminHash.clear();
  config_.adminToken = newToken();
  loginFails_ = 0;
  saveConfig();
}

Caller Bridge::caller(const HttpRequest &req) const {
  Caller who;
  auto it = req.headers.find("x-eos-follow-token");
  if (it == req.headers.end() || it->second.empty()) return who;
  const std::string &tok = it->second;
  if (tok == config_.adminToken) {
    who.role = Role::Admin;
    who.name = config_.adminName;
    return who;
  }
  for (const auto &u : config_.users) {
    if (u.token == tok) {
      who.role = u.lightManager ? Role::LightManager : Role::Spot;
      who.spot = config_.spotOf(u);
      who.name = u.name;
      return who;
    }
  }
  return who;
}

namespace {
const char *roleName(Role r) {
  switch (r) {
    case Role::Spot: return "spot";
    case Role::LightManager: return "lm";
    case Role::Admin: return "admin";
    default: return "guest";
  }
}
}  // namespace

// Login, who-am-I, users and admin account.
HttpResponse Bridge::handleAuth(const HttpRequest &req, const Caller &who, uint32_t now) {
  const std::string &p = req.path;
  const bool get = req.method == "GET";
  std::string error;

  if (p == "/api/whoami" && get) {
    JsonDocument doc;
    doc["role"] = roleName(who.role);
    doc["name"] = who.name;
    if (who.spot >= 0) doc["spot"] = who.spot + 1;
    std::string out;
    serializeJson(doc, out);
    return HttpResponse::json(out);
  }

  if (p == "/api/login" && !get) {
    JsonDocument doc;
    if (deserializeJson(doc, req.body) || !doc.is<JsonObject>()) return HttpResponse::error(400, "bad request");
    std::string token, name;
    if (!doc["admin"].isNull()) {
      if (loginLockedUntil_ && static_cast<int32_t>(now - loginLockedUntil_) < 0)
        return HttpResponse::error(429, "too many wrong passwords – wait 30 s");
      const std::string user = doc["admin"].as<std::string>();
      const std::string pass = doc["password"].as<std::string>();
      if (user != config_.adminName || !config_.checkAdminPassword(pass)) {
        if (++loginFails_ >= 5) {
          loginFails_ = 0;
          loginLockedUntil_ = (now + 30000) | 1;
        }
        return HttpResponse::error(403, "wrong user name or password");
      }
      loginFails_ = 0;
      loginLockedUntil_ = 0;
      token = config_.adminToken;
      name = config_.adminName;
    } else {
      name = doc["user"].as<std::string>();
      for (const auto &u : config_.users) {
        if (u.name == name) token = u.token;
      }
      if (token.empty()) return HttpResponse::error(404, "no such user");
    }
    JsonDocument out;
    out["token"] = token;
    out["name"] = name;
    std::string s;
    serializeJson(out, s);
    return HttpResponse::json(s);
  }

  if (p == "/api/users" && !get) {
    if (who.role != Role::Admin) return HttpResponse::error(403, "not allowed");
    JsonDocument doc;
    if (deserializeJson(doc, req.body) || !doc.is<JsonArray>()) return HttpResponse::error(400, "expected an array of users");
    std::vector<User> next;
    int spots = 0, lms = 0;
    for (JsonVariantConst v : doc.as<JsonArrayConst>()) {
      User u;
      u.name = v["name"].as<std::string>();
      while (!u.name.empty() && u.name.back() == ' ') u.name.pop_back();
      if (u.name.empty()) continue;
      if (u.name.size() > 40) u.name.resize(40);
      u.lightManager = std::string(v["role"] | "spot") == "lm";
      for (const auto &x : next) {
        if (x.name == u.name) return HttpResponse::error(400, "two users with the same name: " + u.name);
      }
      if (u.lightManager ? lms >= static_cast<int>(kMaxLightManagers) : spots >= kSpots)
        return HttpResponse::error(400, u.lightManager ? "at most 4 light managers" : "at most 10 follow-spot users");
      (u.lightManager ? lms : spots)++;
      for (const auto &old : config_.users) {
        if (old.name == u.name) u.token = old.token;  // same person stays logged in
      }
      if (u.token.empty()) u.token = newToken();
      next.push_back(std::move(u));
    }
    config_.users = std::move(next);
    saveConfig();
    liveDirty_ = true;
    return HttpResponse::json(config_.toJson(false));
  }

  if (p == "/api/admin" && !get) {
    if (who.role != Role::Admin) return HttpResponse::error(403, "not allowed");
    JsonDocument doc;
    if (deserializeJson(doc, req.body) || !doc.is<JsonObject>()) return HttpResponse::error(400, "bad request");
    const std::string name = doc["name"] | "";
    const std::string pass = doc["password"] | "";
    if (!name.empty()) config_.adminName = name.substr(0, 40);
    if (!pass.empty()) {
      if (pass.size() < 4) return HttpResponse::error(400, "password: at least 4 characters");
      config_.adminSalt = newToken().substr(0, 16);
      config_.adminHash = sha256Hex(config_.adminSalt + pass);
      config_.adminToken = newToken();  // other admin devices must log in again
    }
    saveConfig();
    JsonDocument out;
    out["token"] = config_.adminToken;
    out["name"] = config_.adminName;
    std::string s;
    serializeJson(out, s);
    return HttpResponse::json(s);
  }
  return HttpResponse::error(404, "unknown API call");
}

// ---- Firmware update -------------------------------------------------------

bool Bridge::installDue(uint32_t now) {
  if (fwState_ != FwState::Ready || !installAt_ || static_cast<int32_t>(now - installAt_) < 0) return false;
  installAt_ = 0;
  if (notesUnsaved_) saveNotes();  // nothing typed in the last second gets lost
  return true;
}

HttpResponse Bridge::handleFirmware(const HttpRequest &req, const Caller &who, uint32_t now) {
  const std::string &p = req.path;
  const bool get = req.method == "GET";
  std::string error;
  auto state = [&] {
    JsonDocument doc;
    doc["supported"] = updater_ != nullptr;
    doc["version"] = kFirmwareVersion;
    doc["state"] = fwState_ == FwState::Idle ? "idle" : fwState_ == FwState::Receiving ? "receiving" : "ready";
    doc["next"] = fwNext_;
    std::string out;
    serializeJson(doc, out);
    return HttpResponse::json(out);
  };
  if (who.role != Role::Admin) return HttpResponse::error(403, "not allowed");
  if (p == "/api/firmware" && get) return state();
  if (get) return HttpResponse::error(405, "use POST");
  if (!updater_) return HttpResponse::error(501, "no firmware update on this bridge");
  if (fwState_ == FwState::Ready) return HttpResponse::error(409, "installing – the bridge restarts");

  if (p == "/api/firmware/begin") {
    JsonDocument doc;
    deserializeJson(doc, req.body);
    const long size = doc["size"] | 0L;
    if (size <= 0 || size > 8L * 1024 * 1024) return HttpResponse::error(400, "bad size");
    if (fwState_ == FwState::Receiving) updater_->abort();
    fwState_ = FwState::Idle;
    if (!updater_->begin(static_cast<size_t>(size), error)) return HttpResponse::error(400, error);
    fwState_ = FwState::Receiving;
    fwNext_ = 0;
    fwActivity_ = now;
    return state();
  }
  if (p == "/api/firmware/abort") {
    if (fwState_ == FwState::Receiving) updater_->abort();
    fwState_ = FwState::Idle;
    return state();
  }
  if (fwState_ != FwState::Receiving) return HttpResponse::error(409, "no upload started");
  if (p == "/api/firmware/chunk") {
    if (req.param("n") != std::to_string(fwNext_)) return HttpResponse::error(409, "expected chunk " + std::to_string(fwNext_));
    if (!updater_->chunk(req.body, error)) {
      updater_->abort();
      fwState_ = FwState::Idle;
      return HttpResponse::error(400, error);
    }
    ++fwNext_;
    fwActivity_ = now;
    return state();
  }
  if (p == "/api/firmware/finish") {
    if (!updater_->finish(error)) {
      updater_->abort();
      fwState_ = FwState::Idle;
      return HttpResponse::error(400, error);
    }
    fwState_ = FwState::Ready;
    installAt_ = (now + kInstallDelayMs) | 1;
    return HttpResponse::json("{\"rebooting\":true}");
  }
  return HttpResponse::error(404, "unknown API call");
}

// ---- Storage -------------------------------------------------------------

void Bridge::loadNotesFor(const std::string &show) {
  std::string json, error;
  notes_.clear();
  if (storage_.read(notesPath(show), json)) notes_.fromJson(json, error);
  notesUnsaved_ = false;
  tracker_.notesChanged(notes_);
  ++notesVersion_;
  notesDirty_ = true;
}

void Bridge::saveNotes() {
  const bool ok = storage_.write(notesPath(showName_), notes_.toJson());
  if (ok) notesUnsaved_ = false;
  saveRetryAt_ = ok ? 0 : (now_ + kSaveRetryMs) | 1;  // 0 = no retry pending  // a broken card is not hammered on every loop pass
  if (ok != lastSaveOk_) liveDirty_ = true;
  lastSaveOk_ = ok;
}

void Bridge::saveConfig() {
  const bool ok = storage_.write(kConfigPath, config_.toJson());
  if (ok != lastSaveOk_) liveDirty_ = true;
  lastSaveOk_ = ok;
  ++configVersion_;
  configDirty_ = true;
}

// ---- JSON views ----------------------------------------------------------

std::string Bridge::liveJson() const {
  JsonDocument doc;
  doc["eos"] = config_.eosIp.empty() ? "unconfigured" : (eosConnected_ ? "connected" : "connecting");
  doc["show"] = showName_;
  doc["saved"] = !(notesUnsaved_ && !lastSaveOk_);
  doc["spotCount"] = config_.spotUsers() > 0 ? config_.spotUsers() : kSpots;
  doc["list"] = displayedList_;
  doc["loading"] = loading_;
  if (hasActive_) {
    JsonObject a = doc["active"].to<JsonObject>();
    a["list"] = activeList_;
    a["number"] = activeNumber_;
    a["key"] = tracker_.cueKey();
    a["progress"] = progress_;
  } else {
    doc["active"] = nullptr;
  }
  if (hasPending_) {
    JsonObject p = doc["pending"].to<JsonObject>();
    p["list"] = pendingList_;
    p["number"] = pendingNumber_;
    p["key"] = keyFor(pendingList_, pendingNumber_);
  } else {
    doc["pending"] = nullptr;
  }
  doc["activeText"] = activeText_;
  doc["pendingText"] = pendingText_;
  JsonArray spots = doc["spots"].to<JsonArray>();
  for (int i = 0; i < kSpots; ++i) {
    JsonObject s = spots.add<JsonObject>();
    s["step"] = tracker_.state(i).step;
    s["on"] = tracker_.state(i).on;
  }
  JsonObject v = doc["versions"].to<JsonObject>();
  v["cues"] = cuesVersion_;
  v["notes"] = notesVersion_;
  v["config"] = configVersion_;
  JsonObject q = doc["queries"].to<JsonObject>();
  q["sent"] = sent_;
  q["refused"] = refused_;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string Bridge::levelsJson() const {
  JsonDocument doc;
  for (const auto &c : config_.channels) {
    int level = levelPercent(c);
    if (level >= 0) doc[std::to_string(c.channel)] = level; else doc[std::to_string(c.channel)] = nullptr;
  }
  std::string out;
  serializeJson(doc, out);
  return out.empty() || out == "null" ? "{}" : out;
}

std::string Bridge::oscLogJson() const {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto &line : oscLog_) arr.add(line);
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string Bridge::cuesJson() const {
  JsonDocument doc;
  doc["list"] = displayedList_;
  doc["version"] = cuesVersion_;
  JsonArray arr = doc["cues"].to<JsonArray>();
  for (const auto &c : cues_) {
    JsonObject o = arr.add<JsonObject>();
    o["key"] = c.key();
    o["number"] = c.number;
    if (c.part) o["part"] = c.part;
    o["label"] = c.label;
    o["up"] = formatTime(c.up);
    o["down"] = formatTime(c.down);
    if (c.upDelay > 0) o["delay"] = formatTime(c.upDelay);
    if (c.follow >= 0) o["follow"] = formatTime(c.follow);
    if (c.hang >= 0) o["hang"] = formatTime(c.hang);
    if (!c.mark.empty()) o["mark"] = c.mark;
    if (!c.block.empty()) o["block"] = c.block;
    if (!c.notes.empty()) o["notes"] = c.notes;
    if (!c.scene.empty()) o["scene"] = c.scene;
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}

// ---- Server-Sent Events --------------------------------------------------

std::string Bridge::sseSnapshot() const {
  return "retry: 2000\n\n" + event("live", liveJson()) + event("levels", levelsJson());
}

bool Bridge::nextEvent(std::string &chunk, uint32_t now) {
  if (configDirty_) {
    configDirty_ = false;
    chunk = event("config", versionJson(configVersion_));
    return true;
  }
  if (cuesDirty_) {
    cuesDirty_ = false;
    chunk = event("cues", versionJson(cuesVersion_));
    return true;
  }
  if (notesDirty_) {
    notesDirty_ = false;
    chunk = event("notes", versionJson(notesVersion_));
    return true;
  }
  if (liveDirty_ && now - lastLive_ >= kLiveMinMs) {
    liveDirty_ = false;
    lastLive_ = lastHeartbeat_ = now;
    chunk = event("live", liveJson());
    return true;
  }
  if (levelsDirty_ && now - lastLevels_ >= kLevelsMinMs) {
    levelsDirty_ = false;
    lastLevels_ = now;
    chunk = event("levels", levelsJson());
    return true;
  }
  if (now - lastHeartbeat_ >= kHeartbeatMs) {
    lastHeartbeat_ = now;
    chunk = ": keepalive\n\n";
    return true;
  }
  return false;
}

// ---- HTTP API ------------------------------------------------------------

HttpResponse Bridge::handle(const HttpRequest &req, uint32_t now) {
  now_ = now;
  if (req.path.compare(0, 5, "/api/") != 0) return HttpResponse::error(404, "not found");
  return handleApi(req, now);
}

HttpResponse Bridge::handleApi(const HttpRequest &req, uint32_t now) {
  const std::string &p = req.path;
  const bool get = req.method == "GET";
  const bool put = req.method == "PUT" || req.method == "POST";
  std::string error;
  const Caller who = caller(req);
  const bool loggedIn = who.role != Role::Guest;
  const bool manager = who.role == Role::Admin || who.role == Role::LightManager;
  auto forbidden = [] { return HttpResponse::error(403, "not allowed"); };
  // Spot users may only change their own spot; light managers and the admin all spots.
  auto mayChangeSpot = [&](int spot) { return manager || (who.role == Role::Spot && who.spot == spot); };

  if (p == "/api/whoami" || p == "/api/login" || p == "/api/users" || p == "/api/admin") return handleAuth(req, who, now);
  if (p.compare(0, 13, "/api/firmware") == 0) return handleFirmware(req, who, now);
  if (p == "/api/state" && get) return HttpResponse::json(liveJson());
  if (p == "/api/cues" && get) return HttpResponse::json(cuesJson());
  if (p == "/api/levels" && get) return HttpResponse::json(levelsJson());
  if (p == "/api/notes" && get) return HttpResponse::json(notes_.toJson());
  if (p == "/api/config" && get) return HttpResponse::json(config_.toJson(false));

  if (p == "/api/notes/cue" && put) {
    int spot = spotParam(req);
    if (spot >= 0 && !mayChangeSpot(spot)) return forbidden();
    if (spot < 0 || !notes_.setStepsJson(req.param("key"), spot, req.body, error)) {
      return HttpResponse::error(400, error.empty() ? "bad spot" : error);
    }
    tracker_.notesChanged(notes_);
    ++notesVersion_;
    notesDirty_ = liveDirty_ = notesUnsaved_ = true;
    notesChangedAt_ = now;
    return HttpResponse::json(versionJson(notesVersion_));
  }

  if (p == "/api/spots" && put) {
    if (!loggedIn) return forbidden();
    NotesBook next = notes_;
    if (!next.setSpotsJson(req.body, error)) return HttpResponse::error(400, error);
    if (!manager) {  // a follow-spot user may only rename / recolour their own spot
      for (int i = 0; i < kSpots; ++i) {
        const Spot &a = next.spots[i], &b = notes_.spots[i];
        if (i != who.spot && (a.name != b.name || a.op != b.op || a.color != b.color)) return forbidden();
      }
    }
    notes_.spots = next.spots;
    ++notesVersion_;
    notesDirty_ = notesUnsaved_ = true;
    notesChangedAt_ = now;
    return HttpResponse::json(versionJson(notesVersion_));
  }

  if ((p == "/api/spot/next" || p == "/api/spot/prev" || p == "/api/spot/reset") && put) {
    int spot = spotParam(req);
    if (spot < 0) return HttpResponse::error(400, "spot must be 1-10");
    if (!mayChangeSpot(spot)) return forbidden();
    if (p == "/api/spot/next") tracker_.next(spot, notes_);
    else if (p == "/api/spot/prev") tracker_.prev(spot, notes_);
    else tracker_.reset(spot, notes_);
    liveDirty_ = true;
    return HttpResponse::json("{\"step\":" + std::to_string(tracker_.state(spot).step) + "}");
  }

  if (p == "/api/config" && put) {
    if (!loggedIn) return forbidden();
    Config next = config_;
    if (!next.fromJson(req.body, error, false)) return HttpResponse::error(400, error);
    if (who.role != Role::Admin) {  // only the admin changes the bridge's own network settings
      next.dhcp = config_.dhcp;
      next.ip = config_.ip;
      next.mask = config_.mask;
      next.gateway = config_.gateway;
    }
    const bool networkChanged = next.dhcp != config_.dhcp || next.ip != config_.ip || next.mask != config_.mask ||
                                next.gateway != config_.gateway;
    const bool listChanged = next.cueList != config_.cueList;
    config_ = next;
    saveConfig();
    rebuildUniverses();
    if (listChanged) {
      displayedList_ = config_.cueList > 0 ? config_.cueList : (hasActive_ ? activeList_ : 1);
      startCueFetch(now);
    }
    liveDirty_ = true;
    return HttpResponse::json(std::string("{\"rebootRequired\":") + (networkChanged ? "true" : "false") + "}");
  }

  if (p == "/api/patch/fetch" && put) {
    if (!loggedIn) return forbidden();
    if (!eosConnected_) return HttpResponse::error(503, "not connected to Eos");
    int n = 0;
    for (const auto &c : config_.channels) {
      patchWanted_[c.channel] = true;
      n += queue(queryPatch(c.channel));
    }
    return HttpResponse::json("{\"requested\":" + std::to_string(n) + "}");
  }

  if (p == "/api/cues/refresh" && put) {
    if (!loggedIn) return forbidden();
    startCueFetch(now);
    return HttpResponse::json("{}");
  }

  if (p == "/api/backup" && get) {
    HttpResponse r = HttpResponse::json(notes_.toJson());
    r.extraHeaders = "Content-Disposition: attachment; filename=\"eos-follow-" + sanitizeFileName(showName_) + ".json\"\r\n";
    return r;
  }

  if (p == "/api/backup" && put) {
    if (!manager) return forbidden();
    NotesBook incoming;
    if (!incoming.fromJson(req.body, error)) return HttpResponse::error(400, error);
    notes_ = incoming;
    tracker_.notesChanged(notes_);
    ++notesVersion_;
    notesDirty_ = liveDirty_ = true;
    saveNotes();
    return HttpResponse::json(versionJson(notesVersion_));
  }

  if (p == "/api/debug/osc" && get) return HttpResponse::json(oscLogJson());
  if (p == "/api/status" && get) {
    JsonDocument doc;
    doc["firmware"] = kFirmwareVersion;
    doc["uptime"] = now / 1000;
    doc["show"] = showName_;
    doc["storage"] = !storage_.available() ? "missing" : (lastSaveOk_ ? "ok" : "error");
    doc["notesFile"] = notesPath(showName_);
    doc["eos"] = eosConnected_ ? "connected" : "disconnected";
    doc["queriesSent"] = sent_;
    doc["queriesRefused"] = refused_;
    JsonArray u = doc["universes"].to<JsonArray>();
    for (uint16_t n : universes()) {
      JsonObject o = u.add<JsonObject>();
      o["universe"] = n;
      o["live"] = sacn_.hasData(n);
    }
    std::string out;
    serializeJson(doc, out);
    return HttpResponse::json(out);
  }

  return HttpResponse::error(get || put ? 404 : 405, "unknown API call");
}

}  // namespace eos
