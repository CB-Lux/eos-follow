#include <unity.h>

#include <cstring>
#include <map>

#include "bridge.h"
#include "eos.h"
#include "http.h"
#include "model.h"
#include "osc.h"
#include "sacn.h"
#include "sha256.h"

using namespace eos;

void setUp() {}
void tearDown() {}

// ---- helpers -------------------------------------------------------------

static std::vector<OscMessage> decodeAll(const std::vector<uint8_t> &packet) {
  std::vector<OscMessage> out;
  oscDecodePacket(packet.data(), packet.size(), out);
  return out;
}

static OscMessage cueReply(int list, const char *number, int index, const char *uid, const char *label,
                           int up, int down) {
  OscMessage m;
  m.address = "/eos/out/get/cue/" + std::to_string(list) + "/" + number + "/0/list/0/1";  // as a real Eos sends it
  m.args = {OscArg::ofInt(index), OscArg::ofString(uid), OscArg::ofString(label),
            OscArg::ofInt(up), OscArg::ofInt(-1), OscArg::ofInt(down), OscArg::ofInt(-1)};
  for (int i = 7; i <= 15; ++i) m.args.push_back(OscArg::ofInt(-1));
  for (int i = 16; i <= 19; ++i) m.args.push_back(OscArg::ofString(""));
  m.args.push_back(OscArg::ofInt(-1));  // 20 follow
  m.args.push_back(OscArg::ofInt(-1));  // 21 hang
  return m;
}

static std::vector<uint8_t> sacnPacket(uint16_t universe, uint8_t priority, uint8_t cidByte,
                                       const std::map<int, uint8_t> &levels, bool terminated = false) {
  std::vector<uint8_t> b(126 + 512, 0);
  b[1] = 0x10;
  const char id[] = "ASC-E1.17";
  std::memcpy(&b[4], id, 9);
  b[21] = 0x04;                       // root vector
  std::memset(&b[22], cidByte, 16);   // CID
  b[43] = 0x02;                       // framing vector
  b[108] = priority;
  b[112] = terminated ? 0x40 : 0;
  b[113] = universe >> 8;
  b[114] = universe & 0xFF;
  b[117] = 0x02;
  b[118] = 0xA1;
  b[122] = 1;                         // address increment
  b[123] = 513 >> 8;
  b[124] = 513 & 0xFF;
  b[125] = 0;                         // start code
  for (auto &kv : levels) b[125 + kv.first] = kv.second;
  return b;
}

class MemStorage : public Storage {
 public:
  std::map<std::string, std::string> files;
  bool failWrites = false;
  int writes = 0;
  bool read(const std::string &path, std::string &out) override {
    auto it = files.find(path);
    if (it == files.end()) return false;
    out = it->second;
    return true;
  }
  bool write(const std::string &path, const std::string &data) override {
    ++writes;
    if (failWrites) return false;
    files[path] = data;
    return true;
  }
};

static void feed(Bridge &b, const OscMessage &m, uint32_t now) {
  auto bytes = oscEncode(m);
  b.eosPacket(bytes.data(), bytes.size(), now);
}

static std::vector<OscMessage> drainQueries(Bridge &b) {
  std::vector<OscMessage> out;
  std::vector<uint8_t> frame;
  while (b.nextQuery(frame)) {
    SlipDecoder d;
    for (uint8_t byte : frame) {
      if (d.feed(byte)) {
        auto msgs = decodeAll(d.packet());
        out.insert(out.end(), msgs.begin(), msgs.end());
      }
    }
  }
  return out;
}

// Login token used by call() for each bridge (empty = guest).
static std::map<const Bridge *, std::string> gToken;

static HttpResponse call(Bridge &b, const char *method, const std::string &target, const std::string &body = "",
                         uint32_t now = 1000) {
  const std::string &tok = gToken[&b];
  std::string raw = std::string(method) + " " + target + " HTTP/1.1\r\nHost: x\r\n" +
                    (tok.empty() ? "" : "X-Eos-Follow-Token: " + tok + "\r\n") + "Content-Length: " +
                    std::to_string(body.size()) + "\r\n\r\n" + body;
  HttpParser p;
  p.feed(reinterpret_cast<const uint8_t *>(raw.data()), raw.size());
  TEST_ASSERT_TRUE(p.state() == HttpParser::State::Done);
  return b.handle(p.request(), now);
}

static std::string tokenFrom(const HttpResponse &r) {
  const size_t a = r.body.find("\"token\":\"");
  if (a == std::string::npos) return "";
  return r.body.substr(a + 9, r.body.find('"', a + 9) - a - 9);
}

static void loginAdmin(Bridge &b) {
  gToken[&b] = "";
  gToken[&b] = tokenFrom(call(b, "POST", "/api/login", R"({"admin":"admin","password":"password"})"));
  TEST_ASSERT_FALSE(gToken[&b].empty());
}

// ---- OSC / SLIP ------------------------------------------------------------

