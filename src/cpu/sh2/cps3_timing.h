/* CPS3 P1/P2 timing candidate, 2026-10-15. Local research modifications.
 * Evidence: board_probe_20261011/RESULTS_return2.txt; the CRC-pinned P2 return;
 * cps3_p2_emulator_20261015/test_p2_core.py runs all 185 exact CPU tests.
 * TIMING SHADOW only: cache payload/coherency is deliberately unchanged.
 * Effective refill constraints remain 20/36/112 clocks. P2 adds shared MAC
 * issue interlocks, separate issue/result deadlines and RAM write/read handoff.
 * The long-product 5/6-clock fetch phase and 3-clock RAM handoff are bounded
 * candidate constraints, not a uniquely identified physical pipeline/BSC.
 * Remaining copy, peripheral phase and RAM-spacing errors stay explicit.
 * No new DMA duration, display latch or ambiguous RAM-fetch behavior is inferred.
 * Every evolving deadline/valid flag is pointer-free and serialized below.
 * 0x20261016: FRT compare-match A clear period OCRA + 1 (manual Figure 11.7, sh2.cpp
 * BoardTimerDistances) and no periodic IRQ10 (cps3run.cpp; board review s2.4/s3.2).
 * 0x20261017: the frame's carried overshoot no longer advances the CPU clock a second time
 * (Sh2CarryCycles): the FRT-visible frame is the driver's 419,466 clocks, not 419,466 plus
 * the mean overshoot (P2 vblank_free_running measured 52,436.9 ticks before, 52,433.24 after).
 * 0x20261217 (road 12-17, lane C's rules, applied by lane E; our notes):
 *  W  CLOSED: a 32-bit store to work RAM holds the bus 8.5 clocks, not 8. Kept exact as whole clocks: the half is
 *     carried from one long RAM store to the next in reserved[1] (saved with this state, so a load or runahead keeps
 *     the phase): stores alternate +0, +1. It spaces the next store and the drain only; a read after the store keeps
 *     its handoff (the nominal end + 3). October: ten write tests from 2.0-5.4 % fast to within 0.65 %.
 *  FH PARTIAL: a program-flash read (06000000 up) that comes while a store's handoff still runs costs one clock more,
 *     after the handoff wait and the drain, before the service. Measured (October wr_rd_flash, 0.82 clock a pair) for
 *     the uncached long read only; applied to line fills (instruction and data misses) by extrapolation, which lane
 *     C's second-probe kernel "a store then a flash line fill" measures.
 *  The version changed with them: states and replays of the earlier rules are refused (same layout, other timing).
 * 0x20261224 (T-1186): the clocks are 0x20261217's. The state gained the sound chip's written key word (cps3snd.cpp R3),
 *  which a state of 0x20261217 lacks, and the chip starts voices by it: such a state would load with another moment's
 *  word, and two peers of the two rules would part. This version is what a state file, a replay and a netplay state are
 *  checked by before anything is written, and sfiii3nr1 alone carries it (the other CPS3 games' states stay as they are).
 * 0x20261225 (T-1192): five SH7604 behaviours taken from the hardware manual (sh7604.pdf) and the board's own bus set-up
 *  (BCR1 0020, BCR2 00E8, WCR AA57, MCR 0000), no fitted constant; our notes (README, evidence):
 *  IW   WCR AA57 gives every area two idle cycles after an external read before a read of ANOTHER area or any write
 *       (s7.2.3, s7.9). Bus cycles already empty count against the two. Between the read and the next access the
 *       pipeline leaves: after a cached instruction line fill, ID + EX before the instruction's own MA read (empty =
 *       gap + 2) and one more before its write reaches the bus (Fig 8.5: empty = gap + 3), so neither waits; after a
 *       data read (or any read with the cache off) a read of another area has empty = gap - 1 and a write empty = gap.
 *  SF   a TAKEN BF / BT (three states, no delay slot) has already asked for the next longword when it resolves: at
 *       offset +14 of a cache line the fetch of pc + 2, at +12 of pc + 4, the first word of the next line: touched when
 *       cached, filled (20 clocks, a way evicted) when not. With the cache off: one read of the next longword. Delayed
 *       branches ask for nothing beyond their slot (October: p1_12_fetch8k).
 *  JMP  JMP @Rm takes two states like every delayed branch (p. 55); sh2.cpp charged one.
 *  PR   LDS.L @Rm+,PR then RTS at once: the one-cycle load-use wait, as for a register.
 *  U32  an instruction fetch that goes to the bus (cache off, or outside the cached partition) reads the 32-bit flash
 *       once for both halfwords of a longword.
 *  New state, all in the struct (saved, rolled back and paged with it): last_read_end, last_unc_fetch_lw, reserved[0].
 *  States, replays and peers of 0x20261224 are refused by the existing checks.
 * 0x20261226 (T-1204): the CPU's clocks are 0x20261225's. The video and sound side follow the films of 12-24 (probe 2b on two
 *  cartridges): where a colour transfer that is written onto ends, the busy bits' late rise (cps3_board.h, its state one word
 *  longer) and the sound chip's end compare, loop and line between samples (cps3snd.cpp). A game that polls right behind a
 *  start may take another path, so states, replays and peers of 0x20261225 are refused.
 * 0x20261227 (T-1427):
 *  FR   the FIRST of a row of uncached data reads (no read ended less than three clocks before it) waits longer at three
 *       memories; none at the program flash, the BIOS and the video registers (October's rows of eight: exact without it).
 *         work RAM 1 clock, on an idle bus only: October's 12 tests of spaced reads (read_*_g2, _g8) were 5.6-11.8 % short, one
 *           clock a read. Behind a store none: October's wr_rd_* are exact with the handoff alone.
 *         colour RAM 1, on an idle bus only: probe 2b's graphics check, 33.6 million such reads, 1.39 clocks a read more
 *           (Standard cartridge). Behind a store: not measured, so none.
 *         sprite RAM 3, behind a store as well: m_spr stores to work RAM before every sprite read and is 3.1-3.9 clocks a
 *           read short on the Standard cartridge (four runs); on an idle bus October's row p1_36 is 2.1 clocks a row short.
 *       Whole clocks, not above the Standard cartridge's own figure (but sprite RAM on an idle bus: 0.9 a row above it); what
 *       the memories wait for is not measured.
 *  and in cps3_board.h the length of a colour transfer (BvDur, BvHold) and the art upload's late busy bit (BvArtRise); its
 *  state is two words longer.
 *  States, replays and peers of 0x20261226 are refused by the existing checks.
 * 0x20261230: silicon-parity update: strictly 1-in-flight write buffer (WB1), +3-cycle delayed CCR CP=1 purge when CE=1,
 *  TAS.B cache bypass (SH7604 s8.5.3), deterministic scanline-wall palette DMA release (BV_MCLK_HOLD_PHI = 2659),
 *  DL-2729 384/496-px CRTC timing, 1,024-entry Sprite-List DMA with /RDY Sprite-RAM stall, compressed cmd 3 art DMA
 *  (+32%), SSU/GFX-window bus latencies (SSU 7/9, GFX window 5*words = 11 clk/long), SSU 0xFF00 and DL-2829 CCU readbacks,
 *  and 0x05000C02 3-wire serial audio switch (TDA1306T mute and 50/15 us de-emphasis).
 */
