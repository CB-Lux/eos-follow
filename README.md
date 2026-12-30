# Eos Follow

A small box on the show network (**Teensy 4.1 + Ethernet**) that reads an ETC Eos console and
serves a web page to any phone, tablet or computer, with no app to install:

- **Show:** the cue list following the running cue (labels, times, delay/follow/hang), and live
  intensities of chosen channels. The **Follow cues** button also shows each spot's steps under every cue.
- **Follow:** a big screen for each follow-spot operator (up to 10). It lists every cue where that spot
  has something to do. The running cue is highlighted, with its steps marked one by one (IN, OUT,
  back IN…), and the standby cue is outlined. It also shows whether the spot should be ON or OFF. There is
  also an overview of all spots for the stage manager.
- **Edit:** write the follow-spot steps for each cue. Saved on the bridge and shown live on every screen.
  To move steps to another cue, drag a step (⠿) or a spot tab onto a cue on the left, or use "Move…".
- **Setup:** console IP, channels, spot and operator names, backup / restore.

**Read-only:** the bridge never controls Eos. It only *asks* questions (`/eos/get/…`,
`/eos/subscribe`, `/eos/ping`), and everything else is blocked in the firmware. Channel levels are read
passively from sACN. See [Safety](#safety).

## Hardware

| Part | Notes |
|---|---|
| Teensy 4.1 | the version without PSRAM is fine |
| Teensy 4.1 Ethernet kit (MagJack + cable) | wired Ethernet to the show network |
| microSD card | any size, FAT32; holds settings and notes (Eos IP and network settings are also kept in the Teensy EEPROM) |
| USB power supply (5 V) | or a PoE splitter with USB output |
| small case | |

Phones and tablets connect through the show network's Wi-Fi access point.

## Install the firmware

1. Download `eos-follow-teensy41.hex` from GitHub › Releases › **latest** (or a version such as `v0.2`).
2. Install the free [Teensy Loader](https://www.pjrc.com/teensy/loader.html) (Windows / Mac / Linux).
3. Connect the Teensy by USB, open the `.hex` file in Teensy Loader, then press the button on the Teensy.

## Updating (from v0.10 on, no USB needed)

Notes, settings, users and the EEPROM copy stay. The web UI is inside the firmware and updates with it.

- **From a browser** (phone, tablet, laptop on the same network): download `eos-follow-teensy41.hex` from the
  release, log in as admin, then **Setup › Firmware update** › choose the file › **Update**. The bridge checks
  the whole file first (hex checksums, built for Teensy 4.1, contains the Eos Follow ID). Only then does it
  copy it over the old program and restart (about 30 s). The page reloads by itself.
- **From the SD card:** copy the file to the card as `eos-follow.hex` and restart the bridge. Afterwards the
  file is renamed to `eos-follow.hex.done`, or to `eos-follow.hex.bad` if it was refused. The serial monitor
  says why.
- **If something goes wrong:** a refused or interrupted upload changes nothing, and the old firmware keeps
  running. Only a power cut during the few seconds of copying can leave the Teensy without a program. Then
  flash once by USB with Teensy Loader, as above. Do the first update with the cable within reach.
- A bridge older than v0.10 must be flashed by USB once.

How it works: the new firmware is buffered in the free flash above the program (below the 256 KB EEPROM
area), using the public-domain [FlasherX](https://github.com/joepasquariello/FlasherX) code in
`firmware/lib/FlasherX`.

## First start

1. Plug in Ethernet + power. The bridge uses DHCP. Without DHCP it falls back to **10.101.50.50 / 255.255.0.0**
   (changeable in Setup).
2. Open `http://eosfollow.local` or the bridge's IP in a browser. The USB serial monitor at 115200 baud
   also prints the address.
3. **Setup** tab: enter the Eos IP and add the channels to monitor (`1-10, 21`), then press
   **Fetch addresses from Eos** and **Save**.
4. On Eos: *Setup › System › Show Control › OSC*: enable OSC and set the TCP format to **1.1** (port 3037).
   sACN output must be on the network (the usual setup).
5. Name the spots and operators in Setup, then write steps in **Edit**.
6. Operators open the page, choose **Follow** and pick their spot. Bookmark `http://eosfollow.local/#follow/1` …
   `#follow/10` for each device.

## Safety

- The firmware has no generic "send": the only path to Eos is `isAllowedQuery()`
  (`firmware/lib/EosCore/src/eos.cpp`), checked twice. It allows exactly `/eos/subscribe`, `/eos/ping` and
  `/eos/get/…` without wildcards. Unit tests verify that commands, keys, channel selection and user changes
  are refused. Setup › Status shows the number of queries sent and refused.
- Channel levels come from **listening** to sACN. The bridge never selects channels.
- To check on a real console, watch Eos's incoming OSC log (Diagnostics tab): only get/subscribe/ping
  should appear. For extra isolation, a managed switch can restrict the bridge to TCP 3037 towards the console.

## Develop and test without hardware

Needs [PlatformIO](https://platformio.org) (`pipx install platformio`).

```sh
cd firmware
pio test -e native                    # unit tests (protocol, sACN, notes, read-only guard, full bridge)
pio run -e teensy41                   # firmware → .pio/build/teensy41/firmware.hex
pio run -e host                       # the same bridge as a PC program

python3 ../tools/fake_eos.py --sacn-target 127.0.0.1 &      # fake console: cues, GOs, sACN
.pio/build/host/program --port 8080 --web ../web --data ./bridge-data
# open http://localhost:8080, Setup: Eos IP 127.0.0.1, channels 1-10
```

`fake_eos.py` prints any message from the bridge that is not a read-only query in red.
With `--interval 0` you run the cues by hand: Enter = GO, a cue number (`12.5`) = go to that cue, `b` = back.
The PC program can also run the bridge for real, e.g. on a Raspberry Pi or a laptop.

API reference: [docs/api.md](docs/api.md). Roadmap and test checklist: [ROADMAP.md](ROADMAP.md).

## License

Copyright © 2026 CB-Lux.

Eos Follow is free software: you can redistribute it and/or modify it under the terms of the
**GNU Affero General Public License, version 3 or (at your option) any later version**
(SPDX: `AGPL-3.0-or-later`). Full text: [LICENSE](LICENSE).

In short: you may use, study, change and share it, also commercially. If you distribute it, or run a
modified version that others use over the network, you must offer them the source code under the same license.
It comes with **no warranty**.

Third-party code:

| Component | License | Used in |
|---|---|---|
| [QNEthernet](https://github.com/ssilverman/QNEthernet) (with lwIP) | AGPL-3.0-or-later (lwIP: BSD-3-Clause) | Teensy firmware |
| [ArduinoJson](https://arduinojson.org) | MIT | all builds |
| [FlasherX](https://github.com/joepasquariello/FlasherX) (vendored in `firmware/lib/FlasherX`) | Public domain | Teensy firmware |
| [Unity](https://github.com/ThrowTheSwitch/Unity) | MIT | unit tests only |

ETC and Eos are trademarks of Electronic Theatre Controls, Inc. This project is not affiliated with ETC.
