# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Eos Follow: iPhone/iPad (iOS 17, SwiftUI + Observation) remote display for ETC Eos lighting consoles. It shows the active cue list and follows the running cue, plus a grid of live intensities for user-chosen channels. Talks to the console over OSC 1.1 on TCP port 3037 (SLIP framing).

## Commands

The Xcode project is **generated**. `*.xcodeproj` is gitignored; edit `project.yml`, never the project file.

```sh
xcodegen                                  # generate EosFollow.xcodeproj (brew install xcodegen)
cd EosKit && swift test                   # protocol unit tests
cd EosKit && swift test --filter ParserTests/testCueListReply   # single test
xcodebuild build -project EosFollow.xcodeproj -scheme EosFollow \
  -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=NO
```

The main dev machine is Linux with **no Swift toolchain**, so nothing compiles locally. Compile and test verification comes from GitHub Actions (`.github/workflows/build.yml`, macOS runner). On every push it runs `swift test`, `xcodegen` and an unsigned device build, then packages `EosFollow.ipa`. Write Swift carefully, and say plainly when a change is unverified.

**Distribution:** the user never pays Apple. The app is sideloaded with SideStore / LiveContainer using a free Apple ID. CI publishes the unsigned IPA to the GitHub Release `latest` on each push to `main`, and to a `vX.Y` release on version tags. Don't add anything that needs a paid account or special entitlements (multicast, push, App Groups, iCloud, TestFlight).

The project is pinned to `SWIFT_VERSION 5.9` (Swift 5 language mode, not Swift 6 strict concurrency).

## Architecture

Two layers. Keep protocol logic in the package so it stays testable without iOS:

- **`EosKit/`** (Swift package, Foundation only, no UIKit/Network): `OSCMessage` encodes and decodes OSC; bundles are flattened. `SLIP` handles framing, including a streaming decoder for partial TCP reads. `EosParser` turns `/eos/out/...` messages into `EosEvent` values. `EosRequest` builds outgoing messages. `EosChannelText` reads the free-form `/eos/out/active/chan` string. `ChannelListParser` reads "1-10, 21, 50 thru 55".
- **`EosFollow/`** (iOS app):
  - `EosConnection` is an `NWConnection` wrapper: SLIP framing, auto-reconnect, callbacks on the main actor.
  - `EosStore` is the single `@Observable` state, injected through `.environment`. It turns `EosEvent`s into UI state.
  - `ChannelPoller` handles channel levels.
  - `AppSettings` is persisted in UserDefaults.
  - The views read `EosStore`.

Data flow: TCP bytes → `SLIP.Decoder` → `OSCMessage.decodePacket` → `EosParser.parse` → `EosStore.handle`.

Key Eos behaviors the design depends on:
- **Startup sequence.** On connect, the store sends `/eos/user=<oscUser>`, `/eos/subscribe=1` and a ping, then fetches cues. It pings every 5 s and reconnects if nothing has arrived for 15 s.
- **Cue fetch.** Fetching asks for the cue count first, then requests each cue one by one by index. The new cues are collected separately and only shown once all of them have arrived. Any `/eos/out/notify/cue/<list>` triggers a debounced full re-fetch.
- **Showing the active list.** With `cueList == 0`, the displayed list switches to whichever list the active cue belongs to.
- **Channel levels are polled** (sACN is ruled out: the multicast entitlement needs a paid account). Eos has no OSC way to ask a channel's level, so `ChannelPoller` selects each channel in turn (`/eos/chan`) and reads back the implicit `active/chan` text and the intensity wheel. It does this on a **dedicated OSC user**, so the operator's command line is untouched. Wheel values are matched to the channel named in the last `active/chan` message.

## Unverified assumptions

These come from forum posts and memory, not ETC docs, and are flagged ⚠ in `ROADMAP.md`. If behavior looks wrong, check here first, against real console OSC logs:
- The argument indices in the cue "list" reply (documented in `EosParser.cue(...)`).
- The text format of `/eos/out/active/chan` (label, `[level]`, `@ Pr 3` reference).
- Whether the implicit wheel and channel output follow the OSC user set with `/eos/user`.

## Workflow

- After every change: update `ROADMAP.md` (tick items, bump "Last updated", add milestone rows), commit to `main`, push to GitHub (`CB-Lux/eos-follow`, private), and tag milestones (`v0.1`, `v0.2`, …). Pushing the tag publishes that version's IPA. The user wants every version recoverable and GitHub always current.
- UI mockup (Design canvas): https://claude.ai/artifact/Ld4TZCQm4rEqctepVoPUS2. When changing the UI, update the mockup too.