#ifndef CPS3_TIMING_H
#define CPS3_TIMING_H
#if defined(__SSE2__)
#include <emmintrin.h>
#endif
#define CPS3_TIMING_VERSION 0x20261230u
struct Cps3Timing {
    UINT32 version;
    UINT32 tag[64][4];
    UINT8 valid[64], lru[64];
    // A deadline may wrap to zero: read_pending is the validity bit.
    UINT32 read_ready_until;
    // Multiply issue occupancy and result availability are distinct.
    UINT32 write_until, multiply_until, multiply_result_until;
    INT32 read_pending;
    INT32 write_pending, multiply_pending, previous_memory, previous_load;
    UINT8 temp;
    UINT8 reserved[3];      // [1]: rule W_ALL quarter-clock carry (0..3); [2] unused (0)
                            // [0]: bits 0-1 the area (CS0..CS3) of the last external read, bit 2 the bus's last
                            //      access was a read whose idle cycles may still count, bit 3 that read was an
                            //      instruction fetch, bit 4 the instruction before this one was LDS.L @Rm+,PR
    UINT32 last_read_end;       // the CPU clock at which that read ended; 0 whenever bit 2 is clear
    UINT32 last_unc_fetch_lw;   // the longword the last bus instruction fetch read (ffffffff: none)
    // 0x20261229 (T-1455) / 0x20261230 (T-1473): SH7604 1-in-flight write buffer (WB1), HM514260CJ7 1KB DRAM open row (H1),
    // motherboard-domain fractional carries (B20 PAL read, SSRAM write, CBR uncached RAM read), crystal flag, H4 delayed purge.
    UINT32 wb_free_until;
    INT32  ram_open_row;
    UINT8  pal_rd_frac;         // B20 spaced CRAM read: +7/12 @ 24.576 MHz, +9/12 @ 25.000 MHz (~16.7 MCLK)
    UINT8  ssram_wr_frac;       // SSRAM write (30.35 MCLK): 17 + 9/24 @ 24.576 MHz, 17 + 16/24 @ 25.000 MHz
    UINT8  ram_rd_frac;         // HM514260CJ7 CBR refresh duty (+1/20 clk/word on uncached CS1 reads)
    UINT8  clock_24;            // 0 = 25.000 MHz authentic factory cabinet; 1 = 24.576 MHz repro/safety test
    UINT8  purge_pending;       // H4 (T-1473): delayed CP=1 purge when CE=1 (sh7604.pdf s8.4.6)
    UINT8  pad_h12c[3];
    UINT32 purge_until;
};
enum { BT_CS_MASK = 0x03, BT_LAST_RD = 0x04, BT_LAST_IF = 0x08, BT_BUS_MASK = 0x0f, BT_LDSMPR = 0x10 };
static Cps3Timing boardTiming;
static bool boardExecuting = false;
static bool boardException = false;
static bool boardTasBypass = false;

