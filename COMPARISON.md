# How fbneo-Infinite compares

This page backs the summary in the [README](README.md). It compares fbneo-Infinite **1.2** with the public source of FinalBurn Neo and Fightcade's FBNeo fork, and records the hardware model and verification basis for each claim.

| Project | Revision compared | Notes |
| --- | --- | --- |
| FinalBurn Neo | [`692bd92d526f`](https://github.com/finalburnneo/FBNeo/tree/692bd92d526f2e9ab82251ba155bcf7b293a6f03) (4 November 2026) | Rechecked against `c1063ee63a3d`. |
| Fightcade FBNeo | [`c95950140e24`](https://github.com/fightcadeorg/fightcade-fbneo/tree/c95950140e2424643a0bb589dc444f0defe03155) (22 June 2025) | Latest public commit. Display timing was also measured on the installed Fightcade emulator; see section 2. |

These are source comparisons alongside the hardware measurements named in each section. Player settings or client overlays can change behaviour in all three.

## 1. Unified CPS3 CPU, video, and sound hardware model (`0x20261229`)

fbneo-Infinite 1.2 upgrades `1.07b`'s CPU timing model (`0x20261017`) to a unified CPS3 hardware model (`0x20261229`) covering CPU bus timing, video DMA/CRTC/raster rules, and sound-chip rules, active by default for `sfiii3nr1`.

### CPU & bus timing (`src/cpu/sh2/cps3_timing.h`)
- **Dual crystal clocks:** Authentic factory **25.000 MHz** crystal (`419,467` clocks/frame) by default; `INFINITE_CPS3_CLOCK=24` selects **24.576 MHz** (`412,353` clocks/frame) for conservative clock verification.
- **Bus & pipeline rules:** SH7604 1-deep write buffer (`WB1`), HM514260CJ7 1 KB DRAM open-page row state (`H1`), `WCR = 0xAA57` two-cycle bus idle rule (`IW`), speculative fetch on taken `BF`/`BT` (`SF`), 2-state `JMP @Rm`, `LDS.L @Rm+,PR` -> `RTS` load-use stall, 32-bit uncached flash fetches (`U32`), first-read latencies across work RAM / colour RAM / sprite RAM (`FR`), and motherboard-domain fractional carries.
- **Scope:** Cache tracking remains timing-only (cache coherency/contents are unchanged from FBNeo).

### CPS3 video hardware (`src/burn/drv/cps3/cps3_board.h`, `cps3run.cpp`)
- **Scanline-paced Colour DMA & collisions:** Palette DMA copies at hardware scanline cadence (82 colours/active line, HSync pause), models wired-OR GFX SIMM bus collisions and the hardware run-on termination law when a start/length is written onto an active transfer, and enforces late busy-bit rise latency on status `040C000C` (bit 2 colour, bit 4 art).
- **Progressive art uploads:** Character-graphics uploads decode and land progressively over their measured transfer time rather than instantaneously at list start (`INFINITE_CPS3_ART_AT_ONCE=1` restores instant landing for diagnostics).
- **CRTC, blending, line budget & text rules:** Live M32 Rev01B CRTC beam readback, silicon-matched 6-bit colour blend and fade register polarity (`A8` low byte red / high byte green), hardware per-scanline sprite tile budget (`159 - nlay`, overridable via `INFINITE_CPS3_LINE_LIMIT`), C9 tilemap line-zoom, C14 SS text tile-0 rendering, and unmapped external bus-read detection.

### CPS3 sound chip (`src/burn/drv/cps3/cps3snd.cpp`)
- **CPU-time rendering (R1–R8):** Sound registers at `040E0000-03FF` advance voices up to the exact native sample due at the CPU's cycle within the frame; one-shot end clears the status key bit without clearing the written latch (`0 -> 1` write-edge re-keying); 24-bit sample address wrap and end comparison; linear interpolation across the 12-bit fraction; loop overshoot preservation.
- **Hardware mixing ceiling:** Symmetric board-internal brick-wall ceiling at `23,170` (`-3.02 dBFS`, overridable via `INFINITE_CPS3_SND_CEILING`).

### Hardware verification & switching it off
- Verified 100% against probe film captured from both Standard (`24.576 MHz`) and Custom (`25.000 MHz`) CPS3 boards.
- Neither [upstream FBNeo](https://github.com/finalburnneo/FBNeo/blob/692bd92d526f2e9ab82251ba155bcf7b293a6f03/src/burn/drv/cps3/cps3run.cpp#L2131) nor [Fightcade FBNeo](https://github.com/fightcadeorg/fightcade-fbneo/blob/c95950140e2424643a0bb589dc444f0defe03155/src/burn/drv/cps3/cps3run.cpp#L2077) implements these CPS3 CPU bus, video DMA/line-budget, or sound hardware models.
- Set `INFINITE_CPS3_TIMING=0` to revert `sfiii3nr1` to legacy standard timing. Save states tag their timing version (`0x20261229`), so states from `1.07b`, upstream FBNeo, or Fightcade are refused while board timing is active.

## 2. When the characters appear

**On the board.** 3rd Strike's VBlank handler starts the sprite-list transfer, then reads the controls. The list reacting to a press reaches the video hardware two VBlanks after the VBlank that read it. WydD's cabinet measurement ([inputlag.science](https://inputlag.science/engine/results/street-fighter-iii-3rd-strike-cps3)) shows the reaction in that transfer's frame without an extra display-delay frame.

**In the emulators.**

| | Sprite list drawn | Stage scroll drawn | Character graphics | First changed frame* |
| --- | --- | --- | --- | --- |
| fbneo-Infinite | the list the board will latch | predicted for that latch | that frame's queued uploads applied for draw, then undone | 1 (board) |
| [FBNeo](https://github.com/finalburnneo/FBNeo/blob/692bd92d526f2e9ab82251ba155bcf7b293a6f03/src/burn/drv/cps3/cps3run.cpp#L1855), default | buffered copy | buffered copy | current | 2 |
| FBNeo, **Less sprite lag** | live list | buffered copy (previous frame) | current, before queued uploads | 1 |
| Fightcade, installed, default | | | | 2 |
| Fightcade, installed, **1f sprite lag** | | | | 3 |

\* Emulator pixel buffer, counted in whole frames from the first frame carrying the press (P1 Weak Punch, Ken vs Alex). Frame 1 corresponds to the board's reaction frame.

## 3. Frame pacing, renderer & audio

- **Frame loop (`run.cpp`):** Uses `QueryPerformanceCounter` at the driver's exact refresh rate (`59.59949 Hz` for CPS3), presenting each finished frame immediately and pushing audio.
- **Direct3D 9Ex renderer (`vid_directx9.cpp`, `rc_chain.h`, `lola_chain.h`):**
  - Uses Direct3D 9Ex with classic Direct3D 9 fallback.
  - Exclusive fullscreen with VSync off uses `D3DPRESENT_INTERVAL_IMMEDIATE` instead of `D3DPRESENT_INTERVAL_DEFAULT`; **Enable VSync** controls both fullscreen and windowed modes.
  - Calls `SetMaximumFrameLatency(1)` on creation and across `ResetEx`.
  - Uses `Direct3D9Ex::CheckDeviceState` (replacing deprecated `TestCooperativeLevel`) to recover cleanly from `DEVICELOST`, `DEVICEHUNG`, `MODE_CHANGED`, and `DEVICEREMOVED`.
  - Adds Lola Retro (Studio Monitor, Consumer TV RGB, 1084S RGB default) and three Arcade RGB HardFX presets with cached state blocks.
- **Audio (`aud_interface.cpp`, `aud_dsound3.cpp`):** Defaults to XAudio2 with four buffered frames (upstream and Fightcade default to DirectSound with six). DirectSound push mode conceals single-frame glitches with the prior frame and refills silence on multi-frame stalls.
- **32-bit Large Address Aware (`makefile.mingw`):** x86 executable links with `-Wl,--large-address-aware`.

## 4. Netplay-integrator hooks (not active in standalone local play)

- **Peer clock balance (`INFINITE_RIFT_BALANCE`):** Smooths local/remote frame rift over a 90-frame ring after a 240-frame warmup (filtering uninitialized early ping/frame stats), holding slightly when ahead or running undrawn catch-up frames when behind (`INFINITE_RIFT_BALANCE=0` disables).
- **CPS3 character-RAM page snapshots (`infinite_page_snapshots.h`):** Shares unchanged 8 MiB character-RAM pages during rollback saves/restores and `sfiii3nr1` settled-image RunAhead when paired with an explicitly capable GGPO bridge (not included). Canonical state and replay bytes are unchanged.
- **Stall watchdog & `INFINITE_ENTRY_STATE` (`infinite_quark.cpp`):** Clean `WM_CLOSE` on permanent session stalls, and validated relative `INFINITE_ENTRY_STATE` (`modes\*.fs` or `savestates\*.fs`) for multi-mode shared-folder integrators.

No GGPO runtime or bridge DLL is included in fbneo-Infinite; standalone local play does not invoke these paths.

## What this page does not claim

- No physical input-to-picture or audible latency numbers (controller, USB, Windows, GPU queue, and display timings are not measured here).
- No percentage accuracy or speed score against FBNeo or Fightcade as a whole.
- Board timing, video/sound hardware rules, and zero-slip presentation apply to `sfiii3nr1`; other drivers keep FBNeo's standard behaviour.