void test_osc_round_trip() {
  OscMessage m{"/eos/out/get/cue/1/5/0/list/0/12", {OscArg::ofInt(4), OscArg::ofString("uid"), OscArg::ofFloat(2.5f)}};
  auto enc = oscEncode(m);
  TEST_ASSERT_EQUAL(0, enc.size() % 4);
  auto out = decodeAll(enc);
  TEST_ASSERT_EQUAL(1, out.size());
  TEST_ASSERT_EQUAL_STRING(m.address.c_str(), out[0].address.c_str());
  TEST_ASSERT_EQUAL(4, out[0].args[0].i);
  TEST_ASSERT_EQUAL_STRING("uid", out[0].args[1].s.c_str());
  TEST_ASSERT_EQUAL_FLOAT(2.5f, out[0].args[2].f);
}

void test_osc_bundle_flattened() {
  auto a = oscEncode(OscMessage{"/a", {OscArg::ofInt(1)}});
  auto b = oscEncode(OscMessage{"/b", {}});
  std::vector<uint8_t> bundle = {'#', 'b', 'u', 'n', 'd', 'l', 'e', 0, 0, 0, 0, 0, 0, 0, 0, 1};
  for (auto *e : {&a, &b}) {
    uint32_t n = e->size();
    bundle.insert(bundle.end(), {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)});
    bundle.insert(bundle.end(), e->begin(), e->end());
  }
  auto out = decodeAll(bundle);
  TEST_ASSERT_EQUAL(2, out.size());
  TEST_ASSERT_EQUAL_STRING("/b", out[1].address.c_str());
}

void test_osc_rejects_garbage() {
  std::vector<OscMessage> out;
  const uint8_t junk[] = {'/', 'a', 'b'};  // no terminator
  TEST_ASSERT_FALSE(oscDecodePacket(junk, sizeof junk, out));
}

void test_slip_split_and_escaped() {
  std::vector<uint8_t> p1 = {1, 0xC0, 2, 0xDB, 3};
  std::vector<uint8_t> p2 = oscEncode(OscMessage{"/eos/out/ping", {}});
  auto stream = slipEncode(p1);
  auto s2 = slipEncode(p2);
  stream.insert(stream.end(), s2.begin(), s2.end());
  SlipDecoder d;
  std::vector<std::vector<uint8_t>> got;
  for (uint8_t b : stream) {
    if (d.feed(b)) got.push_back(d.packet());
  }
  TEST_ASSERT_EQUAL(2, got.size());
  TEST_ASSERT_TRUE(got[0] == p1);
  TEST_ASSERT_TRUE(got[1] == p2);
}

// ---- Eos parser ------------------------------------------------------------

void test_parse_cue_reply() {
  auto m = cueReply(1, "12.5", 3, "UID-1", "Sunrise", 5000, 3000);
  m.args[20] = OscArg::ofInt(2000);
  EosEvent ev = parseEos(m);
  TEST_ASSERT_TRUE(ev.type == EventType::Cue);
  TEST_ASSERT_EQUAL_STRING("12.5", ev.cue.number.c_str());
  TEST_ASSERT_EQUAL(3, ev.cue.index);
  TEST_ASSERT_EQUAL_STRING("Sunrise", ev.cue.label.c_str());
  TEST_ASSERT_EQUAL(5000, ev.cue.up);
  TEST_ASSERT_EQUAL(-1, ev.cue.upDelay);
  TEST_ASSERT_EQUAL(2000, ev.cue.follow);
  TEST_ASSERT_EQUAL_STRING("UID-1", ev.cue.key().c_str());
}

void test_parse_active_pending_notify() {
  EosEvent a = parseEos(OscMessage{"/eos/out/active/cue/1/7", {OscArg::ofFloat(0.5f)}});
  TEST_ASSERT_TRUE(a.type == EventType::ActiveCue && a.hasCue && a.list == 1 && a.number == "7");
  TEST_ASSERT_EQUAL_FLOAT(0.5f, a.progress);
  EosEvent none = parseEos(OscMessage{"/eos/out/active/cue", {}});
  TEST_ASSERT_TRUE(none.type == EventType::ActiveCue && !none.hasCue);
  // A real Eos also sends the bare address with the progress while a cue is active.
  TEST_ASSERT_TRUE(parseEos(OscMessage{"/eos/out/active/cue", {OscArg::ofFloat(0.5f)}}).type == EventType::None);
  EosEvent t = parseEos(OscMessage{"/eos/out/pending/cue/text", {OscArg::ofString("1/8 Night 5")}});
  TEST_ASSERT_TRUE(t.type == EventType::PendingCueText && t.text == "1/8 Night 5");
  EosEvent n = parseEos(OscMessage{"/eos/out/notify/cue/2", {OscArg::ofInt(1)}});
  TEST_ASSERT_TRUE(n.type == EventType::CueListChanged && n.list == 2);
  TEST_ASSERT_TRUE(parseEos(OscMessage{"/eos/out/get/cue/1/5/0/fx/0/0", {}}).type == EventType::None);
}

