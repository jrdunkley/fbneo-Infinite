# fbneo-Infinite

**Street Fighter III: 3rd Strike, timed, drawn, and sounded like real CPS3.**

fbneo-Infinite is the standalone emulator from Super Street Fighter 3 (Infinite), released on its own as a FinalBurn Neo fork for Windows. It runs 3rd Strike on a unified CPS3 hardware model—CPU bus timing, video DMA/CRTC/raster rules, and sound-chip rules—verified against real hardware film from both Standard (`24.576 MHz`) and Custom (`25.000 MHz`) CPS3 boards, while placing characters on screen in the board's frame with stage scroll and graphics in step. Every other FBNeo game is still here and runs as before.

Release **1.2.1**: silicon-parity update to the unified CPS3 hardware model (timing version `0x20261230`), verified across four independent physical CPS3 boards (Standard `24.576 MHz` and Custom `25.000 MHz`), with stock ROM definitions and optional multi-driver / test-ROM board mode (`INFINITE_CPS3_BOARD_ALL=1`). Windows x64 and x86 (Large Address Aware). Bring your own ROMs.

## What's different

### Unified CPS3 hardware accuracy (`0x20261230`)

A real CPS3 board does not execute instructions against instant memory, copy palettes instantaneously, or mix sound at full-scale 16-bit digital headroom. fbneo-Infinite models the real board across CPU, video, and sound by default for `sfiii3nr1` (and for any CPS3 driver when `INFINITE_CPS3_BOARD_ALL=1`), calibrated and verified against real hardware captures from both Standard (`24.576 MHz`) and Custom (`25.000 MHz`) CPS3 boards:

- **Dual-clock CPU & bus model (`cps3_timing.h`, `sh2.cpp`):** Runs at the authentic factory **25.000 MHz** crystal default (`419,467` clocks/frame), with `INFINITE_CPS3_CLOCK=24` for **24.576 MHz** (`412,353` clocks/frame) and `INFINITE_CPS3_TIMING=0` to revert to standard FBNeo timing. Models the strictly 1-in-flight SH7604 write buffer (`WB1`), `+3`-cycle delayed `CCR` cache purge when `CE=1`, `TAS.B` cache bypass, HM514260CJ7 1 KB DRAM open-page row hits/misses, `WCR = 0xAA57` bus idle cycles, speculative taken-branch fetches, `JMP @Rm` and `LDS.L @Rm+,PR` interlocks, 32-bit uncached flash fetches, and measured peripheral/memory latencies (including `SSU REG` and `GFX WIN RD`).
- **Board-faithful CPS3 video & bus hardware (`cps3_board.h`, `cps3run.cpp`):** Deterministic scanline-paced Colour DMA (`BV_MCLK_HOLD_PHI = 2659`) with wired-OR GFX SIMM collision and run-on rules, 1,024-entry Sprite-List DMA (`0x040C0082`) with `/RDY` Sprite-RAM read stalls, progressive character-graphics art upload landing with compressed `cmd 3` duration weighting (`+32%`) and busy-bit rise latency, live `M32' Rev01B` CRTC beam readback across 8/16/32-bit widths with true `DL-2729` 384-px and 496-px pixel clocks, `SSU` (`0xFF00`) and `DL-2829` CCU (`07FF0000..48`, `05150000`) readbacks, silicon-accurate 6-bit/8-bit colour blend and fade register polarity (register `A8` low byte red / high byte green), per-scanline hardware sprite tile budget (`159 - nlay`), C9 tilemap line-zoom, C14 SS text tile-0 rendering, and unmapped bus-read detection.
- **Board-faithful CPS3 sound hardware (`cps3snd.cpp`):** CPU-time sample stepping with hardware one-shot voice end clearing, `0 -> 1` write-edge re-keying, 24-bit sample address wrap and end comparison, linear interpolation, loop overshoot preservation, the `0x05000C02` 3-wire serial audio switch (`TDA1306T` `-53.6 dB` mute and `50/15 us` de-emphasis IIR), and the board's symmetric `-3.02 dBFS` (`23,170`) mixing ceiling (`INFINITE_CPS3_SND_CEILING` override available).

