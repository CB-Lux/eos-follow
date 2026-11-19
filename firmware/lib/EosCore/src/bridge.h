// The whole bridge logic, independent of hardware. A platform layer (Teensy or host PC)
// owns the sockets and files and feeds this class; see src/teensy and src/host.
#pragma once

#include <cstdint>
#include <deque>
#include <random>
#include <map>
#include <string>
#include <vector>

#include "eos.h"
#include "http.h"
#include "model.h"
#include "sacn.h"

namespace eos {

constexpr const char *kFirmwareVersion = "0.10.0";
constexpr uint16_t kEosTcpPort = 3037;

class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool read(const std::string &path, std::string &out) = 0;
  // Must replace the file atomically (write temp, then rename).
  virtual bool write(const std::string &path, const std::string &data) = 0;
  // False when there is no medium (e.g. no SD card found at startup).
  virtual bool available() const { return true; }
};

// Firmware update target, given by the platform (Teensy). The new firmware arrives as Intel hex text in
// pieces of whole lines; it is buffered and checked, and only installed by the platform after finish().
class FirmwareUpdater {
 public:
  virtual ~FirmwareUpdater() = default;
  virtual bool begin(size_t hexSize, std::string &error) = 0;               // prepare (erase) the buffer
  virtual bool chunk(const std::string &hexLines, std::string &error) = 0;  // whole hex lines
  virtual bool finish(std::string &error) = 0;  // EOF seen, all lines valid, built for this bridge
  virtual void abort() = 0;                     // forget the upload, old firmware stays
};

// Who is calling, from the X-Eos-Follow-Token header.
enum class Role { Guest, Spot, LightManager, Admin };
struct Caller {
  Role role = Role::Guest;
  int spot = -1;  // 0-based, follow-spot users only
  std::string name;
};

class Bridge {
 public:
  explicit Bridge(Storage &storage, FirmwareUpdater *updater = nullptr) : storage_(storage), updater_(updater) {}

  // seed: randomness from the platform (hardware RNG on the Teensy) for login tokens and the password salt.
  void begin(uint32_t now, uint64_t seed = 0);
  // Back to admin / password (USB serial "RESET ADMIN" or --reset-admin). Logs out all admin devices.
  void resetAdmin();
  // True once, shortly after a successful firmware upload: the platform then installs it and restarts.
  bool installDue(uint32_t now);
  void tick(uint32_t now);

  const Config &config() const { return config_; }
  // Changes when the Eos IP or the monitored universes change.
  uint32_t connectionVersion() const { return connectionVersion_; }

  // ---- Eos (TCP 3037, OSC 1.1 SLIP) -------------------------------------
  void eosConnected(uint32_t now);
  void eosDisconnected();
  void eosPacket(const uint8_t *data, size_t len, uint32_t now);  // one SLIP-decoded packet
  bool eosStale(uint32_t now) const;
  // Next frame to send. Only read-only queries ever come out of here.
  bool nextQuery(std::vector<uint8_t> &slipFrame);

  // ---- sACN ---------------------------------------------------------------
  void sacnPacket(const uint8_t *data, size_t len, uint32_t now);
  std::vector<uint16_t> universes() const;

  // ---- HTTP / Server-Sent Events ----------------------------------------
  HttpResponse handle(const HttpRequest &req, uint32_t now);
  // Full current state for a newly connected /events client.
  std::string sseSnapshot() const;
  // Next event to broadcast to all /events clients ("event: x\ndata: {...}\n\n").
  bool nextEvent(std::string &chunk, uint32_t now);

  // For tests and status.
  const std::vector<Cue> &cues() const { return cues_; }
  const NotesBook &notes() const { return notes_; }
  const SpotTracker &spots() const { return tracker_; }
  uint32_t queriesSent() const { return sent_; }
  uint32_t queriesRefused() const { return refused_; }
  // Queues a query if it passes the read-only allow-list; otherwise counts it as refused.
  bool queue(const OscMessage &msg);

  std::string liveJson() const;
  std::string levelsJson() const;
  std::string cuesJson() const;
  std::string oscLogJson() const;

 private:
  void handleEvent(const EosEvent &ev, uint32_t now);
  void startCueFetch(uint32_t now);
  void publishCues();
  void setActiveKey(const std::string &key);
  std::string keyFor(int list, const std::string &number) const;
  void loadNotesFor(const std::string &show);
  void saveNotes();
  void saveConfig();
  void rebuildUniverses();
  int levelPercent(const ChannelConfig &c) const;
  HttpResponse handleApi(const HttpRequest &req, uint32_t now);
  HttpResponse handleAuth(const HttpRequest &req, const Caller &who, uint32_t now);
  HttpResponse handleFirmware(const HttpRequest &req, const Caller &who, uint32_t now);
  Caller caller(const HttpRequest &req) const;
  std::string newToken();
  void ensureTokens();

  Storage &storage_;
  FirmwareUpdater *updater_;
  enum class FwState { Idle, Receiving, Ready } fwState_ = FwState::Idle;
  int fwNext_ = 0;               // next expected chunk number
  uint32_t fwActivity_ = 0, installAt_ = 0;
  Config config_;
  NotesBook notes_;
  SpotTracker tracker_;
  SacnUniverses sacn_;

  // Eos connection
  bool eosConnected_ = false;
  uint32_t lastRx_ = 0, lastPing_ = 0;
  std::deque<OscMessage> queries_;
  uint32_t sent_ = 0, refused_ = 0;
  std::string showName_;
  std::deque<std::string> oscLog_;  // last messages from Eos (pings left out), for checking real formats

  // Cue list
  int displayedList_ = 1;
  std::vector<Cue> cues_;
  std::map<int, Cue> incoming_;  // by index, while fetching
  int expected_ = -1, nextIndex_ = 0;
  uint32_t fetchActivity_ = 0, refetchAt_ = 0;
  bool loading_ = false;

  // Live cue state
  bool hasActive_ = false, hasPending_ = false;
  int activeList_ = 0, pendingList_ = 0;
  std::string activeNumber_, pendingNumber_, activeText_, pendingText_;
  float progress_ = 0;

  // Patch fetch requests (channel numbers)
  std::map<int, bool> patchWanted_;

  // Change tracking
  uint32_t cuesVersion_ = 1, notesVersion_ = 1, configVersion_ = 1, connectionVersion_ = 1;
  bool liveDirty_ = true, levelsDirty_ = true, cuesDirty_ = false, notesDirty_ = false, configDirty_ = false;
  bool notesUnsaved_ = false;
  std::mt19937_64 rng_;
  int loginFails_ = 0;
  uint32_t loginLockedUntil_ = 0;
  bool lastSaveOk_ = true;        // result of the last notes/config write
  uint32_t saveRetryAt_ = 0;      // after a failed notes write, don't retry before this
  uint32_t notesChangedAt_ = 0, lastLive_ = 0, lastLevels_ = 0, lastHeartbeat_ = 0, now_ = 0;
};

}  // namespace eos