/* (12-17, lane E) where the clocks go: host-side diagnostic counters (Sh2SetBoardProfile), never emulated state; off
 * (NULL) they cost one test of a pointer a charge and change nothing. */
enum { BP_IFMA, BP_LOADUSE, BP_IMISS, BP_IUNC, BP_DMISS, BP_DUNC, BP_WDRAIN, BP_RREADY, BP_MUL, BP_PERIPH, BP_PURGE,
       BP_RAM16, BP_SPARE };   // BP_SPARE: rule FH's clocks (12-17); rule W shows in BP_WDRAIN / BP_RREADY
enum { BR_BIOS, BR_RAM, BR_SPR, BR_PAL, BR_VREG, BR_IO04, BR_CRAM, BR_GFX, BR_IO05, BR_TEXT, BR_SSREG, BR_PROG,
       BR_ONCHIP };
static Sh2BoardProfile *bpProf = NULL;
static void (*bpWrite)(UINT32, INT32) = NULL;
static unsigned bpWReg = 0;                 // region of the write held in the bus buffer (host only)
static unsigned BoardRegion(UINT32 a) {
    const UINT32 p = a & 0x1fffffff;
    if ((a >> 29) >= 6) return BR_ONCHIP;
    if (p < 0x02000000) return BR_BIOS;
    if (p < 0x04000000) return BR_RAM;
    if (p >= 0x06000000) return BR_PROG;
    if (p < 0x04080000) return BR_SPR;
    if (p < 0x040c0000) return BR_PAL;
    if (p < 0x040d0000) return BR_VREG;
    if (p < 0x04100000) return BR_IO04;
    if (p < 0x04200000) return BR_CRAM;
    if (p < 0x05000000) return BR_GFX;
    if (p >= 0x05040000 && p < 0x05050000) return BR_TEXT;
    if (p >= 0x05050000 && p < 0x05060000) return BR_SSREG;
    return BR_IO05;
}
#define BP_ADD(cause, region, cyc) do { if (bpProf && (cyc) > 0) { bpProf->cycles[cause][region] += (UINT32)(cyc); \
    bpProf->count[cause][region]++; } } while (0)

static void BoardCharge(INT32 cycles) {
    if (cycles <= 0) return;
    if (boardExecuting) sh2->sh2_icount -= cycles;
    else sh2->cycle_counts += cycles;
    sh2->sh2_total_cycles += cycles;
}
static INT32 BoardWait(UINT32 until) {
    INT32 left = (INT32)(until - sh2_GetTotalCycles());
    if (left > 0) { BoardCharge(left); return left; }
    return 0;
}
static void BoardDrain() {
    if (boardTiming.write_pending) { INT32 w = BoardWait(boardTiming.write_until); BP_ADD(BP_WDRAIN, bpWReg, w); }
    boardTiming.write_pending = 0;
    boardTiming.write_until = 0;
    boardTiming.wb_free_until = 0;
}
static void BoardPurge();
static void BoardQuiesce() {
    if (boardTiming.purge_pending && (INT32)(boardTiming.purge_until - sh2_GetTotalCycles()) <= 0) {
        BoardPurge();
        boardTiming.purge_pending = 0;
        boardTiming.purge_until = 0;
    }
    if (boardTiming.read_pending && (INT32)(boardTiming.read_ready_until-sh2_GetTotalCycles())<=0) {
        boardTiming.read_pending=0; boardTiming.read_ready_until=0;
    }
    if (boardTiming.write_pending && (INT32)(boardTiming.write_until-sh2_GetTotalCycles())<=0) {
        boardTiming.write_pending=0; boardTiming.write_until=0; boardTiming.wb_free_until=0;
    }
    if (boardTiming.multiply_pending && (INT32)(boardTiming.multiply_result_until-sh2_GetTotalCycles())<=0) {
        boardTiming.multiply_pending=0; boardTiming.multiply_until=0; boardTiming.multiply_result_until=0;
    }
    // No idle cycle is owed once three clocks have passed since the read (rule IW): forget it. The clock may then wrap,
    // and an idle loop's state repeats exactly (Sh2SkipBoundary compares the whole struct).
    if ((boardTiming.reserved[0] & BT_LAST_RD) && (INT32)(sh2_GetTotalCycles()-boardTiming.last_read_end)>=3) {
        boardTiming.reserved[0] &= ~BT_BUS_MASK; boardTiming.last_read_end=0;
    }
}
static void BoardTouch(unsigned set, unsigned way) {
    static const UINT8 keep[4] = { 7, 0x19, 0x2a, 0x34 };
    static const UINT8 bits[4] = { 0, 0x20, 0x14, 0x0b };
    boardTiming.lru[set] = (boardTiming.lru[set] & keep[way]) | bits[way];
}
static int BoardFind(UINT32 address) {
    unsigned set = (address >> 4) & 63;
    UINT32 tag = address & 0x1ffffc00;
#if defined(__SSE2__) && !defined(INFINITE_CPS3_LOOKUP_SCALAR)
    // Host metadata only: compare all four tags, mask invalid ways and choose
    // the lowest matching way exactly as the scalar loop (including ties).
    const __m128i tags = _mm_loadu_si128((const __m128i *)boardTiming.tag[set]);
    const __m128i equal = _mm_cmpeq_epi32(tags, _mm_set1_epi32((int)tag));
    unsigned matches = (unsigned)_mm_movemask_ps(_mm_castsi128_ps(equal)) & boardTiming.valid[set];
    return matches ? __builtin_ctz(matches) : -1;
#else
    for (unsigned w = 0; w < 4; ++w)
        if ((boardTiming.valid[set] & (1 << w)) && boardTiming.tag[set][w] == tag) return w;
    return -1;
#endif
}
static void BoardFill(UINT32 address, UINT8 ccr) {
    unsigned set = (address >> 4) & 63, lru = boardTiming.lru[set], way;
    if (ccr & 8) way = (lru & 1) ? 2 : 3;
    else if ((lru & 0x38) == 0x38) way = 0;
    else if ((lru & 0x26) == 0x06) way = 1;
    else if ((lru & 0x15) == 0x01) way = 2;
    else way = 3;
    boardTiming.tag[set][way] = address & 0x1ffffc00;
    boardTiming.valid[set] |= 1 << way;
    BoardTouch(set, way);
}
static void BoardPurge() {
    memset(boardTiming.valid, 0, sizeof boardTiming.valid);
    memset(boardTiming.lru, 0, sizeof boardTiming.lru);
}