Full hardware measurements and board-probe methodology are published in [*Empirical Hardware Characterization of the CPS3*](https://doi.org/10.5281/zenodo.25767757).

### Characters appear one frame sooner, and nothing slips out of step

On the arcade board, the characters in each frame are the ones the game sent to the video hardware at the start of that frame. FBNeo shows them one frame later by default, and so does Fightcade as installed.

FBNeo's **Less sprite lag** option removes that frame, but draws the newer characters over the previous frame's stage scroll before queued graphics have loaded. fbneo-Infinite prepares the stage scroll and graphics that the board will latch for that frame—applying queued uploads for the draw and restoring machine state afterwards—so you get the board's frame with characters and stage in step.

This is always on for `sfiii3nr1`. There is nothing to set.

### Renderer, audio, stability & netplay-integrator improvements

- **Direct3D 9Ex presentation & recovery:** Uses `Direct3D9Ex` in the DirectX9 Alt blitter (falling back to classic Direct3D 9 where needed), caps GPU queue depth via `SetMaximumFrameLatency(1)` across resets, uses `CheckDeviceState` for clean `DEVICELOST` / `DEVICEHUNG` / `MODE_CHANGED` / `DEVICEREMOVED` recovery, and caches HardFX shader state blocks (`lola_chain.h`, `rc_chain.h`).
- **Fullscreen VSync-off immediate present:** Exclusive fullscreen with VSync off now uses `D3DPRESENT_INTERVAL_IMMEDIATE` instead of waiting for vertical blank. **Enable VSync** in the Video menu now applies to both fullscreen and windowed modes.
- **Audio buffer & stall handling:** XAudio2 holding four frames of audio is the default (DirectSound remains selectable). DirectSound push mode conceals a single-frame glitch with prior audio and refills silence on multi-frame stalls rather than looping a 60 Hz buzz.
- **Large Address Aware (LAA) on x86:** The 32-bit Windows executable links with `-Wl,--large-address-aware` for extra virtual-memory headroom in long sessions.
- **CRT looks included:** Three Lola Retro presets (Lola 1084S RGB default, Consumer TV RGB, Studio Monitor) and three Arcade RGB strengths in the DirectX9 Alt **HardFX algorithm** menu, with all shader files and notices bundled.
- **For netplay integrators:**
  - **Peer clock balance (`INFINITE_RIFT_BALANCE`):** Levels the two peers' frame clocks during netplay (waiting slightly when ahead, catching up undrawn when behind) with a 4-second warmup and outlier filter (`INFINITE_RIFT_BALANCE=0` disables).
  - **RunAhead page-store snapshots (`infinite_page_snapshots.h`):** Shares unchanged 8 MiB CPS3 character-RAM pages for rollback saves/loads and `sfiii3nr1` settled-image RunAhead when paired with a compatible GGPO bridge (not included).
  - **Peer disconnect/stall watchdog** posting a clean `WM_CLOSE` when a session stalls permanently.
  - **Optional relative `INFINITE_ENTRY_STATE`:** Allows shared-folder integrators to supply a validated relative entry savestate under `modes\` or `savestates\` (`*.fs`) without duplicating emulator binaries or ROM folders.

## Compared with FBNeo and Fightcade

| | fbneo-Infinite 1.2.1 | FBNeo (upstream) | Fightcade FBNeo |
| --- | --- | --- | --- |
| **3rd Strike CPU timing** | Unified hardware model (`0x20261230`): 25.000 MHz default, 24.576 MHz option, strict SH7604 WB1 + delayed CCR purge + `TAS.B` bypass + DRAM open-page + bus wait states | Standard SH-2 timing | Standard SH-2 timing |
| **CPS3 video & sound hardware** | Deterministic scanline Colour DMA, 1,024-entry Sprite-List DMA, live `DL-2729`/`M32'` CRTC beam, `DL-2829` CCU/`SSU` readbacks, 6/8-bit blend, sprite tile budget (`159 - nlay`), C9/C14 rules, CPU-time sound + `0x05000C02` switch & `-3.02 dBFS` ceiling | Idealized instant DMA & unconstrained line/mix limits | Idealized instant DMA & unconstrained line/mix limits |
| **Characters on screen** | Same frame as the board, stage and graphics in step | One frame later by default (**Less sprite lag** removes it with scroll/tile slip) | One frame later, as installed |
| **Default audio** | XAudio2, four frames (DirectSound stall silence refill) | DirectSound, six frames | DirectSound, six frames |
| **Direct3D 9 renderer** | 9Ex (`CheckDeviceState` recovery, `MaxFrameLatency(1)`, fullscreen VSync-off immediate), classic fallback | Classic | 9Ex, with legacy option |
| **CRT looks** | Lola Retro & Arcade RGB added (Lola 1084S RGB default), cached state blocks | FBNeo's HardFX set | FBNeo's HardFX set |
| **32-bit LAA** | Enabled (`-Wl,--large-address-aware`) | Off by default | Off by default |

Compared against public source snapshots of FinalBurn Neo (`692bd92d`, rechecked `c1063ee6`) and Fightcade FBNeo (`c9595014`). Lua scripting, save states, run-ahead, and the rest of FBNeo's features are shared by all three. Source links and measurement details are in [COMPARISON.md](COMPARISON.md).

## Getting started

1. Download the Windows ZIP from [Releases](https://github.com/jrdunkley/fbneo-Infinite/releases): **x64** for 64-bit Windows, **x86** for 32-bit. Extract it to a writable folder and keep the `support` folder next to `fbneo-Infinite.exe`.
2. Have your own 3rd Strike ROMs ready: **sfiii3nr1.zip** (Japan 990512, NO CD) and its parent **sfiii3.zip**. No ROMs or BIOS files are included.
3. Run `fbneo-Infinite.exe`. On first launch, FBNeo displays its licence notice: press **OK**, tick **I understand**, then press **OK** again. It then builds its game list once (about a minute).
4. Choose **Video -> Select blitter -> DirectX9 Alt** for Direct3D 9Ex presentation and CRT looks (Lola 1084S RGB turns on with it).
5. Choose **Misc -> Configure ROM paths...** and add your ROM folder.
6. Choose **Game -> Load game...** (`F6`) and pick *Street Fighter III 3rd Strike: Fight for the Future (Japan 990512, NO CD)*.

To launch straight into 3rd Strike in a window from a shortcut or terminal:

```powershell
.\fbneo-Infinite.exe sfiii3nr1 -w
```

Without `-w`, a game named on the command line starts fullscreen.

If Windows reports a missing `d3dx9` or `XAudio2` DLL, install Microsoft's [DirectX End-User Runtime (June 2010)](https://www.microsoft.com/en-us/download/details.aspx?id=8109).

## Good to know

- **Local play only.** There is no lobby, matchmaking, or GGPO library included here; online play belongs to the Infinite client. FBNeo's legacy GGPO interface stays in the source for integrators.
- **Save states.** Because 1.2.1 updates the CPS3 hardware model to timing version `0x20261230`, save states from `1.2`, `1.07b`, other FBNeo builds, or Fightcade will not load with board timing on. States created in fbneo-Infinite 1.2.1 work identically across both x86 and x64.
- **Clock, driver & timing switches:**
  - Default: authentic factory **25.000 MHz** CPS3 board timing (`0x20261230`) on `sfiii3nr1` (automatic clean board-latched presentation fallback if a non-3rd-Strike homebrew or test ROM is loaded in `sfiii3nr1`).
  - `INFINITE_CPS3_BOARD_ALL=1`: activates the full `0x20261230` CPS3 hardware model on **any** CPS3 driver (`sfiii2n`, `sfiii3n`, `sfiii3`, `redearth`, `jojo`, `jojoba`, or standalone test ROMs).
  - `INFINITE_CPS3_CLOCK=24`: **24.576 MHz** CPS3 board timing.
  - `INFINITE_CPS3_TIMING=0`: legacy standard FBNeo timing.
- **Model boundaries:** Cache tags are timing-only (stale cache payload lines are not emulated); SH-2 DMAC and 93C46 EEPROM bit-level timing are not modelled.

## Building from source

Everything needed is in this repository. The build uses Python, Perl, and the w64devkit GCC toolchain, and downloads nothing:

```powershell
python build.py --arch both
```

[BUILDING.md](BUILDING.md) has full instructions. The SDL, macOS, and other port files inherited from FBNeo are kept for porting work; only the Windows build is tested.

## Credits

- **DJDubJeezy**, **XeD**, and **Maruchan**: physical CPS3 hardware captures, cartridge swaps, cabinet testing, and board filming on real CPS3 motherboards that anchor the timing, video, and sound models.
- **Coin-Op Collection** ([github.com/Coin-OpCollection](https://github.com/Coin-OpCollection)): published `CAPCOM 95682A-2` PCB Test ROM `0.0.3` results used as independent cross-lab silicon checks (CRTC pixel clocks, Sprite-List DMA, `DL-2829` CCU / `SSU` readbacks, `0x05000C02` serial audio switch, and 25 MHz gameplay timing).
- **WydD**, whose published CPS3 input-lag measurements are the reference for when the board displays each frame.
- The **FinalBurn Neo** team, and the Final Burn and MAME developers whose work FBNeo carries.
- **Fightcade**, whose FBNeo fork this emulator grew from.
- **Lola Retro** shaders by zoran123456, and the authors of the Arcade RGB, RetroCrisis, and Guest shader material credited in `support/shaders`.

## Licence

fbneo-Infinite is an independent fork. It is not an official FinalBurn Neo or Fightcade release. The source is available under the inherited [FBNeo licence](src/license.txt): no commercial use, no donations, and modified versions you distribute must publish their source. Individual components keep their own licences; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
