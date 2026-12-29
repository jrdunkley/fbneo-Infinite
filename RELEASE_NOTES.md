# fbneo-Infinite 1.2

Standalone Windows release of the unified hardware-accurate CPS3 emulator from Super Street Fighter 3 1.2, built from the same emulator source tree (`timing 0x20261229`). The emulator shipped inside Super Street Fighter 3 1.2 differs only in 32 ROM CRC32 fields (128 bytes) matching its game data; this standalone release retains stock ROM definitions so it loads unmodified original ROM sets (`sfiii3nr1.zip` + `sfiii3.zip`).

## What's new since 1.07b

### Unified CPS3 Hardware Model (`0x20261229`)
- **Dual-clock board CPU & bus timing (`cps3_timing.h`):** Authentic factory **25.000 MHz** crystal default (`419,467` clocks/frame), with `INFINITE_CPS3_CLOCK=24` for **24.576 MHz** (`412,353` clocks/frame) and `INFINITE_CPS3_TIMING=0` for standard timing. Adds SH7604 1-deep write buffer (`WB1`), HM514260CJ7 1 KB DRAM open-page timing (`H1`), WCR `AA57` bus idle cycles, speculative taken-branch fetches, `JMP @Rm` / `LDS.L @Rm+,PR` interlocks, 32-bit uncached flash fetches, first-read memory latencies, and motherboard-domain fractional carries—verified 100% against film from both Standard (`24.576 MHz`) and Custom (`25.000 MHz`) boards.
- **CPS3 video hardware rules (`cps3_board.h`, `cps3run.cpp`):** Scanline-paced Colour DMA with wired-OR bus collision and run-on law, progressive art upload landing and measured busy-bit rise latency, live M32 Rev01B CRTC beam readback, silicon-matched 6-bit colour blend and fade register polarity (`A8` low byte red / high byte green), per-scanline sprite tile budget (`159 - nlay`), C9 tilemap line-zoom, C14 SS text tile-0 rendering, and unmapped external bus-read detection.
- **CPS3 sound hardware rules (`cps3snd.cpp`):** CPU-time sample stepping (one-shot voice end clear, `0 -> 1` write-edge re-keying, 24-bit address wrap and end compare, linear interpolation, loop overshoot preservation) and board-internal symmetric `-3.02 dBFS` (`23,170`) mixing ceiling (`INFINITE_CPS3_SND_CEILING`).

### Renderer, Audio, Stability & Integrator Updates
- **Direct3D 9Ex reliability & latency (`vid_directx9.cpp`, `rc_chain.h`, `lola_chain.h`, `app.rc`):**
  - Exclusive fullscreen with VSync off now presents immediately (`D3DPRESENT_INTERVAL_IMMEDIATE`); **Enable VSync** now applies to both fullscreen and windowed modes.
  - Caps GPU frame queue via `SetMaximumFrameLatency(1)` on creation and across resets.
  - Replaces deprecated `TestCooperativeLevel` with `Direct3D9Ex::CheckDeviceState` for clean `DEVICELOST`, `DEVICEHUNG`, `MODE_CHANGED`, and `DEVICEREMOVED` recovery.
  - Caches HardFX shader state blocks and clears history cleanly across resets.
- **Audio stall handling (`aud_dsound3.cpp`):** Single-frame underrun conceals with previous audio; multi-frame stalls refill silence so freezes never loop a 60 Hz buzz.
- **Large Address Aware (`LAA`) on x86 (`makefile.mingw`):** 32-bit binary links with `-Wl,--large-address-aware`.
- **Netplay-integrator hooks (`infinite_quark.cpp`, `run.cpp`, `infinite_page_snapshots.h`):**
  - Peer clock balance (`INFINITE_RIFT_BALANCE`, on by default; `INFINITE_RIFT_BALANCE=0` to disable) with 4-second warmup and outlier filtering.
  - RunAhead page-store snapshot support for `sfiii3nr1` settled-image sessions.
  - Peer disconnect/stall watchdog posting clean `WM_CLOSE`.
  - Optional strictly validated relative `INFINITE_ENTRY_STATE` (`modes\*.fs` or `savestates\*.fs`) for shared-folder multi-mode integrators.

## Downloads

- `fbneo-Infinite-1.2-windows-x64.zip` and `fbneo-Infinite-1.2-windows-x86.zip`: standalone emulator, HardFX shaders, documentation, and licences.
- `fbneo-Infinite-1.2-source.zip`: matching complete source tree (also in this repository).
- `SHA256SUMS.txt`: SHA-256 checksums for all three archives.

No ROMs, BIOS images, game modifications, saved states, GGPO libraries, or Infinite client files are included.

## Save-State Compatibility Notice

Save states from fbneo-Infinite `1.07b`, upstream FBNeo, or Fightcade will not load under 1.2's board model (`0x20261229`). Save states created in fbneo-Infinite 1.2 load identically across x86 and x64.

## Verified

Tested locally on Windows (x86 and x64) against stock `sfiii3nr1` + `sfiii3`:

- Cold boot under default `25.000 MHz` board timing (`0x20261229`), `INFINITE_CPS3_CLOCK=24` (`24.576 MHz`), and `INFINITE_CPS3_TIMING=0` (standard timing fallback).
- Save-state save/reload continuation exactness (512 KB main RAM byte-for-byte equal to uninterrupted run).
- Bit-exact x86 == x64 parity across all timing modes and save-state continuation.
- PE verification: Large Address Aware (`LAA=True`) on x86 and x64, pure Windows system DLL imports only, zero app-local DLL dependencies.
- Source boundary checks (`tools/verify_source.py`), packaging integrity, and Windows Defender scan.

See [VERIFICATION.json](VERIFICATION.json) for exact executable hashes and results. Physical input-to-picture latency was not measured.
