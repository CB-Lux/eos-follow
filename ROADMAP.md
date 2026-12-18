# Eos Follow – Roadmap

Status legend: `[ ]` open · `[x]` done · `[~]` in progress / partly working

_Last updated: 2026-12-18_

---

## Phase A – iOS app (archived)
- [x] SwiftUI app: cue list + follow, channel levels, settings. Kept on branch `ios-app`, tag `ios-final`
- [x] UI mockup (iPad, iPhone, Settings): https://claude.ai/artifact/Ld4TZCQm4rEqctepVoPUS2 (page "iOS (archived)")
- Replaced by the web bridge (no sideloading, works on any device, follow-spot notes)

## Phase 0 – Bridge foundation ✅
- [x] Portable core `firmware/lib/EosCore`: OSC/SLIP, Eos parser, sACN receiver, notes, HTTP API
- [x] Read-only guard: only `/eos/get/…`, `/eos/subscribe`, `/eos/ping` can reach Eos (unit tested)
- [x] Teensy 4.1 firmware (QNEthernet, SD card, mDNS `eosfollow.local`) – compiles
- [x] Same bridge as a PC program (`pio run -e host`)
- [x] Web UI: Show · Follow (operator + overview) · Edit · Setup
- [x] `tools/fake_eos.py`: fake console (cues, GOs, sACN) that flags forbidden messages
- [x] 17 unit tests pass; end-to-end test PC bridge ↔ fake Eos: cues, follow, patch fetch, levels, notes, live updates, 0 forbidden
- [x] CI on Linux: tests + firmware + PC build → Releases `latest` / `vX.Y`
- [x] Web UI mockup (Show, Follow phone + iPad – clickable, Overview, Edit, Setup): same canvas, page "Web bridge"
- [x] 3D-printable case (OpenSCAD, parametric): `hardware/case/` – dimensions not yet measured
- [x] 19" 1U rack panel version (3 parts bolted together, same box): `hardware/case/eos_follow_rack_1u.scad`

## Phase 1 – Bench test with the Teensy (needs hardware)
- [~] Buy: Teensy 4.1, Ethernet kit (soldered ✅), microSD card (not yet), USB supply, rubber feet
- [ ] Measure the boards, adjust `hardware/case/eos_follow_case.scad`, print the fit test, then base + lid
- [ ] Boards fit, ports line up, SD card can be inserted/removed, lid snaps on
- [x] Flash `eos-follow-teensy41.hex` with the Teensy Loader
- [~] Serial monitor shows the IP ✅; page opens by IP ✅; `http://eosfollow.local` not yet confirmed
- [~] DHCP works ✅; the static fallback works without DHCP
- [x] Static IP / settings / notes lost after restart: every SD file was written empty (`truncate()` without size = 0 bytes). Fixed in v0.7.2, writes now verified
- [x] Eos IP + network settings also stored in EEPROM (backup when the SD card is missing / unreadable)
- [x] Named consoles: save several (name + IP) and choose one in Setup
- [x] SD card state visible: Setup › Status (OK / not found / write error, notes file), red "Notes NOT saved" bar; failed saves retried every 5 s
- [ ] Check on the Teensy that Setup › Status shows "SD card OK" and the notes file appears on the card
- [x] Follow: tap a cue → zoom with all info (Eos times / notes, spot state carried from earlier cues, all step details, other spots)
- [x] Follow: spot state panel (left on tablets, strip on phones) while ON – actor + intensity big, size + color small
- [x] Edit: CHANGE picks what changes from a dropdown (actor / size / color / intensity, several per step); Follow shows only the changes, highlighted
- [x] Users: admin (admin/password), light manager, follow-spot users (name only), guests read-only; spot count = users
- [ ] Change the default admin password on the real bridge
- [ ] SD card: settings + notes survive a power cycle
- [ ] Run `tools/fake_eos.py` on a laptop and point the bridge at it: cue list, GOs, levels
- [ ] 10+ browsers connected at once (phones + laptop), all update live
- [ ] Unplugging / replugging Ethernet: everything reconnects by itself

## Phase 2 – Test with Eos Nomad / a real console
Setup: Eos OSC enabled, TCP format 1.1 (port 3037); sACN output on.

**Safety**
- [ ] Eos Diagnostics OSC log: only `/eos/get`, `/eos/subscribe`, `/eos/ping` from the bridge
- [x] Setup › Status: "Refused" stays 0 (Nomad, 185 queries)
- [ ] Console operator sees no effect at all (command line, selection, user)

**Cue list** (⚠ argument order only partly verified: uid, label, up time, block look right on Nomad)
- [x] Fixed in v0.2.2: only one cue showed – the `list/<i>/<n>` in the reply address is always 0 on a real Eos, the cue index is argument 0
- [ ] All cues appear in the right order, labels correct
- [ ] Up/down times, delay, follow, hang correct (decimals, minutes)
- [ ] Cue parts, Eos notes, scenes
- [ ] Editing / recording / deleting a cue on the console updates the page
- [ ] "Follow active list" switches lists; a fixed list also works
- [ ] Large show (300+ cues) loads in acceptable time

**Following**
- [~] v0.2.3: active cue no longer cleared by a bare `/eos/out/active/cue <progress>` (suspected cause of "No active cue" on Nomad – confirm)
- [x] `GET /api/debug/osc`: last 100 messages from Eos, to check real formats without the Eos Diagnostics tab
- [ ] GO / Back / Go To Cue: active cue highlighted, progress bar, next cue outlined
- [ ] Manual scroll pauses following; "Follow active cue" resumes

**Channels** (⚠ patch reply format not yet verified)
- [ ] "Fetch addresses from Eos" fills correct addresses and labels
- [ ] Multi-parameter fixtures: intensity address correct (or entered by hand)
- [ ] Levels follow the stage, incl. 16-bit fixtures
- [ ] Several sACN sources / priorities (backup console) behave

