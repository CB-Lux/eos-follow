# Bridge HTTP API

Served by the bridge on port 80 (Teensy) or `--port` (PC build). All JSON. Implemented in
`firmware/lib/EosCore/src/bridge.cpp` (`Bridge::handleApi`), used by `web/app.js`.

## Live updates: `GET /events` (Server-Sent Events)

On connect: `live` and `levels` snapshots. Then:

| event | data | when |
|---|---|---|
| `live` | see below | cue / progress / connection / spot step changes (max 10/s) |
| `levels` | `{"<channel>": 0-100 \| null}` | sACN levels changed (max 5/s); `null` = no sACN data |
| `cues` | `{"version":n}` | cue list reloaded → fetch `/api/cues` |
| `notes` | `{"version":n}` | notes or spots changed → fetch `/api/notes` |
| `config` | `{"version":n}` | settings changed → fetch `/api/config` |

`live`:
```json
{"eos":"connected|connecting|unconfigured","show":"Hamlet","saved":true,"list":1,"loading":false,
 "active":{"list":1,"number":"12","key":"<uid>","progress":0.62} | null,
 "pending":{"list":1,"number":"13","key":"<uid>"} | null,
 "activeText":"1/12 Ghost appears 5 62%","pendingText":"1/13 ...",
 "spots":[{"step":0,"on":true}, ... 10],
 "versions":{"cues":2,"notes":5,"config":3},
 "queries":{"sent":120,"refused":0}}
```
`saved` is false while notes have changes that could not be written (SD card problem; retried every 5 s).
`spots[].step` = last step reached in the active cue; -1 = none yet (first step is "in cue").
`spotCount` = number of follow-spot users, or 10 when there are none.

## Users and permissions

Send the token from `/api/login` as header `X-Eos-Follow-Token`. No token = guest.

| Call | Guest | Follow-spot user k | Light manager | Admin |
|---|---|---|---|---|
| every GET, `/events` | ✓ | ✓ | ✓ | ✓ |
| `PUT /api/notes/cue?spot=n` | – | n = k | ✓ | ✓ |
| `POST /api/spot/next·prev·reset?spot=n` | – | n = k | ✓ | ✓ |
| `PUT /api/spots` | – | only its own entry may differ | ✓ | ✓ |
| `PUT /api/config` | – | ✓, network fields kept | ✓, network kept | ✓ |
| `POST /api/patch/fetch`, `/api/cues/refresh` | – | ✓ | ✓ | ✓ |
| `PUT /api/backup` | – | – | ✓ | ✓ |
| `PUT /api/users`, `PUT /api/admin`, `/api/firmware…` | – | – | – | ✓ |

Refused → 403 `{"error":"not allowed"}`.

| method | path | body | result |
|---|---|---|---|
| POST | `/api/login` | `{"user":"Ben"}` (follow-spot user or light manager, no password) or `{"admin":"admin","password":"…"}` | `{"token","name"}`; 5 wrong passwords → 429 for 30 s |
| GET | `/api/whoami` | | `{"role":"guest|spot|lm|admin","name","spot?"}` |
| PUT | `/api/users` | `[{"name","role":"spot|lm"}]` (≤ 10 spot, ≤ 4 lm; spot users in spot order) | public config; a user keeps their token while the name stays |
| PUT | `/api/admin` | `{"name?","password?"}` (≥ 4 chars) | `{"token","name"}` – a new password gives a new admin token |

Firmware update (admin, Teensy only; the PC bridge answers `supported:false` / 501):

| method | path | body | result |
|---|---|---|---|
| GET | `/api/firmware` | | `{"supported","version","state":"idle|receiving|ready","next"}` |
| POST | `/api/firmware/begin` | `{"size":<hex text length>}` | erases the flash buffer |
| POST | `/api/firmware/chunk?n=0,1,…` | ≤ 256 KB of whole Intel hex lines | 409 if `n` is not the next one; a bad line aborts |
| POST | `/api/firmware/finish` | | checks EOF, address range and the ID `EOSFOLLOW-FW-T41`, then `{"rebooting":true}`; installs 1.5 s later |
| POST | `/api/firmware/abort` | | forget the upload (also after 60 s without a chunk) |

Default admin: `admin` / `password` (`defaultPassword: true` in `/api/config` until changed). Forgotten: USB serial
`RESET ADMIN` (Teensy) or `--reset-admin` (PC bridge). `GET /api/config` never contains tokens or the password hash
(stored as salted SHA-256).

## Endpoints

| method | path | body / query | result |
|---|---|---|---|
| GET | `/api/state` | | `live` object |
| GET | `/api/cues` | | `{"list":1,"version":n,"cues":[{"key","number","part?","label","up","down","delay?","follow?","hang?","mark?","block?","notes?","scene?"}]}` |
| POST | `/api/cues/refresh` | | re-fetch the cue list from Eos |
| GET | `/api/levels` | | `{"1":100,"2":null}` |
| GET | `/api/notes` | | notes book (below) |
| PUT | `/api/notes/cue` | `?key=<cue key>&spot=1..10`, body `{"list","number","label","steps":[step]}` | replaces that spot's steps for that cue |
| PUT | `/api/spots` | `[{"name","op","color"}]` (up to 10) | |
| POST | `/api/spot/next` · `/prev` · `/reset` | `?spot=1..10` | `{"step":n}` |
| GET / PUT | `/api/config` | `{"eosIp","eosName","consoles":[{"name","ip"}],"cueList","dhcp","ip","mask","gateway","channels":[{"channel","label","address","wide"}]}`; GET also `"users":[{"name","role","spot?"}]`, `"adminName"`, `"defaultPassword"` | PUT → `{"rebootRequired":bool}` |
| POST | `/api/patch/fetch` | | asks Eos (`/eos/get/patch/<ch>`) for every configured channel's address |
| GET | `/api/backup` | | notes file download |
| PUT | `/api/backup` | notes file | replaces all notes of the current show |
| GET | `/api/status` | | firmware, uptime, Eos, `storage` (`ok`/`missing`/`error`), `notesFile`, queries sent/refused, sACN universes |
| GET | `/api/debug/osc` | | last 100 messages received from Eos (pings left out), `"<ms> <address> <type>:<value> …"` |

Cue **key** = Eos cue UID (stable when cues are renumbered), or `"list/number"` if Eos sent no UID.
Channel **address** = Eos absolute address of the intensity: `(universe-1)*512 + address` (2/1 = 513).

Step: `{"action":"in|out|change|note","target","size","color","intensity","text","when":"go|cue"}` (all but action optional, max 200 chars).
`when`: `go` = happens with the Eos GO, `cue` = later within the cue (operator's own timing). Missing: the first step
of a cue counts as `go`, later steps as `cue`. A cue whose first step is
`cue` starts with `step` = -1 (nothing done, ON/OFF unchanged) until Next. Later steps always wait for Next.

Notes book (`/shows/<show>.json` on the SD card):
```json
{"format":"eos-follow-notes","version":1,
 "spots":[{"name":"Follow 1","op":"Marie","color":"#f59e0b"}, ...],
 "cues":{"<key>":{"list":1,"number":"12","label":"Ghost appears","steps":{"1":[step...],"2":[...]}}}}
```

## What the bridge sends to Eos

Only `/eos/subscribe`, `/eos/ping` and `/eos/get/...` (no wildcards), enforced by
`isAllowedQuery()` in `eos.cpp` and checked twice before sending. Everything else is refused and
counted in `queries.refused`.