// Rule FH (PARTIAL, see the head): a program-flash read while a store's handoff still runs. Tested before the waits.
static inline bool BoardFlashAfterStore(UINT32 a) {
    if ((a >> 29) >= 2 || (a & 0x1fffffff) < 0x06000000) return false;
    const UINT32 now = sh2_GetTotalCycles();
    return boardTiming.read_pending ? (INT32)(boardTiming.read_ready_until - now) > 0
                                    : boardTiming.write_pending && (INT32)(boardTiming.write_until - now) > 0;
}

// Rule IW (see the head). The area a bus access selects, the idle cycles a read still owes, and the note of a read's end.
static inline UINT8 BoardCS(UINT32 a) {
    const UINT32 p = a & 0x1fffffff;
    return p < 0x02000000 ? 0 : p < 0x04000000 ? 1 : p < 0x06000000 ? 2 : 3;
}
static inline INT32 BoardReadIdle(UINT8 cs, bool fetch, UINT8 ccr) {
    const UINT8 f = boardTiming.reserved[0];
    if (!(f & BT_LAST_RD) || (f & BT_CS_MASK) == cs) return 0;
    const INT32 gap = (INT32)(sh2_GetTotalCycles() - boardTiming.last_read_end);
    // After a cached instruction line fill the instruction passes ID and EX before its MA read. Otherwise IF runs
    // beside MA: the bus cycles between are the clocks between less one.
    const INT32 empty = ((f & BT_LAST_IF) && !fetch && (ccr & 1)) ? gap + 2 : (gap > 0 ? gap - 1 : 0);
    if (empty >= 2) return 0;
    BoardCharge(2 - empty);
    return 2 - empty;
}
static inline void BoardReadEnd(UINT8 cs, bool fetch) {
    boardTiming.last_read_end = sh2_GetTotalCycles();
    boardTiming.reserved[0] = (UINT8)((boardTiming.reserved[0] & ~BT_BUS_MASK) | BT_LAST_RD | (fetch ? BT_LAST_IF : 0) | cs);
}