void test_parse_patch() {
  OscMessage m{"/eos/out/get/patch/21/1/list/0/1",
               {OscArg::ofInt(0), OscArg::ofString("u"), OscArg::ofString("Ghost spot"), OscArg::ofString("ETC"),
                OscArg::ofString("S4"), OscArg::ofInt(513), OscArg::ofInt(514)}};
  EosEvent ev = parseEos(m);
  TEST_ASSERT_TRUE(ev.type == EventType::Patch);
  TEST_ASSERT_EQUAL(21, ev.patch.channel);
  TEST_ASSERT_EQUAL(513, ev.patch.address);
  TEST_ASSERT_EQUAL(514, ev.patch.intensityAddress);
}

void test_read_only_allow_list() {
  TEST_ASSERT_TRUE(isAllowedQuery("/eos/get/cue/1/count"));
  TEST_ASSERT_TRUE(isAllowedQuery("/eos/subscribe"));
  TEST_ASSERT_TRUE(isAllowedQuery("/eos/ping"));
  const char *forbidden[] = {"/eos/cmd", "/eos/newcmd", "/eos/chan", "/eos/chan/1/intens", "/eos/key/go_0",
                             "/eos/user", "/eos/cue/1/5/fire", "/eos/sub/1", "/eos/get", "/eos/get/*",
                             "/eos/getx/cue", "/eos/get/cue/{1,2}", "/eos/ping/x", ""};
  for (const char *a : forbidden) TEST_ASSERT_FALSE_MESSAGE(isAllowedQuery(a), a);
}

void test_format_time() {
  TEST_ASSERT_EQUAL_STRING("3", formatTime(3000).c_str());
  TEST_ASSERT_EQUAL_STRING("2.5", formatTime(2500).c_str());
  TEST_ASSERT_EQUAL_STRING("1:05", formatTime(65000).c_str());
  TEST_ASSERT_EQUAL_STRING("", formatTime(-1).c_str());
}

// ---- sACN ----------------------------------------------------------------

void test_sacn_parse_and_levels() {
  auto pkt = sacnPacket(2, 100, 0xAA, {{1, 255}, {10, 128}});
  SacnPacket p;
  TEST_ASSERT_TRUE(parseSacn(pkt.data(), pkt.size(), p));
  TEST_ASSERT_EQUAL(2, p.universe);
  TEST_ASSERT_EQUAL(512, p.count);
  SacnUniverses u;
  u.watch(2);
  TEST_ASSERT_EQUAL(-1, u.level(2, 1));
  TEST_ASSERT_TRUE(u.feed(p, 0));
  TEST_ASSERT_EQUAL(255, u.level(2, 1));
  TEST_ASSERT_EQUAL(128, u.level(2, 10));
  TEST_ASSERT_FALSE(u.feed(p, 10));  // unchanged
  u.expire(3000);
  TEST_ASSERT_EQUAL(-1, u.level(2, 1));
  pkt[4] = 'X';
  TEST_ASSERT_FALSE(parseSacn(pkt.data(), pkt.size(), p));
}

void test_sacn_priority() {
  SacnUniverses u;
  u.watch(1);
  SacnPacket p;
  auto low = sacnPacket(1, 100, 0x01, {{1, 10}});
  auto high = sacnPacket(1, 150, 0x02, {{1, 200}});
  auto lowAgain = sacnPacket(1, 100, 0x01, {{1, 20}});
  parseSacn(low.data(), low.size(), p); u.feed(p, 0);
  parseSacn(high.data(), high.size(), p); u.feed(p, 10);
  TEST_ASSERT_EQUAL(200, u.level(1, 1));
  parseSacn(lowAgain.data(), lowAgain.size(), p); u.feed(p, 20);
  TEST_ASSERT_EQUAL(200, u.level(1, 1));  // higher priority keeps control
  u.expire(3000);
  parseSacn(lowAgain.data(), lowAgain.size(), p); u.feed(p, 3001);
  TEST_ASSERT_EQUAL(20, u.level(1, 1));   // takes over after timeout
  TEST_ASSERT_EQUAL(1, eosUniverse(512));
  TEST_ASSERT_EQUAL(2, eosUniverse(513));
  TEST_ASSERT_EQUAL(1, eosAddress(513));
}

// ---- Notes / tracker -------------------------------------------------------

