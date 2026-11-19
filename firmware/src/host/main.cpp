// Eos Follow bridge for a PC / Mac / Raspberry Pi (POSIX sockets).
// Same logic as the Teensy firmware; used for local testing and as an alternative host.
//
//   .pio/build/host/program [--port 8080] [--web ../web] [--data ./bridge-data] [--reset-admin] [--test-update]
// --test-update (development): accepts firmware uploads like the Teensy (hex checksums, Eos Follow ID) and
// "installs" by restarting this program, to test the browser update flow without hardware.

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <random>
#include <string>
#include <vector>

#include "bridge.h"

using namespace eos;

namespace {

uint32_t millisNow() {
  using namespace std::chrono;
  static const auto start = steady_clock::now();
  return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now() - start).count());
}

void setNonBlocking(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

class FileStorage : public Storage {
 public:
  explicit FileStorage(std::string dir) : dir_(std::move(dir)) {
    mkdir(dir_.c_str(), 0755);
    mkdir((dir_ + "/shows").c_str(), 0755);
  }
  bool read(const std::string &path, std::string &out) override {
    std::ifstream f(dir_ + path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
  }
  bool write(const std::string &path, const std::string &data) override {
    std::string tmp = dir_ + path + ".tmp";
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      if (!f) return false;
      f << data;
      if (!f.flush()) return false;
    }
    return std::rename(tmp.c_str(), (dir_ + path).c_str()) == 0;
  }

 private:
  std::string dir_;
};

struct Client {
  int fd;
  HttpParser parser;
  std::string out;
  bool sse = false;
  bool closeWhenSent = false;
  uint32_t since;
};

bool readFile(const std::string &path, std::string &out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

HttpResponse serveStatic(const std::string &webDir, std::string path) {
  if (path == "/") path = "/index.html";
  if (path.find("..") != std::string::npos) return HttpResponse::error(400, "bad path");
  HttpResponse r;
  if (!readFile(webDir + path, r.body)) return HttpResponse::error(404, "not found");
  r.contentType = mimeType(path);
  return r;
}

class EosLink {
 public:
  int fd = -1;
  bool connected = false;
  std::string ip;
  uint32_t retryAt = 0, connectStart = 0;
  SlipDecoder slip;

  void close(Bridge &bridge, uint32_t now) {
    if (fd >= 0) ::close(fd);
    fd = -1;
    connected = false;
    retryAt = now + 2000;
    bridge.eosDisconnected();
  }

  void poll(Bridge &bridge, uint32_t now) {
    if (ip != bridge.config().eosIp) {
      if (fd >= 0) close(bridge, now);
      ip = bridge.config().eosIp;
      retryAt = now;
    }
    if (fd < 0) {
      if (ip.empty() || now < retryAt) return;
      sockaddr_in addr{};
      addr.sin_family = AF_INET;
      addr.sin_port = htons(kEosTcpPort);
      if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
        retryAt = now + 5000;
        return;
      }
      fd = socket(AF_INET, SOCK_STREAM, 0);
      int one = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
      setNonBlocking(fd);
      ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr);
      connectStart = now;
      std::printf("Eos: connecting to %s:%u\n", ip.c_str(), kEosTcpPort);
      return;
    }
    if (!connected) {
      pollfd p{fd, POLLOUT, 0};
      if (::poll(&p, 1, 0) > 0) {
        int err = 0;
        socklen_t len = sizeof err;
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
        if (err) {
          std::printf("Eos: connect failed (%s)\n", std::strerror(err));
          close(bridge, now);
          return;
        }
        connected = true;
        slip.reset();
        std::printf("Eos: connected\n");
        bridge.eosConnected(now);
      } else if (now - connectStart > 5000) {
        std::printf("Eos: connect timeout\n");
        close(bridge, now);
      }
      return;
    }
    uint8_t buf[4096];
    for (;;) {
      ssize_t n = recv(fd, buf, sizeof buf, 0);
      if (n > 0) {
        for (ssize_t i = 0; i < n; ++i) {
          if (slip.feed(buf[i])) bridge.eosPacket(slip.packet().data(), slip.packet().size(), now);
        }
        continue;
      }
      if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
        std::printf("Eos: connection closed\n");
        close(bridge, now);
        return;
      }
      break;
    }
    std::vector<uint8_t> frame;
    while (bridge.nextQuery(frame)) {
      if (send(fd, frame.data(), frame.size(), MSG_NOSIGNAL) < 0) {
        close(bridge, now);
        return;
      }
    }
    if (bridge.eosStale(now)) {
      std::printf("Eos: no data for 15 s, reconnecting\n");
      close(bridge, now);
    }
  }
};

}  // namespace