// Integer external bus service hypotheses, kept distinct from CPU issue time.
// P1 cannot identify external WAIT/arbitration phase or general mixed streams.
static INT32 BoardService(UINT32 a, int size, bool write, bool line) {
    const UINT32 p = a & 0x1fffffff;
    if (p < 0x02000000) return line ? 112 : 7 * size; // 8-bit BIOS
    if (p < 0x04000000) return line ? 36 : 4 * ((size + 1) / 2);
    if (p >= 0x06000000) return line ? 20 : 5; // 32-bit program flash
    const int words = (size + 1) / 2;
    if (p >= 0x05040000 && p < 0x05050000) return (write ? 17 : 18) * words;
    if (p >= 0x04080000 && p < 0x040c0000) return 8 * words;
    if (p >= 0x04000000 && p < 0x04080000) return 10 * words;
    if (p >= 0x04100000 && p < 0x04200000) return 20 * words;
    if (p >= 0x04200000 && p < 0x04400000) return (write ? 4 : 5) * words; // GFX window RD: 10.99 clk/long on PCB
    if ((p >= 0x040e0000 && p < 0x040e0400) || (p >= 0x05050000 && p < 0x05050100)) return (write ? 7 : 9) * words;
    return 4 * words;
}
// Rule FR + B19/B36 (T-1455): Sprite RAM +3 penalty applies behind a store only (preserves sp_pass, cures B36).
static inline INT32 BoardFirstRead(UINT32 a, bool store) {
    const UINT32 p = a & 0x1fffffff;
    if (p >= 0x04000000 && p < 0x04080000) return store ? 3 : 0;            // sprite RAM behind store only
    if (store) return 0;
    if (p >= 0x02000000 && p < 0x04000000) return 1;                        // work RAM
    if (p >= 0x04080000 && p < 0x040c0000) return 1;                        // colour RAM
    return 0;
}
static void BoardAccess(UINT32 a, int size, bool write, bool fetch = false) {
    if (!boardTiming.version) return;
    if (write && bpWrite) bpWrite(a, size);
    if (!fetch) boardTiming.previous_memory = 1;
    const unsigned partition = a >> 29;
    if (partition == 6) return; // on-chip data array: one CPU cycle, no external bus
    if (partition == 2) { // associative purge
        if (write) {
            int w = BoardFind(a);
            if (w >= 0) boardTiming.valid[(a >> 4) & 63] &= ~(1 << w);
            BoardCharge(1);
            BP_ADD(BP_PURGE, BoardRegion(a), 1);
        }
        return;
    }
    if (partition == 3) return; // address array timing, data still legacy handler
    if (partition == 7) {
        // M1-1 (T-1455): SH7604 on-chip FRT peripheral bus Pphi = phi/4 alignment + 10 service clocks (8/8 exact).
        // Peripheral read returns over cache bus -> keep previous_memory = 1.
        const UINT32 reg = a & 0x1ff;
        if (reg >= 0x10 && reg <= 0x19) {
            const UINT32 rem = sh2_GetTotalCycles() & 3u;
            const INT32 c = (rem ? (INT32)(4u - rem) : 0) + 10;
            if (!write && reg == 0x12 && bpWrite) bpWrite(a, -1); // profiler: FRC read (diagnostic)
            BoardCharge(c);
            BP_ADD(BP_PERIPH, BR_ONCHIP, c);
            return;
        }
        BoardCharge(2);
        BP_ADD(BP_PERIPH, BR_ONCHIP, 2);
        return; // on-chip transfers do not drain the BSC write buffer
    }
    UINT8 ccr = (sh2->m[0x24] >> 8) & 0xff;
    const bool cached = !boardTasBypass && partition == 0 && (ccr & 1);
    if (cached) {
        int way = BoardFind(a);
        if (way >= 0) {
            BoardTouch((a >> 4) & 63, way);
            if (!write) return;
        } else if (!write && !(ccr & (fetch ? 2 : 4))) {
            const bool fh = BoardFlashAfterStore(a);
            if (boardTiming.read_pending) { INT32 w = BoardWait(boardTiming.read_ready_until); BP_ADD(BP_RREADY, BR_RAM, w); }
            BoardDrain();
            if (fh) { BoardCharge(1); BP_ADD(BP_SPARE, BR_PROG, 1); }
            const UINT8 cs = BoardCS(a);
            const INT32 iw = BoardReadIdle(cs, fetch, ccr);
            boardTiming.ram_open_row = (cs == 1) ? (INT32)((a & 0x1fffffffu) >> 10) : -1;
            const INT32 c = BoardService(a,16,false,true);
            BoardCharge(c);
            BP_ADD(fetch ? BP_IMISS : BP_DMISS, BoardRegion(a), c + iw);
            BoardReadEnd(cs, fetch);
            BoardFill(a, ccr);
            return;
        }
    }
    if (write) {
        // M1-2 (T-1473, sh7604.pdf p. 227): strictly 1-in-flight SH7604 write buffer (WB1 v2).
        // Only ONE external store may be in flight; the CPU hands the next store to the BSC latch
        // in the final clock of the prior bus write (write_until - 1) while the external bus strictly
        // serializes at wstart = max(now, write_until). Clearing previous_memory on stall avoids
        // phantom IF/MA overlap while the CPU was already stalled waiting for the bus.
        if (boardTiming.write_pending) {
            INT32 w = BoardWait(boardTiming.write_until - 1u);
            if (w) { BP_ADD(BP_WDRAIN, bpWReg, w); boardTiming.previous_memory = 0; }
        }
        if (bpProf) bpWReg = BoardRegion(a);
        const UINT32 now = sh2_GetTotalCycles();
        UINT32 wstart = (boardTiming.write_pending && (INT32)(boardTiming.write_until - now) > 0)
            ? boardTiming.write_until : now;
        boardTiming.wb_free_until = wstart;
        if (boardTiming.reserved[0] & BT_LAST_RD) {
            const INT32 gap = (INT32)(wstart - boardTiming.last_read_end);
            const INT32 empty = ((boardTiming.reserved[0] & BT_LAST_IF) && (ccr & 1)) ? gap + 3 : gap;
            if (empty < 2) wstart += (UINT32)(2 - empty);
            boardTiming.reserved[0] &= ~BT_BUS_MASK; boardTiming.last_read_end = 0;
        }
        const UINT32 p = a & 0x1fffffffu;
        // M1-3 (H1): HM514260CJ7 1KB DRAM open-page row-switch RAS penalty (+1 write).
        INT32 row_pen = 0;
        if (p >= 0x02000000u && p < 0x04000000u) {
            const INT32 row = (INT32)(p >> 10);
            if (boardTiming.ram_open_row >= 0 && boardTiming.ram_open_row != row) row_pen = 1;
            boardTiming.ram_open_row = row;
        } else {
            boardTiming.ram_open_row = -1;
        }
        INT32 svc = BoardService(a, size, true, false) + row_pen;
        // SSRAM write (30.35 MCLK): 17 + 9/24 @ 24.576 MHz (17.375), 17 + 16/24 @ 25.000 MHz (17.667).
        if (p >= 0x05040000u && p < 0x05050000u) {
            const UINT32 words = (UINT32)((size + 1) >> 1);
            const UINT32 q = (UINT32)boardTiming.ssram_wr_frac + (boardTiming.clock_24 ? 9u : 16u) * words;
            svc += (INT32)(q / 24u);
            boardTiming.ssram_wr_frac = (UINT8)(q % 24u);
        }
        boardTiming.write_until = wstart + (UINT32)svc;
        boardTiming.write_pending = 1;
        boardTiming.read_pending = (p >= 0x02000000u && p < 0x04000000u);
        // Rule W_ALL: 4.25 clocks per 16-bit word on size = 1, 2, and 4 Work-RAM writes.
        INT32 half = 0;
        if (boardTiming.read_pending && partition < 2) {
            const INT32 words = (size + 1) >> 1;
            const INT32 q = words + (INT32)boardTiming.reserved[1];
            half = q >> 2;
            boardTiming.reserved[1] = (UINT8)(q & 3);
            boardTiming.write_until += (UINT32)half;
        }
        boardTiming.read_ready_until = boardTiming.read_pending ? boardTiming.write_until + 3u - (UINT32)half : 0u;
    } else {
        const bool fh = BoardFlashAfterStore(a);
        const bool had_store = (boardTiming.read_pending || boardTiming.write_pending) != 0;
        const UINT32 p = a & 0x1fffffffu;
        INT32 fr = (!fetch && !(boardTiming.reserved[0] & BT_LAST_RD)) ? BoardFirstRead(a, had_store) : 0;
        // B20 (R2-1A): spaced Colour RAM read +7/12 @ 24.576 MHz (+0.583 clk), +9/12 @ 25.000 MHz (+0.750 clk).
        if (!fetch && !had_store && !(boardTiming.reserved[0] & BT_LAST_RD) && p >= 0x04080000u && p < 0x040c0000u) {
            const UINT32 q = (UINT32)boardTiming.pal_rd_frac + (boardTiming.clock_24 ? 7u : 9u);
            if (q >= 12u) { fr += 1; boardTiming.pal_rd_frac = (UINT8)(q - 12u); }
            else boardTiming.pal_rd_frac = (UINT8)q;
        }
        if (boardTiming.read_pending) { INT32 w = BoardWait(boardTiming.read_ready_until); BP_ADD(BP_RREADY, BR_RAM, w); }
        BoardDrain();
        if (fh) { BoardCharge(1); BP_ADD(BP_SPARE, BR_PROG, 1); }
        const UINT8 cs = BoardCS(a);
        const INT32 iw = BoardReadIdle(cs, fetch, ccr);
        if (cs == 1) {
            const INT32 row = (INT32)(p >> 10);
            // M1-3 (H1): +1 read behind store across 1KB DRAM row switch.
            if (!fetch && had_store && boardTiming.ram_open_row >= 0 && boardTiming.ram_open_row != row)
                fr += 1;
            boardTiming.ram_open_row = row;
            // R2-1B CBR refresh duty (+0.05 clk/16-bit word on uncached CS1 reads; DMISS/W_ALL already include it).
            if (!fetch) {
                const UINT32 words = (UINT32)((size + 1) >> 1);
                const UINT32 q = (UINT32)boardTiming.ram_rd_frac + words;
                if (q >= 20u) { fr += (INT32)(q / 20u); boardTiming.ram_rd_frac = (UINT8)(q % 20u); }
                else boardTiming.ram_rd_frac = (UINT8)q;
            }
        } else {
            boardTiming.ram_open_row = -1;
        }
        const INT32 c = BoardService(a,fetch ? 4 : size,false,false) + fr;
        BoardCharge(c);
        BP_ADD(fetch ? BP_IUNC : BP_DUNC, BoardRegion(a), c + iw);
        if (p >= 0x02000000u && p < 0x04000000u) { BoardCharge(1); BP_ADD(BP_RAM16, BR_RAM, 1); }
        else if (p < 0x02000000u || p >= 0x06000000u ||
                 !((p >= 0x05040000u && p < 0x05050000u) || (p >= 0x04000000u && p < 0x04080000u)))
            boardTiming.previous_memory = 0;
        BoardReadEnd(cs, fetch);
    }
}
// Rule SF (see the head): a branch is taken at br_pc. Every taken branch empties the bus fetch's longword (rule U32);
// a taken BF / BT has also asked for the next longword.
static inline void BoardBranchDelayed() { boardTiming.last_unc_fetch_lw = 0xffffffffu; }
static inline void BoardBranchTaken(UINT32 br_pc) {
    if (!boardTiming.version) return;
    boardTiming.last_unc_fetch_lw = 0xffffffffu;
    const UINT8 ccr = (sh2->m[0x24] >> 8) & 0xff;
    if ((br_pc >> 29) == 0 && (ccr & 1) && !(ccr & 2)) {
        const UINT32 off = br_pc & 15u;
        if (off < 12u) return;      // the next longword is in the branch's own line: its fetch found the line
        const UINT32 next = (off == 14u) ? br_pc + 2u : br_pc + 4u;
        const int way = BoardFind(next);
        if (way >= 0) BoardTouch((next >> 4) & 63, way);
        else BoardAccess(next, 2, false, true);
    } else {
        BoardAccess(((br_pc & 2u) ? br_pc + 2u : br_pc + 4u) & ~3u, 2, false, true);
        boardTiming.last_unc_fetch_lw = 0xffffffffu;
    }
}