void test_notes_round_trip_and_limits() {
  NotesBook book;
  std::string err;
  TEST_ASSERT_TRUE(book.setStepsJson("UID-10", 0,
      R"({"list":1,"number":"10","label":"Ghost","steps":[{"action":"in","target":"Hamlet","when":"go"},{"action":"out","text":"exits SL","when":"cue"},{"action":"bogus","when":"later"}]})",
      err));
  TEST_ASSERT_EQUAL(3, book.steps("UID-10", 0).size());
  TEST_ASSERT_EQUAL_STRING("note", book.steps("UID-10", 0)[2].action.c_str());
  NotesBook copy;
  TEST_ASSERT_TRUE(copy.fromJson(book.toJson(), err));
  TEST_ASSERT_EQUAL(3, copy.steps("UID-10", 0).size());
  TEST_ASSERT_EQUAL_STRING("Hamlet", copy.steps("UID-10", 0)[0].target.c_str());
  TEST_ASSERT_EQUAL_STRING("go", copy.steps("UID-10", 0)[0].when.c_str());    // with the GO
  TEST_ASSERT_EQUAL_STRING("cue", copy.steps("UID-10", 0)[1].when.c_str());   // within the cue
  TEST_ASSERT_EQUAL_STRING("", copy.steps("UID-10", 0)[2].when.c_str());      // invalid value dropped
  TEST_ASSERT_EQUAL_STRING("Follow 1", copy.spots[0].name.c_str());
  TEST_ASSERT_FALSE(book.setStepsJson("UID-10", 10, R"({"steps":[]})", err));  // spot out of range
  TEST_ASSERT_FALSE(copy.fromJson("{\"cues\":{}}", err));                        // wrong format
  TEST_ASSERT_TRUE(book.setStepsJson("UID-10", 0, R"({"steps":[]})", err));
  TEST_ASSERT_EQUAL(0, book.cues.size());                                        // empty entries removed
}

void test_spot_tracker_in_out_in() {
  NotesBook book;
  std::string err;
  book.setStepsJson("C10", 0, R"({"steps":[{"action":"in"},{"action":"out"},{"action":"in"}]})", err);
  SpotTracker t;
  t.cueChanged("C10", book);
  TEST_ASSERT_TRUE(t.state(0).on);   // in with the cue
  TEST_ASSERT_TRUE(t.next(0, book));
  TEST_ASSERT_FALSE(t.state(0).on);  // actor out
  TEST_ASSERT_TRUE(t.next(0, book));
  TEST_ASSERT_TRUE(t.state(0).on);   // actor back
  TEST_ASSERT_FALSE(t.next(0, book));
  TEST_ASSERT_TRUE(t.prev(0, book));
  TEST_ASSERT_FALSE(t.state(0).on);
  t.cueChanged("C11", book);         // no notes in C11: state carries over
  TEST_ASSERT_FALSE(t.state(0).on);
  TEST_ASSERT_EQUAL(0, t.state(0).step);
}

// A first step marked "in cue" waits for Next; the spot keeps its state until then.
void test_spot_tracker_first_step_in_cue() {
  NotesBook book;
  std::string err;
  book.setStepsJson("C1", 0, R"({"steps":[{"action":"in"}]})", err);
  book.setStepsJson("C2", 0, R"({"steps":[{"action":"out","when":"cue"}]})", err);
  book.setStepsJson("C3", 0, R"({"steps":[{"action":"in","when":"cue"},{"action":"out"}]})", err);
  book.setStepsJson("C4", 0, R"({"steps":[{"action":"out","when":"go"}]})", err);
  SpotTracker t;
  t.cueChanged("C1", book);
  TEST_ASSERT_TRUE(t.state(0).on);
  t.cueChanged("C2", book);
  TEST_ASSERT_EQUAL(-1, t.state(0).step);
  TEST_ASSERT_TRUE(t.state(0).on);   // OUT not done yet
  TEST_ASSERT_FALSE(t.prev(0, book));
  TEST_ASSERT_TRUE(t.next(0, book));
  TEST_ASSERT_EQUAL(0, t.state(0).step);
  TEST_ASSERT_FALSE(t.state(0).on);
  TEST_ASSERT_FALSE(t.next(0, book));
  t.notesChanged(book);              // an unrelated edit does not undo the step
  TEST_ASSERT_FALSE(t.state(0).on);
  TEST_ASSERT_TRUE(t.prev(0, book));
  TEST_ASSERT_TRUE(t.state(0).on);
  t.next(0, book);
  t.reset(0, book);
  TEST_ASSERT_EQUAL(-1, t.state(0).step);
  t.next(0, book);
  t.cueChanged("C3", book);
  TEST_ASSERT_FALSE(t.state(0).on);  // IN not done yet
  t.next(0, book);
  TEST_ASSERT_TRUE(t.state(0).on);
  t.cueChanged("C4", book);          // with GO: immediately
  TEST_ASSERT_EQUAL(0, t.state(0).step);
  TEST_ASSERT_FALSE(t.state(0).on);
}

// Editing the active cue before the operator has stepped moves the spot to the new start.
void test_spot_tracker_edit_active_cue() {
  NotesBook book;
  std::string err;
  book.setStepsJson("C1", 0, R"({"steps":[{"action":"in"}]})", err);
  SpotTracker t;
  t.cueChanged("C1", book);
  t.cueChanged("C2", book);          // no steps yet
  book.setStepsJson("C2", 0, R"({"steps":[{"action":"out","when":"cue"}]})", err);
  t.notesChanged(book);
  TEST_ASSERT_EQUAL(-1, t.state(0).step);
  TEST_ASSERT_TRUE(t.state(0).on);
  book.setStepsJson("C2", 0, R"({"steps":[{"action":"out","when":"go"}]})", err);
  t.notesChanged(book);
  TEST_ASSERT_EQUAL(0, t.state(0).step);
  TEST_ASSERT_FALSE(t.state(0).on);
}

