# fbneo-Infinite 1.2.1

Standalone Windows silicon-parity update to fbneo-Infinite (`timing 0x20261230`), retaining stock ROM definitions (`sfiii3nr1.zip` + `sfiii3.zip`, plus optional multi-driver / test-ROM board mode via `INFINITE_CPS3_BOARD_ALL=1`).

## What's new since 1.2 (`0x20261229`)

### SH7604 CPU & Bus Silicon Parity (`cps3_timing.h`, `sh2.cpp`)
- **Strict 1-in-flight write buffer (`WB1`):** Fixes `1.2`'s accidental 2-in-flight write queue (`wb_free_until`) to match real SH7604 1-deep external write serialization with 1-clock BSC handoff. Restores 25 MHz idle-pass cadence from `-2.13%` (`824.85` clk) to `+0.07%` (`843.43` vs `842.80` clk on a physical `CAPCOM 95682A-2` PCB) and restores December `fp05` 17-scene live gameplay accuracy from `-0.484%` to `+0.134%` (17/17 within `+-0.28%`, median TVD `0.0070`).
- **Delayed `CCR CP=1` purge when `CE=1` (`H4`):** Models real SH7604 silicon's `+3`-cycle delayed cache purge when `CP=1` is written with `CE=1` (`CCR = 0x11`). Restores `+85` cache-cold tests on the October `CPU_P2` 185-loop suite (`143/185` warm and `146/185` cold within `1%`; `fetch_4096_m9` `-0.03%`).
- **`TAS.B` cache bypass:** Enforces SH7604 manual s8.5.3 cache bypass on `TAS.B @Rn` even through cached `0xxxxxxx` addresses.
- **Measured peripheral latencies & CBR refresh carry:** Calibrates uncached Work-RAM CBR refresh carry (`+1/20` clk/word), `SSU REG` latency (`7` wr / `9` rd), and `GFX WIN RD` (`5 * words` = `11` clk/long vs `10.99` clk/long on PCB).

### CPS3 Video, Bus & Audio Hardware (`cps3_board.h`, `cps3run.cpp`, `cps3snd.cpp`)
- **Deterministic scanline-wall Colour DMA (`BV_MCLK_HOLD_PHI = 2659`):** Replaces `1.2`'s hash coin-flip release phase with a deterministic 2,730-MCLK scanline-wall release inside 384-px HSync `[2478..2730)`, matching 6/6 waited `p_dur` transfer sizes within `+-1..2` FRT ticks and passing `33/36` tour scenes on December `fp05`.
- **True `DL-2729` pixel clocks (`BvCrtcPins`):** Models exact 384-px (`546 px x 5 MCLK`, `8.590909 MHz`) and 496-px (`682.5 px x 4 MCLK`, `10.738636 MHz`) HBP/Active/HFP/HSync windows.
- **1,024-entry Sprite-List DMA (`0x040C0082`):** Models `9 -> 8` latch duration (`34.5 MCLK/entry`), hard `1,024`-entry cap, empty terminator-only list (`0` clk), `BUSY_SPR` bit 0, no IRQ10, re-trigger ignore while busy, and `/RDY` CPU Sprite-RAM read stalls.
- **Compressed `cmd 3` Character DMA weighting:** Applies `+32%` packed-8 transfer duration weighting (`artDurBytes`).
- **Bus & ASIC readbacks:** Handles 8/16/32-bit reads of `M32' Rev01B` PPU registers (`0x040C0000..00BF`), `SSU` text registers (`0x05050000..007F` -> `0xFF00`), and non-hanging `DL-2829` CCU readbacks (`07FF0000..48`, `05150000 = FFFFFFFF`).
- **3-wire serial audio switch (`0x05000C02`):** Models `SDATA`/`SCLK`/`LATCH` shift register (`default 0xE8`) driving `TDA1306T` `-53.6 dB` mute (`bit 6 = 0`) and fixed-point `50/15 us` de-emphasis IIR (`bit 4 = 1`).
- **Multi-driver & test-ROM support:** `INFINITE_CPS3_BOARD_ALL=1` activates the unified `0x20261230` CPS3 hardware model on any CPS3 driver (`sfiii2n`, `sfiii3n`, `sfiii3`, `redearth`, `jojo`, `jojoba`, or standalone test ROMs). Loading a non-3rd-Strike ROM in `sfiii3nr1` automatically falls back to clean board-latched presentation (disabling 3rd-Strike-specific RAM predictors).

## Downloads

- `fbneo-Infinite-1.2.1-windows-x64.zip` and `fbneo-Infinite-1.2.1-windows-x86.zip`: standalone emulator, HardFX shaders, documentation, and licences.
- `fbneo-Infinite-1.2.1-source.zip`: matching complete source tree (also in this repository).
- `SHA256SUMS.txt`: SHA-256 checksums for all three archives.

No ROMs, BIOS images, game modifications, saved states, GGPO libraries, or Infinite client files are included.

## Save-State Compatibility Notice

Save states from fbneo-Infinite `1.2`, `1.07b`, upstream FBNeo, or Fightcade will not load under `1.2.1`'s board model (`0x20261230`). Save states created in fbneo-Infinite `1.2.1` load identically across x86 and x64.

## Verified

Tested locally on Windows (x86 and x64) against four physical CPS3 hardware datasets and stock `sfiii3nr1` + `sfiii3` + `jojobanr1`:

- **October `CPU_P2` 185-loop suite (`25 MHz`):** Warm `143/185 <= 1%` (`173/185 <= 2%`, med `0.47%`), Cold `146/185 <= 1%` (`170/185 <= 2%`, med `0.34%`).
- **December `fp05` 97,000-frame tour (`24.576 MHz`):** `33/36` scenes PASS, `17/17` zero-late live scenes within `+-0.28%` (mean `+0.134%`, med `+0.175%`, med TVD `0.0070`), `p_dur` `6/6` waited sizes within `+-1..2` ticks, `c_dur` `4/4` SPREAD.
- **Cross-lab `CAPCOM 95682A-2` (`25 MHz`):** `idle_pass = 843.43` clk vs PCB `842.80` clk (`+0.07%`).
- **Stock runtime & cross-arch parity:** Cold boot (`25 MHz`, `24.576 MHz`, legacy timing, and `INFINITE_CPS3_BOARD_ALL=1` on `jojobanr1`), save/reload continuation exactness, bit-exact `x86 == x64` parity, PE `LAA=True` + Windows system DLL imports only, `tools/verify_source.py`, packaging integrity, and Windows Defender scan (`0` threats).

## Scope & Limitations

- Cache tags are timing-only (stale cache payload lines are not emulated).
- SH-2 on-chip DMAC and `93C46` EEPROM bit-level timing are not modelled.
- Analog DAC output stages beyond the `TDA1306T` serial mute/de-emphasis switch and `-3.02 dBFS` digital ceiling are not modelled.

See [VERIFICATION.json](VERIFICATION.json) for exact executable hashes and results.
