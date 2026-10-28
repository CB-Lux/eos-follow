# Eos Follow – Roadmap

Status legend: `[ ]` open · `[x]` done · `[~]` in progress / partly working

_Last updated: 2026-10-28_

---

## Phase 0 – Foundation ✅
- [x] UI mockup (iPad, iPhone, Settings): https://claude.ai/artifact/Ld4TZCQm4rEqctepVoPUS2
- [x] Swift protocol package `EosKit` (OSC encode/decode, SLIP framing, Eos parser, unit tests)
- [x] iOS app: TCP connection with auto-reconnect, cue list, follow mode, channel grid, settings
- [x] XcodeGen project (`project.yml`)
- [x] Git repository + GitHub
- [x] GitHub Actions: runs `swift test` and builds the app on macOS on every push
- [x] CI produces unsigned IPA → GitHub Release `latest` (every push to main) and `vX.Y` (tags)

## Phase 1 – First build (no Mac needed)
- [x] Repo pushed to GitHub (https://github.com/CB-Lux/eos-follow)
- [x] CI build passes (first try, Xcode 16.4)
- [x] `swift test` passes in `EosKit` (13/13, in CI)
- [x] IPA appears under Releases › latest (https://github.com/CB-Lux/eos-follow/releases/tag/latest)
- [ ] IPA installs via SideStore on iPhone
- [ ] IPA runs inside LiveContainer
- [ ] App launches on iPad (side-by-side layout)
- [ ] Local Network permission works under SideStore / LiveContainer

## Phase 2 – Test with Eos Nomad (Mac/PC)
Setup: Setup › System › Show Control › OSC › enable OSC TCP, format 1.1 (port 3037).

**Connection**
- [ ] Connects with console IP, status badge turns green
- [ ] iOS "Local Network" permission prompt appears and works (also inside LiveContainer)
- [ ] Reconnects after Nomad is closed and reopened
- [ ] Reconnects after the app was in background
- [ ] Show name appears in title

**Cue list**
- [ ] All cues of the list appear, in the correct order
- [ ] Labels are correct (⚠ argument order not yet verified)
- [ ] Up / down times correct, incl. decimals ("2.5") and minutes ("1:05")
- [ ] Delay, follow, hang badges correct
- [ ] Cue parts shown (e.g. "5 P1")
- [ ] Notes / scene shown
- [ ] Editing a cue on the console (label, time) updates the app
- [ ] Recording / deleting a cue updates the app
- [ ] Large show (300+ cues) loads fast enough
- [ ] "Follow active list" switches when another list is run
- [ ] Fixed list selection in Settings works

**Follow mode**
- [ ] GO: active cue highlighted, progress bar runs, list scrolls to it
- [ ] Pending cue outlined in orange
- [ ] Manual scroll pauses follow; "Follow active cue" button resumes
- [ ] Back / Go To Cue behaves correctly

**Channels**
- [ ] Channel levels appear for configured channels (⚠ method to verify)
- [ ] Levels change when cues run
- [ ] Preset reference badge shows when a channel is in a preset (⚠ text format to verify)
- [ ] Channel label / description shows
- [ ] Operator's command line on the console is NOT affected (separate OSC user)
- [ ] Channels that don't exist / aren't patched don't break anything
- [ ] Refresh speed acceptable; tune default interval

## Phase 3 – Test on a real console
- [ ] Same checklist as Phase 2 on a real Eos / Ion / Element
- [ ] Network with fixed IP, Wi-Fi access point at the desk
- [ ] Long run (full show) – stable, no disconnects, screen stays on
- [ ] Battery usage acceptable

## Phase 4 – Improvements (after testing)
- [ ] Fix parsing based on real OSC logs (cue args, active/chan text)
- [ ] Console discovery (no need to type the IP) via Eos UDP discovery
- [ ] Several saved consoles (main / backup)
- [ ] Show cue fade countdown / remaining time
- [ ] Bigger "stage manager" mode: only current + next cue, very large text
- [ ] Channel groups (named sets of channels), reorder tiles
- [ ] Show other parameters (color swatch, focus) for channels
- [ ] ~~Real-time levels via sACN~~ – not possible: needs Apple's multicast entitlement (paid account only)
- [ ] App icon and launch screen
- [ ] Landscape tweaks for iPhone

## Phase 5 – Distribution (free, no Apple Developer account)
- [ ] Tag `v1.0` → permanent IPA release
- [ ] Short install guide for the team (SideStore / LiveContainer)
- [ ] (optional) SideStore source (`apps.json`) for one-tap updates – needs a public repo or public IPA hosting

---

## Version history
Each change is a git commit on `main`. Milestones get a tag (`v0.1`, `v0.2`, …).
To go back: GitHub › Commits / Tags, or `git checkout <tag>`.

| Version | Date | Notes |
|---|---|---|
| v0.1 | 2026-10-28 | First complete code (untested): cue list, follow, channel grid, settings, CI |
| – | 2026-10-28 | Distribution switched to unsigned IPA for SideStore / LiveContainer |
