// Eos Follow bridge firmware – Teensy 4.1 with Ethernet (QNEthernet) and the built-in SD card.
// All logic lives in lib/EosCore (Bridge); this file only moves bytes.

#include <Arduino.h>
#include <QNEthernet.h>
#include <EEPROM.h>
#include <Entropy.h>
#include <SD.h>

#include <memory>

#include "bridge.h"
#include "web_assets.h"

using namespace qindesign::network;
using eos::Bridge;
using eos::HttpParser;
using eos::HttpRequest;
using eos::HttpResponse;

namespace {

constexpr int kMaxClients = 16;
constexpr const char *kHostname = "eosfollow";

// ---- EEPROM copy of the connection settings ------------------------------
// The Eos IP, cue list and network settings are also kept in the Teensy's EEPROM, so the bridge
// still comes up with them when there is no (readable) SD card. Channels stay on the SD card only.
// Layout: "EF1" magic, 2-byte length, JSON text.

constexpr int kEepromSize = E2END + 1;
constexpr char kEepromMagic[3] = {'E', 'F', '1'};
constexpr const char *kConfigPath = "/config.json";

void eepromSaveConfig(const std::string &json) {
  eos::Config c;
  std::string error;
  if (!c.fromJson(json, error)) return;
  c.channels.clear();
  const std::string small = c.toJson();
  if (small.size() + 5 > static_cast<size_t>(kEepromSize)) return;
  for (int i = 0; i < 3; ++i) EEPROM.update(i, kEepromMagic[i]);
  EEPROM.update(3, small.size() & 0xFF);
  EEPROM.update(4, small.size() >> 8);
  for (size_t i = 0; i < small.size(); ++i) EEPROM.update(5 + i, small[i]);  // writes only changed bytes
}

bool eepromLoadConfig(std::string &out) {
  for (int i = 0; i < 3; ++i)
    if (EEPROM.read(i) != static_cast<uint8_t>(kEepromMagic[i])) return false;
  const size_t n = EEPROM.read(3) | (EEPROM.read(4) << 8);
  if (n == 0 || n + 5 > static_cast<size_t>(kEepromSize)) return false;
  out.resize(n);
  for (size_t i = 0; i < n; ++i) out[i] = static_cast<char>(EEPROM.read(5 + i));
  return true;
}

// ---- SD card storage -----------------------------------------------------

class SdStorage : public eos::Storage {
 public:
  bool begin() {
    ok_ = SD.begin(BUILTIN_SDCARD);
    if (ok_ && !SD.exists("/shows")) SD.mkdir("/shows");
    return ok_;
  }
  bool available() const override { return ok_; }

  bool read(const std::string &path, std::string &out) override {
    if (readSd(path, out) && !out.empty()) return true;  // empty file (written by v0.7.1 and older) = no file
    if (path == kConfigPath && eepromLoadConfig(out)) {
      Serial.println("Settings loaded from EEPROM (no config on SD card)");
      return true;
    }
    return false;
  }

  bool write(const std::string &path, const std::string &data) override {
    if (path == kConfigPath) eepromSaveConfig(data);
    return writeSd(path, data);
  }

 private:
  bool readSd(const std::string &path, std::string &out) {
    if (!ok_) return false;
    File f = SD.open(path.c_str(), FILE_READ);
    if (!f) return false;
    out.resize(f.size());
    size_t n = f.read(&out[0], out.size());
    f.close();
    out.resize(n);
    return true;
  }

  bool writeSd(const std::string &path, const std::string &data) {
    if (!ok_) return false;
    std::string tmp = path + ".tmp";
    File f = SD.open(tmp.c_str(), FILE_WRITE_BEGIN);
    if (!f) return false;
    size_t n = f.write(reinterpret_cast<const uint8_t *>(data.data()), data.size());
    f.truncate(n);  // cut off leftovers of a longer old temp file (truncate() without size empties the file!)
    f.close();
    if (n != data.size()) return false;
    // Check it really landed on the card before replacing the old file.
    File check = SD.open(tmp.c_str(), FILE_READ);
    const bool good = check && check.size() == data.size();
    if (check) check.close();
    if (!good) return false;
    SD.remove(path.c_str());
    return SD.rename(tmp.c_str(), path.c_str());
  }