void test_channel_file_name() {
  TEST_ASSERT_EQUAL_STRING("Hamlet_Act_1", sanitizeFileName("Hamlet / Act 1").c_str());
  TEST_ASSERT_EQUAL_STRING("default", sanitizeFileName("../../").c_str());
}

// ---- HTTP ------------------------------------------------------------------

void test_http_parser() {
  const char raw[] = "PUT /api/notes/cue?key=UID%2010&spot=2 HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\nab";
  HttpParser p;
  TEST_ASSERT_TRUE(p.feed(reinterpret_cast<const uint8_t *>(raw), sizeof raw - 1) == HttpParser::State::Body);
  TEST_ASSERT_TRUE(p.feed(reinterpret_cast<const uint8_t *>("cd"), 2) == HttpParser::State::Done);
  TEST_ASSERT_EQUAL_STRING("PUT", p.request().method.c_str());
  TEST_ASSERT_EQUAL_STRING("/api/notes/cue", p.request().path.c_str());
  TEST_ASSERT_EQUAL_STRING("UID 10", p.request().param("key").c_str());
  TEST_ASSERT_EQUAL_STRING("abcd", p.request().body.c_str());

  HttpParser big(10);
  const char tooBig[] = "PUT / HTTP/1.1\r\nContent-Length: 11\r\n\r\n";
  TEST_ASSERT_TRUE(big.feed(reinterpret_cast<const uint8_t *>(tooBig), sizeof tooBig - 1) == HttpParser::State::Error);
  TEST_ASSERT_EQUAL(413, big.errorStatus());
}

void test_config_consoles() {
  eos::Config c;
  std::string error;
  TEST_ASSERT_TRUE(c.fromJson(R"({"eosIp":"10.0.0.2","eosName":"Backup","consoles":[{"name":"Main","ip":"10.0.0.1"},{"name":"Backup","ip":"10.0.0.2"},{"name":"x","ip":""}]})", error));
  TEST_ASSERT_EQUAL(2, c.consoles.size());
  eos::Config d;
  TEST_ASSERT_TRUE(d.fromJson(c.toJson(), error));
  TEST_ASSERT_EQUAL_STRING("Backup", d.eosName.c_str());
  TEST_ASSERT_EQUAL_STRING("Main", d.consoles[0].name.c_str());
  TEST_ASSERT_EQUAL_STRING("10.0.0.2", d.consoles[1].ip.c_str());
}

// ---- Bridge end to end -----------------------------------------------------

void test_bridge_flow() {
  MemStorage storage;
  storage.files["/config.json"] = R"({"eosIp":"10.0.0.1","channels":[{"channel":1,"label":"FOH","address":513}]})";
  Bridge b(storage);
  b.begin(0);
  loginAdmin(b);
  TEST_ASSERT_EQUAL(1, b.universes().size());
  TEST_ASSERT_EQUAL(2, b.universes()[0]);

  b.eosConnected(0);
  auto q = drainQueries(b);
  TEST_ASSERT_EQUAL(3, q.size());
  TEST_ASSERT_EQUAL_STRING("/eos/subscribe", q[0].address.c_str());
  TEST_ASSERT_EQUAL_STRING("/eos/get/cue/1/count", q[2].address.c_str());

  feed(b, OscMessage{"/eos/out/show/name", {OscArg::ofString("Hamlet")}}, 10);
  feed(b, OscMessage{"/eos/out/get/cue/1/count", {OscArg::ofInt(2)}}, 10);
  b.tick(20);
  q = drainQueries(b);
  TEST_ASSERT_EQUAL(2, q.size());
  TEST_ASSERT_EQUAL_STRING("/eos/get/cue/1/index/1", q[1].address.c_str());
  feed(b, cueReply(1, "10", 0, "U10", "Ghost", 5000, 5000), 30);
  feed(b, cueReply(1, "11", 1, "U11", "Dawn", 8000, 8000), 30);
  TEST_ASSERT_EQUAL(2, b.cues().size());
  TEST_ASSERT_EQUAL_STRING("Dawn", b.cues()[1].label.c_str());

  // Notes for spot 1 in cue 10, then GO cue 10.
  auto r = call(b, "PUT", "/api/notes/cue?key=U10&spot=1", R"({"number":"10","steps":[{"action":"in"},{"action":"out"}]})");
  TEST_ASSERT_EQUAL(200, r.status);
  feed(b, OscMessage{"/eos/out/active/cue/1/10", {OscArg::ofFloat(0.2f)}}, 40);
  TEST_ASSERT_EQUAL_STRING("U10", b.spots().cueKey().c_str());
  TEST_ASSERT_TRUE(b.spots().state(0).on);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/spot/next?spot=1").status);
  TEST_ASSERT_FALSE(b.spots().state(0).on);
  TEST_ASSERT_EQUAL(400, call(b, "POST", "/api/spot/next?spot=11").status);

  // Notes are saved per show after the debounce.
  b.tick(5000);
  TEST_ASSERT_TRUE(storage.files.count("/shows/Hamlet.json") == 1);

  // sACN level for channel 1 (universe 2, address 1).
  auto pkt = sacnPacket(2, 100, 0x01, {{1, 255}});
  b.sacnPacket(pkt.data(), pkt.size(), 5000);
  TEST_ASSERT_EQUAL_STRING("{\"1\":100}", b.levelsJson().c_str());

  // Events: something is pending and is well-formed.
  std::string chunk;
  TEST_ASSERT_TRUE(b.nextEvent(chunk, 6000));
  TEST_ASSERT_TRUE(chunk.rfind("event: ", 0) == 0);

  // Nothing but allowed queries ever left the bridge.
  b.tick(10000);
  for (const auto &m : drainQueries(b)) TEST_ASSERT_TRUE(isAllowedQuery(m.address));
  TEST_ASSERT_FALSE(b.queue(OscMessage{"/eos/cmd", {OscArg::ofString("Go")}}));
  TEST_ASSERT_EQUAL(1, b.queriesRefused());
}