static unsigned BoardUses(UINT16 op) {
    unsigned n=(op>>8)&15, m=(op>>4)&15, N=1u<<n, M=1u<<m;
    switch(op>>12) {
    case 0:
        switch(op&15) {
        case 4: case 5: case 6: return N|M|1;
        case 7: case 15: return N|M;
        case 3: return N;
        case 12: case 13: case 14: return M|1;
        case 11: return op==0x002b ? 1u<<15 : 0;
        } return 0;
    case 1: case 2: case 3: return N|M;
    case 4: return (op&15)==15 ? N|M : N;
    case 5: case 6: return M;
    case 7: return N;
    case 8:
        switch((op>>8)&15) { case 0: case 1:return M|1; case 4:case 5:return M;case 8:return 1; } return 0;
    case 12:
        switch((op>>8)&15) {case 0:case 1:case 2:case 8:case 9:case 10:case 11:case 12:case 13:case 14:case 15:return 1;} return 0;
    } return 0;
}
static int BoardLoadDestination(UINT16 op) {
    int n=(op>>8)&15;
    switch(op>>12) {
    case 0: return (op&15)>=12 && (op&15)<=14 ? n : -1;
    case 5: return n;
    case 6: return (op&15)<=2 || ((op&15)>=4 && (op&15)<=6) ? n : -1;
    case 8: return ((op>>8)&15)==4 || ((op>>8)&15)==5 ? 0 : -1;
    case 9:case 13:return n;
    case 12:return ((op>>8)&15)>=4 && ((op>>8)&15)<=6 ? 0 : -1;
    } return -1;
}
// Immutable instruction properties, derived from the original decode below.
// These are host acceleration data, never emulated state or savestate contents.
struct BoardOpcodeInfo { UINT16 uses; INT8 load; UINT8 multiply; };
static BoardOpcodeInfo boardOpcodeInfo[65536];
static bool boardOpcodesReady = false;
static void BoardPrepareOpcodes() {
    if (boardOpcodesReady) return;
    for (unsigned op=0; op<65536; ++op) {
        BoardOpcodeInfo &info=boardOpcodeInfo[op];
        info.uses=(UINT16)BoardUses((UINT16)op);
        info.load=(INT8)BoardLoadDestination((UINT16)op);
        bool mul32=(op&0xf00f)==0x0007 || (op&0xf007)==0x3005;
        bool mul16=(op&0xf00e)==0x200e;
        bool macRead=(op&0xf0ff)==0x000a || (op&0xf0ff)==0x001a || (op&0xf0ff)==0x4002 || (op&0xf0ff)==0x4012;
        info.multiply=mul32 ? 4 : mul16 ? 2 : macRead ? 1 : 0;
    }
    boardOpcodesReady=true;
}

