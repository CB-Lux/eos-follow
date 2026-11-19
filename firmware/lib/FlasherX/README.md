# FlasherX (vendored)

From https://github.com/joepasquariello/FlasherX (public domain), by Joe Pasquariello, Jon Zeeff,
Deb Hollenback, Niels A. Moseley, with Paul Stoffregen's flash routines and Intel hex parser.

Used by the Teensy firmware for updates from the browser / SD card (`firmware/src/teensy/main.cpp`).

Changes for Eos Follow:
- `hex_info_t`, `parse_hex_line()` and `process_hex_record()` are declared in `FXUtil.h` (were local to the .cpp).
- `FLASH_RESERVE` for Teensy 4.1 = 256 KB, so the EEPROM emulation area at the top of
flash is never used as buffer or erased. The bridge places the buffer itself (from the linker's
`_flashimagelen`) instead of `firmware_buffer_init()`'s downward scan.