// Test stand-in for the Teensy updater: checks the hex like the Teensy, then restarts this program.
class TestUpdater : public eos::FirmwareUpdater {
 public:
  bool begin(size_t, std::string &) override { bytes_.clear(); eof_ = false; lines_ = 0; return true; }
  bool chunk(const std::string &text, std::string &error) override {
    size_t pos = 0;
    while (pos < text.size()) {
      size_t end = text.find('\n', pos);
      if (end == std::string::npos) end = text.size();
      std::string l = text.substr(pos, end - pos);
      pos = end + 1;
      while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
      if (l.empty()) continue;
      ++lines_;
      if (eof_ || l[0] != ':' || l.size() < 11 || (l.size() - 1) % 2) { error = "bad hex line " + std::to_string(lines_); return false; }
      std::vector<unsigned> b;
      for (size_t i = 1; i + 1 < l.size(); i += 2) b.push_back(std::stoul(l.substr(i, 2), nullptr, 16));
      unsigned sum = 0;
      for (unsigned x : b) sum += x;
      if ((sum & 0xFF) != 0 || b.size() != b[0] + 5u) { error = "bad hex line " + std::to_string(lines_); return false; }
      if (b[3] == 0) for (unsigned i = 0; i < b[0]; ++i) bytes_.push_back(static_cast<char>(b[4 + i]));
      if (b[3] == 1) eof_ = true;
    }
    return true;
  }
  bool finish(std::string &error) override {
    if (!eof_) { error = "file incomplete (no end record)"; return false; }
    if (bytes_.find("EOSFOLLOW-FW-T41") == std::string::npos) { error = "this is not an Eos Follow firmware"; return false; }
    std::printf("Test update: %d lines, %zu bytes OK – restarting\n", lines_, bytes_.size());
    return true;
  }
  void abort() override { bytes_.clear(); }

 private:
  std::string bytes_;
  bool eof_ = false;
  int lines_ = 0;
};

