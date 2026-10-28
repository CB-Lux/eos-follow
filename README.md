# Eos Follow

iPhone/iPad remote display for ETC Eos: shows the active cue list (number, label, up/down times,
delay, follow/hang) and follows the active cue, plus a panel with live intensities of chosen channels.

## Install on iPhone / iPad (no Mac, no paid Apple account)

GitHub Actions builds an **unsigned IPA** on every push:
- newest build: GitHub › Releases › **latest** › `EosFollow.ipa`
- fixed versions: GitHub › Releases › `v0.2`, `v1.0`, …

Download the IPA on the device and open it with **SideStore** (signed with your free Apple ID,
refreshed every 7 days by SideStore) or import it into **LiveContainer** (no 3-app limit, the app
does not expire on its own). The repo is private, so download while logged in to GitHub in Safari.

## Build locally (optional, Mac with Xcode 15+)

```sh
brew install xcodegen
xcodegen            # creates EosFollow.xcodeproj
open EosFollow.xcodeproj
```
A free "Personal Team" in Xcode is enough to run on your own device. Protocol tests:
`cd EosKit && swift test`.

## Console setup

Setup › System › Show Control › OSC: enable **OSC TCP**, format **1.1** (SLIP, port 3037).
In the app, open Settings, enter the console IP, pick an OSC user (default 99) and the channels
(`1-10, 21, 50 thru 55`). Works with Eos Nomad on a Mac/PC for testing.

## How it works

- `EosKit/` – OSC encoding, SLIP framing, parser for `/eos/out/...` messages (no UIKit, unit tested).
- `EosFollow/Net/EosConnection.swift` – TCP connection, auto-reconnect.
- `EosFollow/Store/EosStore.swift` – subscribes, fetches the cue list, tracks active/pending cue,
  re-fetches when the console reports a cue change.
- `EosFollow/Store/ChannelPoller.swift` – Eos has no OSC "get channel level", so the app selects each
  monitored channel in turn **on its own OSC user** and reads back the intensity wheel and
  `/eos/out/active/chan` text (label, preset reference). Refresh rate = channels × interval.
- Following: the list auto-scrolls to the active cue. Scrolling by hand pauses following;
  tap "Follow active cue" to resume.