static bool notesHave(Bridge &b, const char *text) {
  return call(b, "GET", "/api/notes").body.find(text) != std::string::npos;
}

void test_notes_follow_show() {
  MemStorage storage;
  storage.files["/config.json"] = R"({"eosIp":"10.0.0.1"})";
  Bridge b(storage);
  b.begin(0);
  loginAdmin(b);
  b.eosConnected(0);
  feed(b, OscMessage{"/eos/out/show/name", {OscArg::ofString("Hamlet")}}, 10);
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/notes/cue?key=U10&spot=1",
                              R"({"number":"10","steps":[{"action":"note","text":"GhostLight"}]})").status);
  b.tick(3000);  // saved automatically after the 1 s debounce
  TEST_ASSERT_TRUE(storage.files["/shows/Hamlet.json"].find("GhostLight") != std::string::npos);

  // Eos loads another show: its own (empty) notes; back to Hamlet: its notes again.
  feed(b, OscMessage{"/eos/out/show/name", {OscArg::ofString("Macbeth")}}, 4000);
  TEST_ASSERT_FALSE(notesHave(b, "GhostLight"));
  feed(b, OscMessage{"/eos/out/show/name", {OscArg::ofString("Hamlet")}}, 5000);
  TEST_ASSERT_TRUE(notesHave(b, "GhostLight"));
}

void test_save_failure_reported() {
  MemStorage storage;
  Bridge b(storage);
  b.begin(0);
  loginAdmin(b);
  storage.failWrites = true;
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/notes/cue?key=U10&spot=1", R"({"number":"10","steps":[{"action":"in"}]})").status);
  b.tick(2000);
  const int after = storage.writes;
  for (uint32_t t = 2001; t < 2100; ++t) b.tick(t);  // no write on every loop pass
  TEST_ASSERT_EQUAL(after, storage.writes);
  TEST_ASSERT_TRUE(b.liveJson().find("\"saved\":false") != std::string::npos);
  TEST_ASSERT_TRUE(call(b, "GET", "/api/status").body.find("\"storage\":\"error\"") != std::string::npos);

  storage.failWrites = false;  // card works again: the retry saves it
  b.tick(8000);
  TEST_ASSERT_TRUE(b.liveJson().find("\"saved\":true") != std::string::npos);
  TEST_ASSERT_TRUE(call(b, "GET", "/api/status").body.find("\"storage\":\"ok\"") != std::string::npos);
}

