#include "bridge.h"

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

void Bridge::begin(uint32_t now) {
  now_ = now;
  std::string json, error;
  if (storage_.read(kConfigPath, json)) config_.fromJson(json, error);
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

  if (p == "/api/state" && get) return HttpResponse::json(liveJson());
  if (p == "/api/cues" && get) return HttpResponse::json(cuesJson());
  if (p == "/api/levels" && get) return HttpResponse::json(levelsJson());
  if (p == "/api/notes" && get) return HttpResponse::json(notes_.toJson());
  if (p == "/api/config" && get) return HttpResponse::json(config_.toJson());

  if (p == "/api/notes/cue" && put) {
    int spot = spotParam(req);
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
    if (!notes_.setSpotsJson(req.body, error)) return HttpResponse::error(400, error);
    ++notesVersion_;
    notesDirty_ = notesUnsaved_ = true;
    notesChangedAt_ = now;
    return HttpResponse::json(versionJson(notesVersion_));
  }

  if ((p == "/api/spot/next" || p == "/api/spot/prev" || p == "/api/spot/reset") && put) {
    int spot = spotParam(req);
    if (spot < 0) return HttpResponse::error(400, "spot must be 1-10");
    if (p == "/api/spot/next") tracker_.next(spot, notes_);
    else if (p == "/api/spot/prev") tracker_.prev(spot, notes_);
    else tracker_.reset(spot, notes_);
    liveDirty_ = true;
    return HttpResponse::json("{\"step\":" + std::to_string(tracker_.state(spot).step) + "}");
  }

  if (p == "/api/config" && put) {
    Config next = config_;
    if (!next.fromJson(req.body, error)) return HttpResponse::error(400, error);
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
    if (!eosConnected_) return HttpResponse::error(503, "not connected to Eos");
    int n = 0;
    for (const auto &c : config_.channels) {
      patchWanted_[c.channel] = true;
      n += queue(queryPatch(c.channel));
    }
    return HttpResponse::json("{\"requested\":" + std::to_string(n) + "}");
  }

  if (p == "/api/cues/refresh" && put) {
    startCueFetch(now);
    return HttpResponse::json("{}");
  }

  if (p == "/api/backup" && get) {
    HttpResponse r = HttpResponse::json(notes_.toJson());
    r.extraHeaders = "Content-Disposition: attachment; filename=\"eos-follow-" + sanitizeFileName(showName_) + ".json\"\r\n";
    return r;
  }

  if (p == "/api/backup" && put) {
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
