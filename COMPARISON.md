# How fbneo-Infinite compares

This page backs the summary in the [README](README.md). It compares fbneo-Infinite **1.2.1** with the public source of FinalBurn Neo and Fightcade's FBNeo fork, and records the hardware model and verification basis for each claim.

| Project | Revision compared | Notes |
| --- | --- | --- |
| FinalBurn Neo | [`692bd92d526f`](https://github.com/finalburnneo/FBNeo/tree/692bd92d526f2e9ab82251ba155bcf7b293a6f03) (4 November 2026) | Rechecked against `c1063ee63a3d`. |
| Fightcade FBNeo | [`c95950140e24`](https://github.com/fightcadeorg/fightcade-fbneo/tree/c95950140e2424643a0bb589dc444f0defe03155) (22 June 2025) | Latest public commit. Display timing was also measured on the installed Fightcade emulator; see section 2. |

These are source comparisons alongside the hardware measurements named in each section. Player settings or client overlays can change behaviour in all three.

## 1. Unified CPS3 CPU, video, and sound hardware model (`0x20261230`)

fbneo-Infinite 1.2.1 upgrades `1.2`'s unified CPS3 hardware model (`0x20261229`) to silicon-parity version `0x20261230` covering CPU bus timing, video DMA/CRTC/raster rules, bus readbacks, and sound-chip rules, active by default for `sfiii3nr1` (and for any CPS3 driver when `INFINITE_CPS3_BOARD_ALL=1`).

### CPU & bus timing (`src/cpu/sh2/cps3_timing.h`, `sh2.cpp`)
- **Dual crystal clocks:** Authentic factory **25.000 MHz** crystal (`419,467` clocks/frame) by default; `INFINITE_CPS3_CLOCK=24` selects **24.576 MHz** (`412,353` clocks/frame) for conservative clock verification.
- **Bus & pipeline rules:** Strictly 1-in-flight SH7604 write buffer (`WB1`), `+3`-cycle delayed `CCR CP=1` purge when `CE=1` (`H4`), `TAS.B` cache bypass (SH7604 s8.5.3), HM514260CJ7 1 KB DRAM open-page row state (`H1`), `WCR = 0xAA57` two-cycle bus idle rule (`IW`), speculative fetch on taken `BF`/`BT` (`SF`), 2-state `JMP @Rm`, `LDS.L @Rm+,PR` -> `RTS` load-use stall, 32-bit uncached flash fetches (`U32`), measured peripheral latencies (`SSU REG` `7/9`, `GFX WIN RD` `5*words`), first-read latencies across work RAM / colour RAM / sprite RAM (`FR`), and motherboard-domain fractional carries.
- **Scope:** Cache tracking remains timing-only (stale cache payload lines are not emulated); SH-2 DMAC and 93C46 EEPROM bit-level timing are not modelled.

### CPS3 video & bus hardware (`src/burn/drv/cps3/cps3_board.h`, `cps3run.cpp`)
- **Deterministic scanline-paced Colour DMA & collisions:** Palette DMA copies at hardware scanline cadence (82 colours/active line, 270-MCLK HSync pause, deterministic release wall `BV_MCLK_HOLD_PHI = 2659`), models wired-OR GFX SIMM bus collisions and the hardware run-on termination law when a start/length is written onto an active transfer, and enforces late busy-bit rise latency on status `040C000C` (bit 2 colour, bit 4 art).
- **1,024-entry Sprite-List DMA & progressive art uploads:** Models `0x040C0082` Sprite-List DMA (`34.5 MCLK/entry`, `1,024`-entry cap, `BUSY_SPR` bit 0, `/RDY` Sprite-RAM read stalls) and progressive character-graphics decoding with `+32%` compressed `cmd 3` duration weighting (`INFINITE_CPS3_ART_AT_ONCE=1` restores instant landing for diagnostics).
- **CRTC, bus readbacks, blending, line budget & text rules:** Live `M32' Rev01B` CRTC beam readback across 8/16/32-bit widths with true `DL-2729` 384-px and 496-px pixel clocks, `SSU` (`0xFF00`) and `DL-2829` CCU (`07FF0000..48`, `05150000`) readbacks, silicon-matched 6-bit/8-bit colour blend and fade register polarity (`A8` low byte red / high byte green), hardware per-scanline sprite tile budget (`159 - nlay`, overridable via `INFINITE_CPS3_LINE_LIMIT`), C9 tilemap line-zoom, C14 SS text tile-0 rendering, and unmapped external bus-read detection.

### CPS3 sound chip (`src/burn/drv/cps3/cps3snd.cpp`)
- **CPU-time rendering (R1–R8):** Sound registers at `040E0000-03FF` advance voices up to the exact native sample due at the CPU's cycle within the frame; one-shot end clears the status key bit without clearing the written latch (`0 -> 1` write-edge re-keying); 24-bit sample address wrap and end compare; linear interpolation across the 12-bit fraction; loop overshoot preservation.
- **Serial audio switch & hardware mixing ceiling:** Models `0x05000C02` 3-wire serial audio switch (`TDA1306T` `-53.6 dB` mute and `50/15 us` de-emphasis IIR) and the symmetric board-internal brick-wall ceiling at `23,170` (`-3.02 dBFS`, overridable via `INFINITE_CPS3_SND_CEILING`).

### Hardware verification & switching it off
- Verified against captures from four physical CPS3 boards across Standard (`24.576 MHz`) and Custom (`25.000 MHz`) crystals.
- Neither [upstream FBNeo](https://github.com/finalburnneo/FBNeo/blob/692bd92d526f2e9ab82251ba155bcf7b293a6f03/src/burn/drv/cps3/cps3run.cpp#L2131) nor [Fightcade FBNeo](https://github.com/fightcadeorg/fightcade-fbneo/blob/c95950140e2424643a0bb589dc444f0defe03155/src/burn/drv/cps3/cps3run.cpp#L2077) implements these CPS3 CPU bus, video DMA/line-budget, or sound hardware models.
- Set `INFINITE_CPS3_TIMING=0` to revert `sfiii3nr1` to legacy standard timing, or `INFINITE_CPS3_BOARD_ALL=1` to run any CPS3 driver or test ROM on the `0x20261230` board model. Save states tag their timing version (`0x20261230`), so states from `1.2`, `1.07b`, upstream FBNeo, or Fightcade are refused while board timing is active.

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
- Board timing, video/sound hardware rules, and zero-slip presentation apply to `sfiii3nr1` by default; `INFINITE_CPS3_BOARD_ALL=1` applies the board model (with clean board-latched presentation) to any CPS3 driver or test ROM. Other non-CPS3 drivers keep FBNeo's standard behaviour.