  bool ok_ = false;
};

SdStorage storage;
Bridge bridge(storage);

// ---- HTTP clients --------------------------------------------------------

struct Client {
  EthernetClient conn;
  HttpParser parser;
  bool active = false;
  bool sse = false;
  uint32_t since = 0;
};

EthernetServer server(80);
Client clients[kMaxClients];

void sendAll(EthernetClient &c, const std::string &s) { c.writeFully(s.data(), s.size()); }

bool serveStatic(EthernetClient &c, std::string path) {
  if (path == "/") path = "/index.html";
  for (const auto &a : kWebAssets) {
    if (path != a.path) continue;
    std::string head = "HTTP/1.1 200 OK\r\nContent-Type: " + std::string(a.mime) +
                       "\r\nContent-Encoding: gzip\r\nContent-Length: " + std::to_string(a.size) +
                       "\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n";
    sendAll(c, head);
    c.writeFully(a.data, a.size);
    return true;
  }
  return false;
}

void finish(Client &cl) {
  cl.conn.flush();
  cl.conn.close();
  cl.active = false;
  cl.sse = false;
}

void pollHttp(uint32_t now) {
  EthernetClient incoming = server.accept();
  if (incoming) {
    Client *slot = nullptr;
    for (auto &cl : clients) {
      if (!cl.active) {
        slot = &cl;
        break;
      }
    }
    if (slot) {
      slot->conn = incoming;
      slot->parser.reset();
      slot->active = true;
      slot->sse = false;
      slot->since = now;
    } else {
      sendAll(incoming, HttpResponse::error(503, "too many connections").serialize());
      incoming.close();
    }
  }

  for (auto &cl : clients) {
    if (!cl.active) continue;
    if (!cl.conn.connected() && !cl.conn.available()) {
      cl.conn.close();
      cl.active = cl.sse = false;
      continue;
    }
    if (cl.sse) continue;

    uint8_t buf[512];
    int n;
    while ((n = cl.conn.read(buf, sizeof buf)) > 0) cl.parser.feed(buf, n);

    if (cl.parser.state() == HttpParser::State::Error) {
      sendAll(cl.conn, HttpResponse::error(cl.parser.errorStatus(), "bad request").serialize());
      finish(cl);
    } else if (cl.parser.state() == HttpParser::State::Done) {
      const HttpRequest &req = cl.parser.request();
      if (req.path == "/events") {
        sendAll(cl.conn, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n"
                         "Connection: keep-alive\r\n\r\n" + bridge.sseSnapshot());
        cl.sse = true;
      } else if (req.path.rfind("/api/", 0) == 0) {
        sendAll(cl.conn, bridge.handle(req, now).serialize());
        finish(cl);
      } else {
        if (req.method != "GET" || !serveStatic(cl.conn, req.path)) {
          sendAll(cl.conn, HttpResponse::error(404, "not found").serialize());
        }
        finish(cl);
      }
    } else if (now - cl.since > 10000) {
      finish(cl);
    }
  }

  // Broadcast live events. A browser that can't keep up is dropped; it reconnects by itself.
  std::string chunk;
  while (bridge.nextEvent(chunk, now)) {
    for (auto &cl : clients) {
      if (!cl.active || !cl.sse) continue;
      if (cl.conn.availableForWrite() < static_cast<int>(chunk.size())) {
        cl.conn.abort();
        cl.active = cl.sse = false;
        continue;
      }
      cl.conn.write(reinterpret_cast<const uint8_t *>(chunk.data()), chunk.size());
      cl.conn.flush();
    }
  }
}

// ---- Eos TCP connection --------------------------------------------------

EthernetClient eosConn;
eos::SlipDecoder slip;
bool eosConnecting = false, eosUp = false;
uint32_t eosRetryAt = 0, eosConnectStart = 0;
std::string eosIp;

void eosClose(uint32_t now) {
  eosConn.close();
  eosConnecting = eosUp = false;
  eosRetryAt = now + 2000;
  bridge.eosDisconnected();
}

void pollEos(uint32_t now) {
  if (eosIp != bridge.config().eosIp) {
    if (eosConnecting || eosUp) eosClose(now);
    eosIp = bridge.config().eosIp;
    eosRetryAt = now;
  }
  if (!eosConnecting && !eosUp) {
    IPAddress ip;
    if (eosIp.empty() || now < eosRetryAt || !ip.fromString(eosIp.c_str())) return;
    eosConn.setConnectionTimeoutEnabled(false);
    eosConn.connect(ip, eos::kEosTcpPort);
    eosConn.setNoDelay(true);
    eosConnecting = true;
    eosConnectStart = now;
    return;
  }
  if (eosConnecting) {
    if (eosConn.connected()) {
      eosConnecting = false;
      eosUp = true;
      slip.reset();
      Serial.printf("Eos: connected to %s\n", eosIp.c_str());
      bridge.eosConnected(now);
    } else if (now - eosConnectStart > 5000) {
      eosClose(now);
    }
    return;
  }
  if (!eosConn.connected()) {
    Serial.println("Eos: connection closed");
    eosClose(now);
    return;
  }
  uint8_t buf[1024];
  int n;
  while ((n = eosConn.read(buf, sizeof buf)) > 0) {
    for (int i = 0; i < n; ++i) {
      if (slip.feed(buf[i])) bridge.eosPacket(slip.packet().data(), slip.packet().size(), now);
    }
  }
  std::vector<uint8_t> frame;
  while (bridge.nextQuery(frame)) eosConn.writeFully(frame.data(), frame.size());
  if (bridge.eosStale(now)) {
    Serial.println("Eos: no data for 15 s, reconnecting");
    eosClose(now);
  }
}

// ---- sACN ----------------------------------------------------------------

EthernetUDP sacnUdp;
std::vector<uint16_t> joined;
uint32_t joinedVersion = 0;

void pollSacn(uint32_t now) {
  if (joinedVersion != bridge.connectionVersion()) {
    for (uint16_t u : joined) {
      uint8_t g[4];
      eos::sacnMulticast(u, g);
      Ethernet.leaveGroup(IPAddress(g[0], g[1], g[2], g[3]));
    }
    joined = bridge.universes();
    for (uint16_t u : joined) {
      uint8_t g[4];
      eos::sacnMulticast(u, g);
      Ethernet.joinGroup(IPAddress(g[0], g[1], g[2], g[3]));
    }
    joinedVersion = bridge.connectionVersion();
  }
  while (sacnUdp.parsePacket() > 0) bridge.sacnPacket(sacnUdp.data(), sacnUdp.size(), now);
}

// ---- Network setup -------------------------------------------------------

void startNetwork() {
  const eos::Config &cfg = bridge.config();
  Ethernet.setHostname(kHostname);
  bool up = false;
  if (cfg.dhcp) {
    up = Ethernet.begin() && Ethernet.waitForLocalIP(10000);
    if (!up) Serial.println("DHCP failed, using the static address");
  }
  if (!up) {
    IPAddress ip, mask, gw;
    ip.fromString(cfg.ip.c_str());
    mask.fromString(cfg.mask.c_str());
    gw.fromString(cfg.gateway.c_str());
    Ethernet.begin(ip, mask, gw);
  }
  MDNS.begin(kHostname);
  MDNS.addService("_http", "_tcp", 80);
  server.begin();
  sacnUdp.begin(eos::kSacnPort);
  Serial.print("Eos Follow bridge ready: http://");
  Serial.print(Ethernet.localIP());
  Serial.println("  (or http://eosfollow.local)");
}

}  // namespace

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 1500) {
  }
  Serial.printf("Eos Follow bridge %s\n", eos::kFirmwareVersion);
  if (!storage.begin()) Serial.println("WARNING: no SD card – notes and channels will not be saved (Eos IP and network settings go to EEPROM)");
  Entropy.Initialize();  // hardware random generator: login tokens and password salt
  bridge.begin(millis(), (uint64_t(Entropy.random()) << 32) ^ Entropy.random());
  startNetwork();
}

// USB serial: "RESET ADMIN" + Enter puts the admin login back to admin / password.
void pollSerial() {
  static std::string line;
  while (Serial.available() > 0) {
    const char ch = static_cast<char>(Serial.read());
    if (ch == '\r' || ch == '\n') {
      if (line == "RESET ADMIN") {
        bridge.resetAdmin();
        Serial.println("Admin login reset to admin / password");
      }
      line.clear();
    } else if (line.size() < 32) {
      line += ch;
    }
  }
}

void loop() {
  const uint32_t now = millis();
  pollSerial();
  pollEos(now);
  pollSacn(now);
  bridge.tick(now);
  pollHttp(now);
}