int main(int argc, char **argv) {
  int port = 8080;
  std::string webDir = "../web", dataDir = "./bridge-data";
  bool resetAdmin = false, testUpdate = false;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--reset-admin") resetAdmin = true;
    else if (a == "--test-update") testUpdate = true;
    else if (i + 1 < argc && a == "--port") port = std::atoi(argv[++i]);
    else if (i + 1 < argc && a == "--web") webDir = argv[++i];
    else if (i + 1 < argc && a == "--data") dataDir = argv[++i];
  }
  signal(SIGPIPE, SIG_IGN);

  FileStorage storage(dataDir);
  TestUpdater testUpdater;
  Bridge bridge(storage, testUpdate ? &testUpdater : nullptr);
  std::random_device rd;
  bridge.begin(millisNow(), (uint64_t(rd()) << 32) ^ rd());
  if (resetAdmin) {
    bridge.resetAdmin();
    std::printf("Admin login reset to admin / password\n");
  }

  int listenFd = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = INADDR_ANY;
  if (bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) < 0 || listen(listenFd, 16) < 0) {
    std::perror("http listen");
    return 1;
  }
  setNonBlocking(listenFd);

  int sacnFd = socket(AF_INET, SOCK_DGRAM, 0);
  setsockopt(sacnFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in sacnAddr{};
  sacnAddr.sin_family = AF_INET;
  sacnAddr.sin_port = htons(kSacnPort);
  sacnAddr.sin_addr.s_addr = INADDR_ANY;
  if (bind(sacnFd, reinterpret_cast<sockaddr *>(&sacnAddr), sizeof sacnAddr) < 0) std::perror("sACN bind");
  setNonBlocking(sacnFd);
  std::vector<uint16_t> joined;
  uint32_t joinedVersion = 0;

  std::printf("Eos Follow bridge %s – http://localhost:%d  (web: %s, data: %s)\n", kFirmwareVersion, port,
              webDir.c_str(), dataDir.c_str());

  EosLink eos;
  std::vector<std::unique_ptr<Client>> clients;

  for (;;) {
    std::vector<pollfd> fds = {{listenFd, POLLIN, 0}, {sacnFd, POLLIN, 0}};
    for (auto &c : clients) fds.push_back({c->fd, short(POLLIN | (c->out.empty() ? 0 : POLLOUT)), 0});
    ::poll(fds.data(), fds.size(), 20);
    const uint32_t now = millisNow();

    // sACN multicast groups follow the configured channels.
    if (joinedVersion != bridge.connectionVersion()) {
      for (uint16_t u : joined) {
        ip_mreq m{};
        uint8_t g[4];
        sacnMulticast(u, g);
        std::memcpy(&m.imr_multiaddr.s_addr, g, 4);
        setsockopt(sacnFd, IPPROTO_IP, IP_DROP_MEMBERSHIP, &m, sizeof m);
      }
      joined = bridge.universes();
      for (uint16_t u : joined) {
        ip_mreq m{};
        uint8_t g[4];
        sacnMulticast(u, g);
        std::memcpy(&m.imr_multiaddr.s_addr, g, 4);
        if (setsockopt(sacnFd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) < 0) std::perror("sACN join");
      }
      joinedVersion = bridge.connectionVersion();
    }
    uint8_t pkt[700];
    ssize_t n;
    while ((n = recv(sacnFd, pkt, sizeof pkt, 0)) > 0) bridge.sacnPacket(pkt, n, now);

    eos.poll(bridge, now);
    bridge.tick(now);
    if (bridge.installDue(now)) {  // --test-update: "install" = start this program again
      std::fflush(stdout);
      for (int fd = 3; fd < 1024; ++fd) close(fd);
      execv("/proc/self/exe", argv);
      std::perror("restart failed");
      return 1;
    }

    // New HTTP connections.
    for (;;) {
      int fd = accept(listenFd, nullptr, nullptr);
      if (fd < 0) break;
      setNonBlocking(fd);
      auto c = std::make_unique<Client>();
      c->fd = fd;
      c->since = now;
      clients.push_back(std::move(c));
    }

    // Requests.
    for (auto &c : clients) {
      if (c->sse || c->closeWhenSent) continue;
      uint8_t buf[4096];
      ssize_t r;
      while ((r = recv(c->fd, buf, sizeof buf, 0)) > 0) c->parser.feed(buf, r);
      if (r == 0) c->closeWhenSent = true;
      if (c->parser.state() == HttpParser::State::Error) {
        c->out = HttpResponse::error(c->parser.errorStatus(), "bad request").serialize();
        c->closeWhenSent = true;
      } else if (c->parser.state() == HttpParser::State::Done) {
        const HttpRequest &req = c->parser.request();
        if (req.path == "/events") {
          c->sse = true;
          c->out = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n"
                   "Connection: keep-alive\r\n\r\n" + bridge.sseSnapshot();
        } else if (req.path.rfind("/api/", 0) == 0) {
          c->out = bridge.handle(req, now).serialize();
          c->closeWhenSent = true;
        } else {
          c->out = serveStatic(webDir, req.path).serialize();
          c->closeWhenSent = true;
        }
      } else if (now - c->since > 10000) {
        c->closeWhenSent = true;
      }
    }

    // Live events to all SSE clients.
    std::string chunk;
    while (bridge.nextEvent(chunk, now)) {
      for (auto &c : clients) {
        if (c->sse && c->out.size() < 256 * 1024) c->out += chunk;
      }
    }

    // Write and clean up.
    for (auto &c : clients) {
      while (!c->out.empty()) {
        ssize_t w = send(c->fd, c->out.data(), c->out.size(), MSG_NOSIGNAL);
        if (w > 0) {
          c->out.erase(0, w);
        } else {
          if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            c->out.clear();
            c->sse = false;
            c->closeWhenSent = true;
          }
          break;
        }
      }
      if (c->sse) {
        char probe;
        if (recv(c->fd, &probe, 1, MSG_PEEK) == 0) {  // browser went away
          c->sse = false;
          c->closeWhenSent = true;
          c->out.clear();
        }
      }
    }
    for (size_t i = clients.size(); i-- > 0;) {
      if (clients[i]->closeWhenSent && clients[i]->out.empty()) {
        ::close(clients[i]->fd);
        clients.erase(clients.begin() + i);
      }
    }
  }
}