void test_sha256() {
  TEST_ASSERT_EQUAL_STRING("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", sha256Hex("").c_str());
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", sha256Hex("abc").c_str());
  TEST_ASSERT_EQUAL_STRING("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
                           sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").c_str());
}

void test_users_and_roles() {
  MemStorage storage;
  Bridge b(storage);
  b.begin(0, 42);
  const char *notes = R"({"number":"1","steps":[{"action":"in"}]})";

  // Guest: read yes, write no.
  TEST_ASSERT_EQUAL(200, call(b, "GET", "/api/notes").status);
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/notes/cue?key=K&spot=1", notes).status);
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/config", R"({"eosIp":"1.2.3.4"})").status);
  TEST_ASSERT_TRUE(call(b, "GET", "/api/whoami").body.find("\"guest\"") != std::string::npos);

  // Admin login: wrong password refused, default works. Only the admin edits users.
  TEST_ASSERT_EQUAL(403, call(b, "POST", "/api/login", R"({"admin":"admin","password":"nope"})").status);
  loginAdmin(b);
  const std::string admin = gToken[&b];
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/users",
      R"([{"name":"Anna","role":"spot"},{"name":"Ben","role":"spot"},{"name":"Lia","role":"lm"}])").status);
  TEST_ASSERT_TRUE(b.liveJson().find("\"spotCount\":2") != std::string::npos);

  // The API never shows tokens or the password hash.
  const std::string pub = call(b, "GET", "/api/config").body;
  TEST_ASSERT_TRUE(pub.find("token") == std::string::npos);
  TEST_ASSERT_TRUE(pub.find("adminHash") == std::string::npos);
  TEST_ASSERT_TRUE(pub.find(admin) == std::string::npos);
  TEST_ASSERT_TRUE(pub.find("\"defaultPassword\":true") != std::string::npos);

  // Ben = Follow 2: own spot only; config yes, but not the network.
  gToken[&b] = "";
  const std::string ben = tokenFrom(call(b, "POST", "/api/login", R"({"user":"Ben"})"));
  gToken[&b] = ben;
  TEST_ASSERT_TRUE(call(b, "GET", "/api/whoami").body.find("\"spot\":2") != std::string::npos);
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/notes/cue?key=K&spot=2", notes).status);
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/notes/cue?key=K&spot=1", notes).status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/spot/next?spot=2").status);
  TEST_ASSERT_EQUAL(403, call(b, "POST", "/api/spot/next?spot=1").status);
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/config", R"({"eosIp":"10.0.0.9","dhcp":false,"ip":"1.1.1.1"})").status);
  TEST_ASSERT_EQUAL_STRING("10.0.0.9", b.config().eosIp.c_str());
  TEST_ASSERT_TRUE(b.config().dhcp);
  TEST_ASSERT_EQUAL_STRING("10.101.50.50", b.config().ip.c_str());
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/users", "[]").status);
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/backup", "{}").status);

  // Lia (light manager): every spot, but no users.
  gToken[&b] = "";
  gToken[&b] = tokenFrom(call(b, "POST", "/api/login", R"({"user":"Lia"})"));
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/notes/cue?key=K&spot=1", notes).status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/spot/next?spot=1").status);
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/users", "[]").status);
  TEST_ASSERT_EQUAL(403, call(b, "PUT", "/api/admin", R"({"password":"secret"})").status);

  // Re-saving the users keeps Ben's token; a removed user is logged out.
  gToken[&b] = admin;
  TEST_ASSERT_EQUAL(200, call(b, "PUT", "/api/users", R"([{"name":"Ben"},{"name":"Lia","role":"lm"}])").status);
  gToken[&b] = ben;
  TEST_ASSERT_TRUE(call(b, "GET", "/api/whoami").body.find("\"spot\":1") != std::string::npos);
  gToken[&b] = "";
  TEST_ASSERT_EQUAL(404, call(b, "POST", "/api/login", R"({"user":"Anna"})").status);

  // New admin password: the old one and the old token stop working; settings survive a restart.
  gToken[&b] = admin;
  const std::string admin2 = tokenFrom(call(b, "PUT", "/api/admin", R"({"password":"secret"})"));
  TEST_ASSERT_FALSE(admin2.empty());
  TEST_ASSERT_TRUE(call(b, "GET", "/api/whoami").body.find("\"guest\"") != std::string::npos);
  Bridge b2(storage);
  b2.begin(0, 7);
  TEST_ASSERT_EQUAL(403, call(b2, "POST", "/api/login", R"({"admin":"admin","password":"password"})").status);
  TEST_ASSERT_EQUAL(200, call(b2, "POST", "/api/login", R"({"admin":"admin","password":"secret"})").status);
  TEST_ASSERT_EQUAL(200, call(b2, "POST", "/api/login", R"({"user":"Ben"})").status);
  b2.resetAdmin();
  TEST_ASSERT_EQUAL(200, call(b2, "POST", "/api/login", R"({"admin":"admin","password":"password"})").status);
}

