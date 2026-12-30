# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Eos Follow is a **bridge** between an ETC Eos lighting console and web browsers. It runs on a Teensy 4.1 with
Ethernet (or as a PC program). It serves a web UI with four modes:
- **Show:** the cue list following the active cue, plus channel levels.
- **Follow:** a big screen per follow-spot operator (up to 10), showing their steps inside each Eos cue.
- **Edit:** write those steps.
- **Setup.**

## Hard rule: the bridge is read-only towards Eos

It may only send `/eos/subscribe`, `/eos/ping` and `/eos/get/...` (no OSC wildcards). Commands, keys, channel
selection (`/eos/chan`), user changes and everything else are forbidden. This is the user's explicit
requirement. Enforcement: `isAllowedQuery()` in `firmware/lib/EosCore/src/eos.cpp`, checked in
`Bridge::queue()` and again in `Bridge::nextQuery()`, with unit tests. Never add a send path that bypasses
it. Channel levels therefore come from **passive sACN listening**, never from selecting channels.

## Commands

PlatformIO is installed with pipx (`~/.local/bin/pio`). Run these from `firmware/`:

```sh
pio test -e native                                   # all unit tests (Unity, runs on Linux)
pio test -e native -f test_core                      # one suite (all cases live in test/test_core/test_main.cpp)
pio run -e teensy41                                  # firmware.hex (pre-script embeds ../web gzipped)
pio run -e host                                      # PC bridge → .pio/build/host/program
python3 ../tools/fake_eos.py --sacn-target 127.0.0.1 --interval 3 &
.pio/build/host/program --port 8089 --web ../web --data <dir>   # then use curl / a browser
```

The web UI can be checked visually with headless Chromium (installed here). It needs `--timeout`, because the
SSE stream never finishes loading:
`chromium --headless=new --no-sandbox --window-size=1280,860 --timeout=4000 --screenshot=out.png "http://localhost:8089/#follow/1"`.
There is no Node.js, so JS can only be tested in the browser.

CI (`.github/workflows/build.yml`, ubuntu) runs the tests and both builds. It publishes
`eos-follow-teensy41.hex`, the Linux bridge binary and `fake_eos.py` to Release `latest` (every push to
`main`) and to `vX.Y` (tags).

## Architecture

- **`firmware/lib/EosCore/`** holds all the logic, with no hardware dependencies (std C++17 + ArduinoJson).
  It compiles for Teensy, the native tests and the host program.
  - `osc` handles OSC encode/decode and SLIP.
  - `eos` parses `/eos/out/...` and holds the read-only allow-list and query builders.
  - `sacn` parses E1.31 and selects sources per universe (highest priority wins; 2.5 s timeout).
  - `model` holds `Config`, `NotesBook` (steps per cue key and spot) and `SpotTracker` (current step and ON/OFF per spot).
  - `http` is a request parser and response serializer.
  - `bridge` ties it all together.
- **`Bridge`** is fed by a platform layer:
  - Inputs: `eosConnected/eosPacket/eosDisconnected`, `sacnPacket`, `handle(HttpRequest)`, `tick`.
  - Outputs: `nextQuery` (SLIP frames to Eos), `nextEvent` (SSE chunks), `universes()` + `connectionVersion()` (multicast joins), `config().eosIp`.
  - Files go through the `Storage` interface: `/config.json` and `/shows/<show>.json`.
  - Firmware updates go through the `FirmwareUpdater` interface (Teensy: `TeensyUpdater` in `main.cpp` with the
    vendored `lib/FlasherX`, whose `FLASH_RESERVE` = 256 KB protects the EEPROM; PC: `--test-update` stand-in).
- **Platform layers** only move bytes. `firmware/src/teensy/main.cpp` uses QNEthernet, SD and mDNS
  `eosfollow`, and serves gzipped assets from `web_assets.h`, which `scripts/embed_web.py` generates in the build dir.
  `firmware/src/host/main.cpp` uses POSIX `poll()` and serves `../web` from disk. The `build_src_filter`
  in `platformio.ini` picks one per environment.
- **`web/`** is plain HTML/CSS/JS with no build step. It gets live state from `GET /events` (SSE events
  `live`, `levels`, and `cues`/`notes`/`config` version bumps that trigger refetches) and uses the REST API
  in `docs/api.md`. Deep links: `#show`, `#follow/<1-10|all>`, `#edit`, `#setup`.
  UI text is translated with `t('English text')` from `web/i18n.js` (English text = key, `[de, fr]`
  per entry); add the German and French for every new UI string. The language is per device (localStorage).

Key behaviors:
- **Cue keys.** Notes are keyed by the Eos cue **UID**, falling back to `"list/number"`, so they survive
  renumbering.
- **Spot steps.** When the active cue changes, each spot resets to step 0, or -1 (nothing done yet) if its first step is `cue`. ON/OFF is the spot's state at
  the start of the cue, updated by the IN/OUT steps reached so far.
- **With GO / in cue.** Each step may carry `when`: `go` (happens with the Eos GO) or `cue` (later, operator's
  own timing). Missing: first step = `go`, later = `cue` (`stepWhen()` in `app.js`). A first step marked `cue` waits
  for Next, and the spot keeps its state until then. No automatic stepping.
- **CHANGE steps** only fill the properties that change (target/size/color/intensity); Follow shows just those,
  highlighted. The spot state (panel, zoom) carries each property forward from earlier cues (`spotStateAt()`).
- **Users.** Admin (`admin`/`password` by default), light managers (all spots) and follow-spot users (name only,
  one spot each, in list order; spot count = their number, 10 if none). Guests are read-only. Checked in
  `Bridge::handleApi` (token header `X-Eos-Follow-Token`); the UI only hides what the bridge would refuse.
- **Cue fetch.** The bridge requests the count, then asks for cues by index with at most 16 requests
  outstanding. It shows the list once complete, or after 5 s with no reply. A `notify` from Eos triggers a
  re-fetch 300 ms later.
- **Saving.** Notes are saved 1 s after the last edit. A file is written to a temp file and then renamed.

## Unverified assumptions

These come from memory and forum posts. Check them first if data looks wrong, using real Eos OSC logs:
- Cue "list" reply argument indices (`cueFromArgs` in `eos.cpp`). Seen right on Nomad: 1 uid, 2 label, 3 up,
  17 block. Verified: `<i>` in the `list/<i>/<n>` at the end of the reply address is always 0, so the index comes
  from argument 0.
- Patch reply indices: address = 5, intensity address = 6 (`patchFromArgs`).
- Whether Eos uses the absolute-address convention 513 = universe 2 / address 1.

## Workflow

- After every change: update `ROADMAP.md` (tick items, bump "Last updated", version history), commit to `main`,
  push to GitHub (`CB-Lux/eos-follow`, public, AGPL-3.0-or-later), and tag milestones (`v0.2`, …). Pushing a tag publishes its
  release files. The user wants every version recoverable.
- 3D case: `hardware/case/eos_follow_case.scad` (OpenSCAD 2021 installed here). After changing it, re-render the STLs and previews (commands in `hardware/case/README.md`) and look at the PNGs.
- UI mockup (Design canvas, page "Web bridge"): https://claude.ai/artifact/Ld4TZCQm4rEqctepVoPUS2. Update it when the UI changes a lot.
- The user never pays Apple and targets the Teensy. Don't add native app-store apps or anything that needs
  paid services.