**Follow-spot notes**
- [ ] Edit: add, reorder and delete steps, save; visible live on other devices
- [ ] Operator screen: steps reset to the first step on every GO; Next/Back; ON/OFF correct
- [ ] Notes stay on the right cue after renumbering on Eos (UID)
- [ ] Notes are per show: loading another show file switches notes
- [ ] Backup download / restore
- [ ] Keep-screen-on works on iPhone and Android

## Phase 3 – Improvements (after testing)
- [x] Show: "Follow cues" toggle shows the steps of the spots in use under each cue (v0.3)
- [x] Follow: one scrolling list of all cues with steps for the spot, active cue highlighted, standby outlined,
  Next/Back fixed at the bottom (v0.3)
- [x] Edit: move one step or all steps of a spot to another cue – drag & drop or "Move…" for touch (v0.3)
- [ ] Try drag & drop on the real devices (iPad Safari, Android Chrome); phones use "Move…"
- [ ] Fix parsing based on real OSC logs (cue args, patch args)
- [x] UI languages English / German / French, chosen per device in Setup (defaults to the device language);
  IN/OUT/CHANGE/NOTE and ON/OFF stay English. Setup › Info: version, credits, GitHub link (v0.5), cb-lux.com + contact email (v0.5.1)
- [ ] Make the GitHub repo `CB-Lux/eos-follow` public so the Info link works for everyone (now private → 404)
- [ ] Have a native speaker check the German and French texts on site
- [x] Per step "With GO" tick box in Edit: GO / IN CUE tag in Show, Follow, print and CSV (label only) (v0.6)
- [x] Print only in Setup, with a choice of details (GO / in cue, size, colour, intensity, note) (v0.6)
- [ ] Copy steps from another cue / spot; templates ("IN on X")
- [x] Print / PDF cue sheets: one spot, every spot one page each, or all spots on one sheet (Setup and Follow) (v0.4)
- [x] Files: notes as CSV, settings file (console, channels, spots) to set up a spare bridge, load a notes file
  with merge of chosen spots (cues matched by UID, then number) or full replace (v0.4)
- [ ] Try print / PDF and save / load files on iPad Safari and Android Chrome (USB stick via Files app)
- [ ] Timed steps (e.g. +12 s after GO) as an option
- [ ] Optional PIN for Edit/Setup
- [x] Firmware update over the network (no USB): Setup › Firmware update, or `eos-follow.hex` on the SD card
- [ ] First real browser update on the Teensy (with the USB cable within reach)

## Phase 4 – Show use
- [ ] Tag `v1.0` → permanent release
- [ ] Short guide for operators (how to open, pick spot, Next step)
- [ ] Spare Teensy + SD card with a backup of the notes

---

## Version history
Each change is a git commit on `main`. Milestones get a tag. To go back: GitHub › Tags, or `git checkout <tag>`.

| Version | Date | Notes |
|---|---|---|
| v0.1 | 2026-10-28 | iOS app: cue list, follow, channel levels (CI-built IPA) |
| ios-final | 2026-10-28 | Last iOS version, archived on branch `ios-app` |
| v0.2 | 2026-10-28 | Teensy web bridge: read-only Eos, sACN levels, follow-spot notes, 4-mode web UI |
| v0.2.1 | 2026-10-28 | Same as v0.2 + CI fix so the release contains the firmware (v0.2 has no release files) |
| v0.2.2 | 2026-11-04 | First Nomad test: full cue list loads (cue index read from argument 0, not the reply address) |
| v0.2.3 | 2026-11-04 | Active cue kept when Eos sends the bare progress message; `/api/debug/osc` log of Eos messages |
| v0.3 | 2026-11-04 | Follow steps in Show (toggle), Follow lists all the spot's cues, move steps between cues in Edit (its firmware still reports 0.2.3; `latest` reports 0.3.0) |
| v0.4 | 2026-11-04 | Files & print: print / PDF cue sheets per spot, CSV export, settings file, load notes with merge per spot |
| v0.5 | 2026-11-04 | UI in English / German / French (per device), Setup › Info with GitHub link and credits, phone tabs fit longer names |
| v0.5.1 | 2026-11-04 | Setup › Info: link to cb-lux.com and contact email |
| v0.6 | 2026-11-05 | Steps marked "with GO" or "in cue" (Edit tick box, tags in Show / Follow / print / CSV); print details choice; Print button only in Setup |
| v0.6.1 | 2026-11-13 | 3D print: 19" 1U rack panel version of the case (3 parts, M3 bolted) |
| v0.7 | 2026-11-19 | Named consoles (save several, choose one in Setup); Eos IP + network settings backed up in the Teensy EEPROM |
| v0.7.1 | 2026-11-19 | SD card state in Setup › Status, red warning when notes cannot be saved, save retry every 5 s; tests for show-change loading |
| v0.7.2 | 2026-11-19 | Fix: files on the SD card were saved empty (0 bytes), so settings, static IP and notes were lost; each write is now checked |
| v0.8 | 2026-11-19 | Follow: cue zoom + spot state panel (values carried from earlier cues); Edit: CHANGE with "what changes" dropdowns, shown highlighted |
| v0.9 | 2026-11-19 | Users: admin (password), light managers, follow-spot users (own spot only), read-only guests; spot count = number of users; RESET ADMIN over USB |
| v0.10 | 2026-11-19 | Firmware update from the browser (Setup, admin) or from the SD card – no USB needed after this version |
| v0.10.1 | 2026-12-18 | Open source: AGPL-3.0-or-later (`LICENSE`), license + third-party section in the README |