void test_login_lockout() {
  MemStorage storage;
  Bridge b(storage);
  b.begin(0, 1);
  for (int i = 0; i < 5; ++i)
    TEST_ASSERT_EQUAL(403, call(b, "POST", "/api/login", R"({"admin":"admin","password":"x"})", 1000).status);
  TEST_ASSERT_EQUAL(429, call(b, "POST", "/api/login", R"({"admin":"admin","password":"password"})", 2000).status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/login", R"({"admin":"admin","password":"password"})", 32000).status);
}

class FakeUpdater : public FirmwareUpdater {
 public:
  std::string got;
  bool okFinish = true;
  int aborts = 0;
  bool begin(size_t, std::string &) override { got.clear(); return true; }
  bool chunk(const std::string &lines, std::string &error) override {
    if (lines.empty() || lines[0] != ':') { error = "bad hex line"; return false; }
    got += lines;
    return true;
  }
  bool finish(std::string &error) override {
    if (!okFinish) error = "not an Eos Follow firmware";
    return okFinish;
  }
  void abort() override { ++aborts; }
};

void test_firmware_update() {
  MemStorage storage;
  FakeUpdater up;
  Bridge b(storage, &up);
  b.begin(0, 3);

  // Admin only.
  TEST_ASSERT_EQUAL(403, call(b, "GET", "/api/firmware").status);
  TEST_ASSERT_EQUAL(403, call(b, "POST", "/api/firmware/begin", R"({"size":100})").status);
  loginAdmin(b);
  TEST_ASSERT_TRUE(call(b, "GET", "/api/firmware").body.find("\"supported\":true") != std::string::npos);

  // Chunks in order only; finish → install 1.5 s later, once.
  TEST_ASSERT_EQUAL(409, call(b, "POST", "/api/firmware/chunk?n=0", ":00").status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/firmware/begin", R"({"size":100})", 1000).status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/firmware/chunk?n=0", ":10\n", 1000).status);
  TEST_ASSERT_EQUAL(409, call(b, "POST", "/api/firmware/chunk?n=0", ":10\n", 1000).status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/firmware/chunk?n=1", ":00000001FF\n", 1000).status);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/firmware/finish", "", 1000).status);
  TEST_ASSERT_FALSE(b.installDue(2000));
  TEST_ASSERT_TRUE(b.installDue(2600));
  TEST_ASSERT_FALSE(b.installDue(2700));
  TEST_ASSERT_EQUAL_STRING(":10\n:00000001FF\n", up.got.c_str());

  // A wrong file: refused, aborted, nothing installed.
  MemStorage s2;
  FakeUpdater up2;
  up2.okFinish = false;
  Bridge b2(s2, &up2);
  b2.begin(0, 4);
  loginAdmin(b2);
  TEST_ASSERT_EQUAL(200, call(b2, "POST", "/api/firmware/begin", R"({"size":10})").status);
  TEST_ASSERT_EQUAL(400, call(b2, "POST", "/api/firmware/chunk?n=0", "garbage").status);
  TEST_ASSERT_EQUAL(1, up2.aborts);
  TEST_ASSERT_EQUAL(200, call(b2, "POST", "/api/firmware/begin", R"({"size":10})").status);
  TEST_ASSERT_EQUAL(400, call(b2, "POST", "/api/firmware/finish").status);
  TEST_ASSERT_EQUAL(2, up2.aborts);
  TEST_ASSERT_FALSE(b2.installDue(100000));

  // An upload that stops half-way is given up after 60 s.
  TEST_ASSERT_EQUAL(200, call(b2, "POST", "/api/firmware/begin", R"({"size":10})", 1000).status);
  b2.tick(30000);
  TEST_ASSERT_EQUAL(2, up2.aborts);
  b2.tick(62000);
  TEST_ASSERT_EQUAL(3, up2.aborts);

  // A bridge without updater (PC program) says so.
  MemStorage s3;
  Bridge b3(s3);
  b3.begin(0, 5);
  loginAdmin(b3);
  TEST_ASSERT_TRUE(call(b3, "GET", "/api/firmware").body.find("\"supported\":false") != std::string::npos);
  TEST_ASSERT_EQUAL(501, call(b3, "POST", "/api/firmware/begin", R"({"size":10})").status);
}

void test_bridge_patch_fetch() {
  MemStorage storage;
  storage.files["/config.json"] = R"({"eosIp":"10.0.0.1","channels":[{"channel":21}]})";
  Bridge b(storage);
  b.begin(0);
  loginAdmin(b);
  TEST_ASSERT_EQUAL(503, call(b, "POST", "/api/patch/fetch").status);
  b.eosConnected(0);
  drainQueries(b);
  TEST_ASSERT_EQUAL(200, call(b, "POST", "/api/patch/fetch").status);
  auto q = drainQueries(b);
  TEST_ASSERT_EQUAL_STRING("/eos/get/patch/21", q.back().address.c_str());
  feed(b, OscMessage{"/eos/out/get/patch/21/1/list/0/1",
                     {OscArg::ofInt(0), OscArg::ofString("u"), OscArg::ofString("Ghost spot"), OscArg::ofString(""),
                      OscArg::ofString(""), OscArg::ofInt(1025), OscArg::ofInt(1030)}},
       10);
  TEST_ASSERT_EQUAL(1030, b.config().channels[0].address);
  TEST_ASSERT_EQUAL_STRING("Ghost spot", b.config().channels[0].label.c_str());
  TEST_ASSERT_EQUAL(3, b.universes()[0]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_osc_round_trip);
  RUN_TEST(test_osc_bundle_flattened);
  RUN_TEST(test_osc_rejects_garbage);
  RUN_TEST(test_slip_split_and_escaped);
  RUN_TEST(test_parse_cue_reply);
  RUN_TEST(test_parse_active_pending_notify);
  RUN_TEST(test_parse_patch);
  RUN_TEST(test_read_only_allow_list);
  RUN_TEST(test_format_time);
  RUN_TEST(test_sacn_parse_and_levels);
  RUN_TEST(test_sacn_priority);
  RUN_TEST(test_notes_round_trip_and_limits);
  RUN_TEST(test_spot_tracker_in_out_in);
  RUN_TEST(test_spot_tracker_first_step_in_cue);
  RUN_TEST(test_spot_tracker_edit_active_cue);
  RUN_TEST(test_channel_file_name);
  RUN_TEST(test_http_parser);
  RUN_TEST(test_config_consoles);
  RUN_TEST(test_bridge_flow);
  RUN_TEST(test_notes_follow_show);
  RUN_TEST(test_sha256);
  RUN_TEST(test_users_and_roles);
  RUN_TEST(test_login_lockout);
  RUN_TEST(test_firmware_update);
  RUN_TEST(test_save_failure_reported);
  RUN_TEST(test_bridge_patch_fetch);
  return UNITY_END();
}