static inline void BoardInstructionFetch(UINT32 pc) {
    // The generic access path returns immediately after touching a cached
    // read hit. Keep that exact common case local to the interpreter loop.
    if ((pc>>29)==0 && (sh2->m[0x24]&0x100)) {
        int way=BoardFind(pc);
        if (way>=0) { BoardTouch((pc>>4)&63,way); return; }
        boardTiming.last_unc_fetch_lw = 0xffffffffu;
    } else {
        // Rule U32: the flash is 32 bits wide, so the second halfword of a longword came with the first.
        const UINT32 lw = pc & ~3u;
        if ((pc&2) && lw == boardTiming.last_unc_fetch_lw) return;
        boardTiming.last_unc_fetch_lw = lw;
    }
    BoardAccess(pc,2,false,true);
}
static void BoardInstruction(UINT32 pc, UINT16 op) {
    if (!boardTiming.version) return;
    // BoardQuiesce(): the run loop has called it at this clock (again after an idle skip, which moves the clock).
    if (bpProf) bpProf->instr++;
    // Rule PR: RTS straight after LDS.L @Rm+,PR waits one cycle for PR.
    if (boardTiming.reserved[0] & BT_LDSMPR) {     // the flag is written only when it changes
        if (op == 0x000b) { BoardCharge(1); BP_ADD(BP_LOADUSE, BoardRegion(pc), 1); }
        if ((op & 0xf0ff) != 0x4026) boardTiming.reserved[0] &= ~BT_LDSMPR;
    } else if ((op & 0xf0ff) == 0x4026) boardTiming.reserved[0] |= BT_LDSMPR;
    // Shared IF/MA cache port and immediate load-use interlock. IF fetches a
    // longword for two instructions; a taken branch already pays pipeline refill.
    if (boardTiming.previous_memory && !(pc&2) && (op>>12)!=10 && (op>>12)!=11) { BoardCharge(1); BP_ADD(BP_IFMA, BoardRegion(pc), 1); }
    else if (boardTiming.previous_load >= 0 && (boardOpcodeInfo[op].uses&(1u<<boardTiming.previous_load))) { BoardCharge(1); BP_ADD(BP_LOADUSE, BoardRegion(pc), 1); }
    boardTiming.previous_memory=0;
    boardTiming.previous_load=boardOpcodeInfo[op].load;
    BoardInstructionFetch(pc);
    unsigned multiply=boardOpcodeInfo[op].multiply;
    // MAC transfers share the IF/MA issue path. STS to a GPR also has
    // the observed load-like immediate-use interlock (P2 dependency matrix).
    if (multiply) boardTiming.previous_memory=1;
    if ((op&0xf0ff)==0x000a || (op&0xf0ff)==0x001a)
        boardTiming.previous_load=(op>>8)&15;
    if (multiply && boardTiming.multiply_pending) { INT32 w = BoardWait(multiply==1 ? boardTiming.multiply_result_until : boardTiming.multiply_until); BP_ADD(BP_MUL, BoardRegion(pc), w); }
    if (multiply>=2) {
        boardTiming.multiply_until=sh2_GetTotalCycles()+multiply;
        // P2 tests distinguish four-clock long-MUL issue occupancy from
        // the 5/6-clock effective result path at the two fetch halfwords.
        // Short MUL keeps its existing two-clock result deadline.
        boardTiming.multiply_result_until=boardTiming.multiply_until+(multiply==4 ? 2-((pc&2) ? 1 : 0) : 0);
        boardTiming.multiply_pending=1;
    }
}
void Sh2SetCps3Timing(INT32 enabled) {
    if (enabled) BoardPrepareOpcodes();
    memset(&boardTiming,0,sizeof boardTiming);
    boardTiming.version=enabled ? CPS3_TIMING_VERSION : 0;
    boardTiming.previous_load=-1;
    boardTiming.last_unc_fetch_lw=0xffffffffu;
    boardTiming.ram_open_row=-1;
    boardTiming.clock_24=(enabled == 2) ? 1 : 0;
}
INT32 Sh2GetCps3Timing() { return boardTiming.version ? (boardTiming.clock_24 ? 2 : 1) : 0; }
void Sh2SetBoardProfile(Sh2BoardProfile *p, void (*onWrite)(UINT32 a, INT32 size)) { bpProf = p; bpWrite = p ? onWrite : NULL; }
UINT32 Sh2Cps3TimingVersion() { return boardTiming.version; }
UINT32 Sh2Cps3TimingStateSize() { return sizeof boardTiming; }
void Sh2Cps3TimingFastBoot() {
    if (!boardTiming.version) return;
    // This driver bypasses the BIOS. Seed only the measured standard-SH2
    // board configuration rather than accidentally running with disabled cache.
    sh2->m[0x24]=0x100; sh2->m[0x78]=0x20; sh2->m[0x79]=0xe8;
    sh2->m[0x7a]=0xaa57; sh2->m[0x7b]=0;
}
#endif
