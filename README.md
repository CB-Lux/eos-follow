# Eos Follow

iPhone/iPad remote display for ETC Eos: shows the active cue list (number, label, up/down times,
delay, follow/hang) and follows the active cue, plus a panel with live intensities of chosen channels.

## Build (on a Mac with Xcode 15+)

```sh
brew install xcodegen
cd "Follow App"
xcodegen            # creates EosFollow.xcodeproj
open EosFollow.xcodeproj
```
In Xcode: select the *EosFollow* target › Signing & Capabilities › choose your Team
(and change the bundle id `com.example.eosfollow` if needed), then run on a simulator or device.

Protocol tests: `cd EosKit && swift test` (or open `EosKit/Package.swift` in Xcode and press ⌘U).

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
