/* cps3_board.h: the client's BOARD MODEL of the CPS3 video side (12-15; board T-0990, T-1033).
 *
 * The owner's word of 12-14: the client draws and times what a real board does, by default; a difference from a board
 * is a client fault to fix, not a setting. The rules are the ones one real board showed on the final probe's film
 * (our notes sections 6-17; our notes
 * CHECKLIST.md), the same rules as the native machine's board mode (our notes):
 *  - status 040C000C: bit 2 while a colour transfer runs, bit 4 while an art upload runs                    [D7]
 *  - a colour transfer of n colours takes the board's measured time (12-17: the lab's p_dur table, 16 ... 32,768, as
 *    the lab's own code read it on the board, less what that code adds in the client; between the points linear,
 *    beyond 32,768 at the 4,096-32,768 rate, 2.3805 ticks a colour; below 16 at the 16-64 rate) and copies as it goes,
 *    colour k landing at the time of a k-colour transfer: CPU reads and stores of the palette in between see and land
 *    in order; IRQ10 at its true end. Checked apart from the table: the fp05 covers' olive line (the run-on reaches
 *    colour 1FE10 126,480 colours on: 2.382 a colour on the film)                                  [C6, C15, E2]
 *  - a start or a length written onto a running colour transfer starts nothing: the running one keeps its own source,
 *    destination and fade and ends at the first colour written whose ADDRESS X (17 bits) has X & FF = Z & FF and
 *    X >> 8 >= Z >> 8, Z = the destination as last written + the length as last written - 1 (12-25, T-1204; probe 2b's
 *    results on two cartridges: 10 of the 11 collisions measured, and the 13 covers of the first film, which ran on to
 *    colour 1FFFF; our notes row L6, tools/runon_rule.py). The eleventh (4,096 colours, the second start 10 ticks
 *    behind the first: 13 colours land and the SECOND transfer runs) is unexplained and not modelled (row L7). A
 *    destination written alone onto a running transfer is not measured: here it acts with the next length or start
 *                                                                                                 [C15, D8, E19, L6]
 *  - the busy bits rise some clocks behind the start, not with it (12-25, T-1204; rows L8 and p_dur / c_dur): the
 *    colour bit stood in 30 of 64 reads 8 clocks behind (this model's clocks for the probe's code) and in 48 of 48 at
 *    19; the art bit in 0 of 64 at 8, 11 of 16 at 19, 64 of 64 at 35. Here: colour 3-14 clocks, art 11-22, by start
 *    (BvRise)                                                                                               [D6, L8]
 *  - a length of 0 copies nothing (the lab's p_odd)
 *  - fade: 0x40 + f darkens c * f / 32, 0x60 is identity, towards white c + (31 - c)(f - 0x20) / 32 (0x7F gives 30),
 *    a byte without 0x40 leaves its channel; register A8's LOW byte acts on red and its HIGH byte on green [C13]
 *  - an art upload list takes the board's measured time by bytes written (12-17: the lab's c_dur, 1 ... 64 uploads of
 *    4 KB, about 81 + 1,274 ticks a 4 KB; was 115 + 1,272.5); status bit 4 until then and IRQ10 at its end, once for
 *    the list (the art itself lands at once: Capcom's code and ours wait for the end before showing it)  [D2, E3]
 *  - CPU palette reads keep 15 bits (bit 15 reads 0); 32-bit palette stores land as two words; a byte store lands in
 *    its lane with that byte's bit 7 clear (m_v: 70 of 72 cells; once in the picture and 1-2 of 64 during a long
 *    transfer it landed whole: one board, not deterministic)                                        [C5, C7, m_v]
 *  - text RAM: the even bytes are not the CPU's (they read FF); the text layer takes tile bit 8 from attribute bit 0
 *                                                                                                 [T1, T2, m_v]
 *  - sprite records without Capcom's 0x0300 in the size word's low half: one tile = (field & 31) + 1 pixels each way,
 *    top-left at the position (top line 0x3FF - y - 18, the game's records); four across at width 64 or 128 = four
 *    columns at the position + k tile widths showing tile (tileno & ~3) + k (tileno mod 4 = 0, 1 measured; 2, 3 an
 *    alarm box, STRICT); height (field & 31) + 1                         [D4, film 16 B; lane F F6, F8 (12-17)]
 *    Every other record without 0x0300 (other shapes: 4 x 4, 4 x 1, 2 x 1 ...; a flipped record) is unmeasured: its box
 *    (the size field + 1 each way, at the rule's top-left) is filled in a flat alarm colour (magenta) over the whole
 *    picture, besides its STRICT line, so that a developer sees the fault at once. No guess of the board's drawing is
 *    shown (the seat's rule of 12-17: an unmeasured shape must never come out looking right in this client).
 *  - the frame: 412,345 CPU clocks (51,543.1 ticks). The board's lab read 51,534 ticks from its blank handler's FRC
 *    zero to the next blank's FRC read: that is the frame less the handler's own path from its read to its zero, which
 *    this model charges 73.0 clocks (12-17, lane E: measured in the client, 9,713 frames, 71-191). So the frame is
 *    51,534 x 8 + 73 clocks and the client's lab reads 51,534 as the board's did. No periodic IRQ10 (the board's timing
 *    mode already left it out)
 * Where one board did not close a rule (a colour start during an art upload, an art start during a colour transfer or
 * another upload, a fade register written during a transfer) the client does what it did before and, when
 * INFINITE_CPS3_BOARD_LOG names a file, writes a line there; records without 0x0300 of an unmeasured shape are drawn as
 * the alarm box above (the native machine draws them in a marker colour too).
 * Not modelled here: the SH-2 cache's stale lines when one cell is used through both aliases (C8, C9: the game uses one
 * alias a cell), power-on RAM (W1-W3), the lab's own timer re-entry. (The sound chip's rules, its 24-bit address
 * among them, are in cps3snd.cpp since 12-17.)
 *
 * On whenever the board CPU timing is on (sfiii3nr1, INFINITE_CPS3_TIMING not 0). INFINITE_CPS3_BOARD_VIDEO=0 gives
 * the video side of the earlier client back, for comparisons only. Everything below that is emulated state lives in
 * `bv` and is saved with the driver's state; nothing on the picture path changes it. */
#ifndef CPS3_BOARD_H
#define CPS3_BOARD_H

#define BV_CPT 8u                         /* CPU clocks a FRT tick */
#define BV_MCLK_FRAME    720720u          /* 264 lines * 2,730 MCLK/line (42.954545 MHz / 59.599491 Hz) */
#define BV_MCLK_LINE     2730u            /* 455 * 6 MCLK CRTC base counts = 546 px * 5 MCLK (384px) / 682.5 px * 4 MCLK (496px) */
#define BV_MCLK_ACTIVE   2460u            /* 82 colours * 30 MCLK/col active window */
#define BV_MCLK_HSYNC    270u             /* 270 MCLK HSync Colour-DMA pause per scanline (2460 + 270 = 2730) */
#define BV_MCLK_COL      30u              /* 30 MCLK active Colour DMA cadence */
#define BV_MCLK_HOLD_PHI 2659u            /* B11 264-scanline release wall relative to IRQ12 (inside 384-px HSync [2478..2730)) */
#define BV_FRAME_CYCLES_25 419467         /* Authentic factory 25.000 MHz (6.250 MHz x 4 = 52,433.375 FRT ticks) */
#define BV_FRAME_CYCLES_24 412353         /* Conservative repro 24.576 MHz (6.144 MHz x 4 = 51,544.125 FRT ticks) */
#define BV_VERSION 0x20261230u

static INT32 bvClock24 = 0;               /* 0 = 25.000 MHz factory default; 1 = 24.576 MHz (INFINITE_CPS3_CLOCK=24) */
static INT32 bvFrameCycles = BV_FRAME_CYCLES_25;

struct Cps3BoardVideo {
	UINT32 version;
	UINT32 on, t0, src, dst, fade, done, stop;   /* the colour transfer in flight */
	UINT32 lenHi;                                /* the length's bit 16 (AE bit 0, as last written) */
	UINT32 artOn, artEnd, artBytes;              /* the art upload in flight; bytes of the list being read */
	UINT32 artT0;                                /* the clock of the start that raised (or will raise) the art bit */
	UINT32 artRise;                              /* and how many clocks after it the bit comes up (BvArtRise) */
	UINT32 due, pend;                            /* the next end, if any */
	UINT32 hold;                                 /* clocks from the colour start to its first colour's turn (BvHold) */
	UINT32 startU;                               /* MCLK phase [0..2729] into 30-MCLK/270-MCLK line window at (t0 + hold) */
	UINT32 sprOn, sprEnd;                        /* Sprite List DMA (040C0082): BUSY_SPR bit 0, 1,024-entry cap, no IRQ10 */
	UINT32 artDurBytes;                          /* mode-weighted art duration bytes (cmd 3 packed-8 +32%) */
};
static Cps3BoardVideo bv;
static INT32 bvOn = 0;

/* (12-17, lane E, E29) an art upload list's data lands over the upload's own time, not at the list's start: the walk
 * queues the list's entries (bvq, saved with the driver's state) and BvArtLand(now) decodes them into character RAM in
 * list order, each entry from its first byte to its last, the first k bytes of a list landed when BvArtDur(k) has
 * passed since the list's start (the lab's law, E3: the list of k bytes takes that long). Granularity: one source byte
 * of the stream (1-128 bytes written), the model's choice; the lab measured totals only. Landing runs at a list's walk
 * at every frame's end (before the picture, whether drawn or not), at the list's end time (BvTick: before its IRQ)
 * and at every status read. INFINITE_CPS3_ART_AT_ONCE=1: the former model. */
#define BVQ_N 2048u
#define BVQ_L 64u
struct Cps3BoardArtQ {
	UINT32 version;
	UINT32 head, tail;                       /* entries [head, tail) waiting, absolute counts (slot = count % BVQ_N) */
	UINT32 lhead, ltail;                     /* lists [lhead, ltail) */
	UINT32 open;                             /* a list is being walked: its record is ltail - 1 */
	UINT32 cur, cSrc, cDst, cRem, cLnb, cCtrl, cBit, cLastb, cLastb2;   /* the head entry's decoder, once begun */
	UINT32 forced;                           /* entries landed early because the queue was full (diagnostic) */
	struct { UINT32 start, total, first, end, set; } l[BVQ_L];
	struct { UINT32 src, dst, len, mode, table, base, list; } e[BVQ_N];
};
static Cps3BoardArtQ bvq;
static INT32 bvArtProg = 1;
static void BvArtLand(UINT32 now);           /* cps3run.cpp, after the decoders */
static void BvArtListSet(UINT32 start);

enum { BVK_COLLISION, BVK_COL_ON_ART, BVK_ART_ON_COL, BVK_ART_ON_ART, BVK_FADE_RUNNING, BVK_RECORD, BVK_RECORD_FLIP,
       BVK_SRC_END, BVK_PAL_BYTE, BVK_SND_REKEY, BVK_TMAP_LOW, BVK_RUNON, BVK_FADE_RG, BVK_NEAR, BVK_PREDICT, BVK_EARLY,
       BVK_UNMAPPED_RD, BVK_N };
static const char *bvKind[BVK_N] = { "COLLISION", "STRICT colour start during an art upload (wired-OR GFX SIMM bus, B14)",
	"STRICT art start during a colour transfer", "STRICT art start during an art upload (queued after it)",
	"STRICT fade register written during a transfer (the running one keeps its own)",
	"STRICT record without 0300, zoomed or flipped (drawn by the films' law, rows N1 / F14; the 1.2 game writes none)",
	"STRICT record without 0300 mirrored top to bottom, or one tile mirrored (on no film: drawn by the same law)",
	"colour source past the graphics image (transfer stopped there)", "palette byte store (bit 7 of the byte clear)",
	"sound voice keyed again after the chip ended it, no 0 written between (it stays silent, as on a board: probe 2, D23)",
	"STRICT tilemap control with line scroll and low bits set (C9 scrn_line_prm)",
	"RUN-ON (a length or start written onto a running transfer moves its end past both lengths; every one logged)",
	"fade with red and green factors unequal (a board: A8 low byte red, high byte green; each value once)",
	"NEAR: a colour start soon after a long transfer ended (no collision here; a slower transfer would run on)",
	"PREDICT: a video register the picture drew differs from what the next VBlank handler wrote (the picture is the board's next scan-out)",
	"EARLY STATUS: the code used a status read made too soon after a start (a board may not show the busy bit yet: probe 2, D6)",
	"UNMAPPED BUS READ (I3: no device answers on real CPS3 silicon; bus cycle never terminates -> permanent hang)" };
static UINT32 bvSndReKeys = 0;
/* host-only diagnostics of the art uploads (INFINITE_CPS3_PROFILE): source bytes read and escapes of the compressed
 * requests, requests, plain and 8-bit bytes; nothing emulated reads them */
static UINT32 bvChSrc, bvChEsc, bvArtReqs, bvArtSrc, bvArtEsc, bvArtAlt, bvArtRaw;
static FILE *bppFile;
static FILE *bvLog = NULL;
static UINT32 bvCounts[BVK_N];
static INT32 bvLogTried = 0;

/* the unmeasured records' boxes of the picture being drawn (display only, not emulated state; filled after every
 * sprite in DrvCps3Draw, then emptied) */
#define BV_ALARM_MAX 2048
static INT32 bvAlarmN = 0;
static INT32 bvAlarmLast = 0;                 /* the last picture's alarm boxes (diagnostic) */
static INT16 bvAlarm[BV_ALARM_MAX][4];
static void BvAlarmBox(INT32 x, INT32 y, INT32 w, INT32 h)
{
	if (bvAlarmN >= BV_ALARM_MAX || w <= 0 || h <= 0) return;
	bvAlarm[bvAlarmN][0] = (INT16)x; bvAlarm[bvAlarmN][1] = (INT16)y;
	bvAlarm[bvAlarmN][2] = (INT16)w; bvAlarm[bvAlarmN][3] = (INT16)h;
	bvAlarmN++;
}

static void BvLogLine(INT32 kind, const char *fmt, ...)
{
	if (!bvLogTried) {
		bvLogTried = 1;
		const char *l = getenv("INFINITE_CPS3_BOARD_LOG");
		if (l && *l) bvLog = fopen(l, "w");
	}
	if (!bvLog) return;
	UINT32 n = ++bvCounts[kind];
	if (kind == BVK_EARLY) {                       /* four a reading instruction, then every 1,000th: twenty in all were used up by a probe's own tests */
		static UINT32 erPc[64], erN[64];
		const UINT32 pc = Sh2GetPC(0);
		INT32 k = 0;
		while (k < 63 && erPc[k] && erPc[k] != pc) k++;
		erPc[k] = pc;
		if (++erN[k] > 4 && erN[k] % 1000) return;
	} else if (n > 20 && n % 1000 && kind != BVK_RUNON && kind != BVK_FADE_RG && kind != BVK_COLLISION && kind != BVK_NEAR) return;
	fprintf(bvLog, "board %s: frame %u pc %08X n %u: ", bvKind[kind], (UINT32)nCurrentFrame, Sh2GetPC(0), n);
	va_list ap;
	va_start(ap, fmt);
	vfprintf(bvLog, fmt, ap);
	va_end(ap);
	fputc('\n', bvLog);
	fflush(bvLog);
}

/* INFINITE_CPS3_BOARD_TRACE=A-B[,C-D...] (driver frames, as the log's "frame"): every colour register write, the
 * status reads (one line per change of reader or value, with the repeats), the art lists and the interrupts taken,
 * with clock, pc and pr, into the board log. Diagnostic only: nothing emulated reads it. */
static INT32 bvTrN = -1;
static UINT32 bvTrA[16], bvTrB[16];
static INT32 BvTrOn()
{
	if (bvTrN < 0) {
		bvTrN = 0;
		const char *e = getenv("INFINITE_CPS3_BOARD_TRACE");
		while (e && *e && bvTrN < 16) {
			char *q;
			UINT32 a = strtoul(e, &q, 10), b = a;
			if (*q == '-') b = strtoul(q + 1, &q, 10);
			bvTrA[bvTrN] = a; bvTrB[bvTrN] = b; bvTrN++;
			e = (*q == ',') ? q + 1 : NULL;
		}
		if (bvTrN && !bvLogTried) {
			bvLogTried = 1;
			const char *l = getenv("INFINITE_CPS3_BOARD_LOG");
			if (l && *l) bvLog = fopen(l, "w");
		}
	}
	if (!bvTrN || !bvLog) return 0;
	for (INT32 i = 0; i < bvTrN; i++) if ((UINT32)nCurrentFrame >= bvTrA[i] && (UINT32)nCurrentFrame <= bvTrB[i]) return 1;
	return 0;
}
static void BvTr(const char *fmt, ...)
{
	fprintf(bvLog, "T %u %6d %08X %08X ", (UINT32)nCurrentFrame, Sh2TotalCycles(), Sh2GetPC(0), Sh2GetPR());
	va_list ap;
	va_start(ap, fmt);
	vfprintf(bvLog, fmt, ap);
	va_end(ap);
	fputc('\n', bvLog);
}
static UINT32 bvTrRpc, bvTrRv, bvTrRn;
static void BvTrStatus(UINT32 v)
{
	const UINT32 pc = Sh2GetPC(0);
	if (pc == bvTrRpc && v == bvTrRv) { bvTrRn++; return; }
	if (bvTrRn) fprintf(bvLog, "T   (%u more reads of %04X at %08X)\n", bvTrRn, bvTrRv, bvTrRpc);
	bvTrRpc = pc; bvTrRv = v; bvTrRn = 0;
	BvTr("status %04X", v);
}

static void BvTmapLowBits(const UINT32 *regs)
{
	static UINT32 last[4] = { 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff };
	const UINT32 v = regs[1] & 0xffff;
	const INT32 k = (INT32)(((uintptr_t)regs >> 4) & 3);       /* one slot per tilemap: its 16-byte register block */
	if (last[k] == v) return;
	last[k] = v;
	BvLogLine(BVK_TMAP_LOW, "control %04X (low bits %03X)", v, v & 0x3fff);
}

/* I3 (T-1455): Unmapped SH-2 external bus read detector & optional trap (INFINITE_CPS3_UNMAPPED_TRAP=0|1|2). */
static INT32 bvUnmappedMode = -1;
static INT32 bvBusHung = 0;
static inline INT32 BvAddrIsHighUnmapped(UINT32 raw_addr)
{
	const UINT32 top3 = raw_addr >> 29;
	if (top3 <= 1u && (raw_addr & 0x18000000u) != 0u) return 1;
	if (top3 == 4u || top3 == 5u) return 1;
	return 0;
}
static void BvUnmappedRead(UINT32 raw_addr, INT32 width_bits)
{
	if (!bvOn) return;
	if (bvUnmappedMode < 0) {
		const char *e = getenv("INFINITE_CPS3_UNMAPPED_TRAP");
		bvUnmappedMode = (e && *e) ? atoi(e) : 0;
	}
	const UINT32 phys = raw_addr & 0x1fffffffu;
	/* Capcom factory test FRAM (0x03000000..0x030003FF) and non-hanging SS/PPU reg windows. */
	if ((raw_addr >> 29) <= 1u && !BvAddrIsHighUnmapped(raw_addr)) {
		if (phys >= 0x03000000u && phys <= 0x030003ffu) return;
		if (phys >= 0x05050000u && phys <= 0x0505007fu) return;
	}
	BvLogLine(BVK_UNMAPPED_RD, "read%d raw=%08X phys=%08X pr=%08X", width_bits, raw_addr, phys, Sh2GetPR());
	if (bvUnmappedMode == 1) {
		fprintf(stderr, "FATAL CPS3 I3 UNMAPPED READ%d: addr=%08X pc=%08X pr=%08X frame=%u\n",
		        width_bits, raw_addr, Sh2GetPC(0), Sh2GetPR(), (UINT32)nCurrentFrame);
		fflush(stderr);
		exit(42);
	} else if (bvUnmappedMode == 2) {
		bvBusHung = 1;
		Sh2StopRun();
	}
}

/* Exact MCLK <-> SH-2 cycle conversion and live M32' Rev01B CRTC beam registers (0x040C0000 / 0x040C000A). */
static inline UINT32 BvMclkToCpu(UINT64 mclk)
{
	return (UINT32)((mclk * (UINT64)(UINT32)bvFrameCycles + (BV_MCLK_FRAME / 2u)) / BV_MCLK_FRAME);
}
static inline UINT64 BvCpuToMclk(UINT32 clks)
{
	return ((UINT64)clks * (UINT64)BV_MCLK_FRAME) / (UINT64)(UINT32)bvFrameCycles;
}
static inline UINT32 BvFrameMclkNow()
{
	INT32 cyc = Sh2TotalCycles();
	const INT32 fc = bvFrameCycles;
	while (cyc < 0) cyc += fc;
	while (cyc >= fc) cyc -= fc;
	return (UINT32)(((UINT64)(UINT32)cyc * (UINT64)BV_MCLK_FRAME) / (UINT64)(UINT32)fc);
}
static inline UINT16 BvCrtcV()
{
	const UINT32 line = BvFrameMclkNow() / BV_MCLK_LINE;
	return (UINT16)((245u + line) % 264u);
}
static inline UINT16 BvCrtcPins()
{
	const UINT32 mclk = BvFrameMclkNow();
	const UINT32 line = mclk / BV_MCLK_LINE;           /* 0..39 = VBlank (VBL=40); 40..263 = Active (224 lines) */
	if (line < 40u) return 0x0013u;                    /* VBlank: /VBLANK bits 3:2 low -> exact silicon 0x0013 */
	/* T-1473 (Coin-Op 95682A-2 PCB pp. 11-12 + sfiii3nr1 screen_window_tbl):
	 *  384-px (8.590909 MHz = MCLK/5, 546 px):   HBP 345, Active 1920 [345..2265) 70.33%, HFP 213, HSync 252 [2478..2730)
	 *  496-px (10.738636 MHz = MCLK/4, 682.5 px): HBP 293, Active 1984 [293..2277) 72.67%, HFP 243, HSync 210 [2520..2730) */
	const UINT32 lclk = mclk % BV_MCLK_LINE;
	const UINT32 act0 = (cps3_gfx_width == 496) ? 293u  : 345u;
	const UINT32 act1 = (cps3_gfx_width == 496) ? 2277u : 2265u;
	const UINT32 hsy0 = (cps3_gfx_width == 496) ? 2520u : 2478u;
	const UINT16 hsync_n = (lclk >= hsy0) ? 0u : 0x02u;
	const UINT16 hbl_n   = (lclk >= act0 && lclk < act1) ? 0x01u : 0u;
	return (UINT16)(0x1Cu | hsync_n | hbl_n);
}

/* (12-24, T-1210) THE PICTURE CHECK, a diagnostic: INFINITE_CPS3_PICTURE_CHECK=FILE. What in each picture other emulators draw
 * another way than a real board does (the rules of probe 2b's films, T-1198 / T-1203 / T-1212), counted, so that a gate can
 * read whether the game keeps clear of it. Off by default; nothing emulated reads it and no state holds it. While it is on,
 * EVERY emulated frame is composed and gets its line, shown or not (so also under Lua's turbo).
 * One line a frame:
 *   F frame zoom off A/a pen B/b blend C/c line L:P@Y/R [L:P@Y/R ...]
 *     frame  nCurrentFrame;  zoom  the whole-picture zoom, hexadecimal (40 = 1 : 1)
 *     A      records of several tiles whose first tile is no multiple of their tile count (tile 0 left out);
 *            a  those of them with a pixel's place in the picture
 *     B      pixels of six-bit map cells whose pen is over 63 (a board draws pen AND 63);
 *            b  six-bit records with such a pen in their tiles (what a board draws there is NOT measured)
 *     C      pixels of six-bit blends over a colour index with any of bits 13-16 set;
 *            c  those where 'replace' (a board) and 'or' (other emulators) give another index
 *     L:P@Y/R  for every number L of tilemap layers on a line: the fullest such line of the picture, P its sprite pixels (the
 *            drawn width of every record on it, clipped or not, blended or not), Y its scene line, R its records. A board stops
 *            drawing a line's sprites after a count that is NOT known; seen (12-24): cut at 1,952-1,968 with two layers, whole at 2,384
 *            with one, whole at 3,840 and cut at 7,680 with none. This client draws every line whole.
 * and once a run for every new thing (frame = where it was first seen):
 *   O frame tile N size-word list-word-1 list-word-2 record-word-0 record-word-1      a record off its multiple (N tiles)
 *   P frame tile colour     a six-bit map cell with a pen over 63;     Q frame tile size-word   a six-bit record with one
 *   B frame pen under pixels   a six-bit blend whose pen does not cover the index's bits 13-16 (under) */
static FILE *pkFile = NULL;
static UINT32 pkBl[16][16];                   /* six-bit blend pixels by bits 13-16 of the index underneath and by the pen */
static UINT32 pkPen, pkOff, pkOffIn, pkRecPen;
static INT32 pkW[512], pkR[512]; static UINT8 pkL[512];
static UINT32 pkSeen[4096]; static UINT8 pkBSeen[16][16];

static void PkInit()
{
	const char *e = getenv("INFINITE_CPS3_PICTURE_CHECK");
	if (pkFile || !e || !*e) return;
	pkFile = fopen(e, "w");
	memset(pkBl, 0, sizeof pkBl);
	if (pkFile) fprintf(pkFile, "# INFINITE_CPS3_PICTURE_CHECK 1: F frame zoom off A/a pen B/b blend C/c line layers:pixels@scene line/records ..; O P Q B: cps3_board.h\n");
}

static void PkExit() { if (pkFile) { fclose(pkFile); pkFile = NULL; } }

static INT32 PkNew(UINT32 kind, UINT32 a, UINT32 b)
{
	const UINT32 key = ((a * 2654435761u) ^ (b * 40503u + kind * 97u)) | 1;
	for (UINT32 i = key >> 20, n = 0; n < 4096; i = (i + 1) & 4095, n++) {
		if (pkSeen[i] == key) return 0;
		if (!pkSeen[i]) { pkSeen[i] = key; return 1; }
	}
	return 0;
}

static void PkMapLine(INT32 line, INT32 layer) { if (line >= -19 && line < 512 - 19) pkL[line + 19] |= 1 << layer; }

static void PkMapPens(UINT32 tile, UINT32 colour, UINT32 pixels)
{
	if (!pixels) return;
	pkPen += pixels;
	if (pkFile && PkNew(1, tile, colour)) fprintf(pkFile, "P %u %04X %04X\n", (UINT32)nCurrentFrame, tile, colour);
}

static void PkRecord(const UINT32 *list, const UINT32 *rec, INT32 gscrollx, INT32 gscrolly)
{
	static const INT32 tiles[4] = { 8, 1, 2, 4 };
	const UINT32 v1 = rec[0], v2 = rec[1], v3 = rec[2], tile = v1 >> 17;
	const INT32 n = tiles[v3 & 3] * tiles[(v3 >> 2) & 3];
	INT32 w = ((v3 >> 16) & 127) + 1, h = ((v3 >> 24) & 127) + 1;
	const INT32 mid = (v3 & 0x0300) == 0x0300;
	INT32 x = ((list[1] >> 16) + (v2 >> 16) + gscrollx + (mid ? 1 - (w + 1) / 2 : 0)) & 0x3ff;
	INT32 y = (0x3ff - ((list[1] & 0x3ff) + (v2 & 0x3ff) + gscrolly) - (mid ? (h + 1) / 2 + 17 : 18)) & 0x3ff;
	if (x & 0x200) x -= 0x400;
	if (y & 0x200) y -= 0x400;
	if (n == 1) { w = ((w - 1) & 31) + 1; h = ((h - 1) & 31) + 1; }
	for (INT32 k = y < -19 ? 0 : y + 19; k < y + 19 + h && k < 512; k++) { pkW[k] += w; pkR[k]++; }
	if (tile && tile % n) {
		pkOff++;
		if (x <= cps3_gfx_max_x && x + w > 0 && y <= (bvZoomed ? bvRowS[223] : cps3_gfx_max_y) && y + h > (bvZoomed ? bvRowS[0] : 0)) pkOffIn++;
		if (PkNew(2, tile, v3)) fprintf(pkFile, "O %u %04X %d %08X %08X %08X %08X %08X\n", (UINT32)nCurrentFrame, tile, n, v3, list[1], list[2], v1, v2);
	}
	if (((list[2] & 0x40000000) ? (list[2] >> 25) : (v1 >> 9)) & 1) {
		const UINT8 *p = (const UINT8 *)RamCRam + (tile & ~(UINT32)(n - 1)) * 256;
		for (INT32 k = 0; k < n * 256; k++) if (p[k] > 63) {
			pkRecPen++;
			if (PkNew(3, tile, v3)) fprintf(pkFile, "Q %u %04X %08X\n", (UINT32)nCurrentFrame, tile, v3);
			break;
		}
	}
}

/* the picture is composed: its line, and everything set back for the next */
static void PkPicture(UINT32 zoom)
{
	UINT32 over = 0, differ = 0;
	for (UINT32 u = 1; u < 16; u++) for (UINT32 p = 1; p < 16; p++) {
		over += pkBl[u][p];
		if (!(u & ~p)) continue;
		differ += pkBl[u][p];
		if (pkBl[u][p] && !pkBSeen[u][p]) { pkBSeen[u][p] = 1; fprintf(pkFile, "B %u %u %X %u\n", (UINT32)nCurrentFrame, p, u, pkBl[u][p]); }
	}
	fprintf(pkFile, "F %u %02X off %u/%u pen %u/%u blend %u/%u line", (UINT32)nCurrentFrame, zoom, pkOff, pkOffIn, pkPen, pkRecPen, over, differ);
	for (INT32 l = 0; l <= 4; l++) {
		INT32 at = -1;
		for (INT32 p = 0; p <= cps3_gfx_max_y && p < 224; p++) {
			const INT32 k = (bvZoomed ? bvRowS[p] : p) + 19;
			const INT32 c = (pkL[k] & 1) + ((pkL[k] >> 1) & 1) + ((pkL[k] >> 2) & 1) + ((pkL[k] >> 3) & 1);
			if (c == l && (at < 0 || pkW[k] > pkW[at])) at = k;
		}
		if (at >= 0) fprintf(pkFile, " %d:%d@%d/%d", l, pkW[at], at - 19, pkR[at]);
	}
	fputc('\n', pkFile);
	pkOff = pkOffIn = pkPen = pkRecPen = 0;
	memset(pkBl, 0, sizeof pkBl); memset(pkW, 0, sizeof pkW); memset(pkR, 0, sizeof pkR); memset(pkL, 0, sizeof pkL);
}

static INT32 BvWanted()
{
	if (!Cps3BoardDriverWanted()) return 0;
	const char *e = getenv("INFINITE_CPS3_BOARD_VIDEO");
	return !(e && e[0] == '0' && !e[1]);
}

static void BvEarlyClear();
static void BvReset()
{
	memset(&bv, 0, sizeof bv);
	bv.version = BV_VERSION;
	memset(&bvq, 0, sizeof bvq);
	bvq.version = BV_VERSION;
	BvEarlyClear();
}

static inline UINT32 BvNow() { return Sh2GetBusCycles(); }

/* (12-24, T-1186) EARLY STATUS READS, a diagnostic. On a board the busy bits of 240C000C come up some time after the store
 * that starts a transfer: probe 2's test D6 (p2.c g_go, its film) read the status 8 clocks behind the start and again 35
 * clocks behind it (this model's clocks for that code, by INFINITE_CPS3_BOARD_TRACE): the colour bit stood in 8 of 16 first
 * reads, the art bit in 0 of 16, both in 16 of 16 second reads. This model raises a bit at once, so code that polls right
 * behind a start works here and may fall through its wait on a board (T-1185: wo_go / wo_back).
 * The rule: a read less than bvEarlyClk clocks after a start is EARLY. It is reported when the code USES the value: the
 * instructions really executed after it are followed (an interrupt's are left out) until one takes the register as an
 * operand, except a push of it: reported, with both addresses; or until one overwrites it: silent, counted only. A value
 * neither used nor overwritten in 64 instructions is reported as kept. So eight reads thrown away and a ninth, later one
 * tested (WO_DMA_WAIT) are silent, and a loop or a single test whose first read is early is not, though every read here
 * says busy. What it cannot see: a path that the running scene does not take.
 * On only while INFINITE_CPS3_BOARD_LOG names a file, and then only around a start (the core's instruction hook); nothing
 * emulated reads any of it and no state holds it.
 * INFINITE_CPS3_BUSY_RISE=N, for a proof only: a status read less than N clocks after a start does not show that start's
 * bit, as a board's may not; 0: a bit rises with its start (the model up to 0x20261225). Not set: the board's rise, below. */
static UINT32 bvEarlyClk[2] = { 19, 35 };         /* the soonest read that a board has shown to be good: colour, art (BvArt: 35 for a one-entry list, else 200: none is shown to be good) */
static INT32 bvErWant = 0;                    /* the board log is wanted */
static UINT32 bvErOn, bvErT0[2];              /* bit 0 a colour start, bit 1 an art start, less than the window ago; its clock */
static UINT32 bvErRegs, bvErPc, bvErUnused;   /* registers that hold an early read; the instruction being executed */
static struct { UINT32 pc, el, kind, val, sr, n; } bvEr[16];
static INT32 bvRiseFix = -1;                  /* INFINITE_CPS3_BUSY_RISE, -1: not set */
/* INFINITE_CPS3_BUSY_PHASE=N, for a proof only: N clocks are added to a start's clock before it is mixed (BvRise, BvHold), as if the
 * board had been switched on N clocks earlier. Every run from power-on starts at the same clock and so meets the same few
 * phases; a gate that asks what a board MAY do runs several N. Not set or 0: nothing changes. */
static UINT32 bvPhase = 0;
/* (12-25, T-1204) the clocks from a start to its busy bit. The board's reads bound it: colour <= 8 in about half of the starts
 * and never above 19; art above 8 always, <= 19 in 11 of 16, never above 35. What it waits for is not known (a slot of the
 * video side, most likely); a mixing of the start's own clock stands for that phase, so the same machine state gives the
 * same rise and nothing needs saving but the start's clock. */
static inline UINT32 BvRise(UINT32 t0, INT32 art)
{
	if (bvRiseFix >= 0) return (UINT32)bvRiseFix;
	return (art ? 11u : 3u) + (((t0 + bvPhase) * 2654435761u) >> 16) % 12u;
}

static UINT16 BvOpAt(UINT32 pc)
{
	const UINT8 *m = NULL;
	pc &= 0xc7ffffff;
	if (pc >= 0x06000000 && pc < 0x07000000) m = RomGame_D + (pc & 0xffffff);
	else if (pc >= 0x02000000 && pc < 0x02080000) m = RamMain + (pc & 0x7ffff);
	else if (pc >= 0xc0000000 && pc < 0xc0000400) m = RamC000_D + (pc & 0x3ff);
	if (!m) return 9;
#ifdef LSB_FIRST
	return *(const UINT16 *)((uintptr_t)m ^ 2);
#else
	return *(const UINT16 *)m;
#endif
}
static INT32 BvOpSets(UINT16 op)              /* the register an instruction overwrites without reading it, or -1 */
{
	const INT32 n = (op >> 8) & 15, d = op & 15;
	switch (op >> 12) {
	case 0: return (d == 2 || d == 10 || d >= 12 && d <= 14 || (op & 0xff) == 0x29) ? n : -1;
	case 5: case 6: case 9: case 13: case 14: return n;
	case 8: return (n == 4 || n == 5) ? 0 : -1;
	case 12: return (n >= 4 && n <= 7) ? 0 : -1;
	}
	return -1;
}
static void BvLogLine(INT32 kind, const char *fmt, ...);
static void BvEarlySay(INT32 k, UINT32 pc, UINT16 op, const char *how)
{
	static const char *const bit[2] = { "colour start (bit 2)", "art start (bit 4)" };
	const UINT32 other = bvEr[k].val & (bvEr[k].kind ? 2 : 4);
	BvLogLine(BVK_EARLY, "status %04X read at %08X, %u clocks after the %s; %s at %08X (%04X)%s", bvEr[k].val, bvEr[k].pc, bvEr[k].el,
	          bit[bvEr[k].kind], how, pc, op, other ? "; the other transfer's bit stood, a test of both bits would hold" : "");
}
static void BvEarlyHook(UINT32 pc)            /* before every instruction while a start is young or an early value alive */
{
	bvErPc = pc;
	if (bvErRegs) {
		const UINT16 op = BvOpAt(pc);
		const UINT32 uses = Sh2OpUses(op), sr = Sh2GetSR() & 0xf0;
		const INT32 set = BvOpSets(op);
		for (INT32 k = 0; k < 16; k++) {
			if (!(bvErRegs & (1u << k)) || sr > bvEr[k].sr) continue;           /* an interrupt's own instructions */
			if ((op & 0xff0f) == 0x2f06 && ((op >> 4) & 15) == k) continue;     /* kept on the stack */
			if (uses & (1u << k)) BvEarlySay(k, pc, op, "used");
			else if (set == k) bvErUnused++;
			else if (++bvEr[k].n < 64) continue;
			else BvEarlySay(k, pc, op, "still kept 64 instructions on");
			bvErRegs &= ~(1u << k);
		}
	}
	const UINT32 now = BvNow();
	for (INT32 i = 0; i < 2; i++) if ((bvErOn & (1u << i)) && now - bvErT0[i] >= bvEarlyClk[i]) bvErOn &= ~(1u << i);
	if (!bvErOn && !bvErRegs) Sh2SetInstructionHook(NULL);
}
static void BvEarlyClear() { if (bvErOn || bvErRegs) Sh2SetInstructionHook(NULL); bvErOn = bvErRegs = 0; }
static inline void BvEarlyStart(INT32 kind, UINT32 now)      /* a transfer starts: 0 colour, 1 art */
{
	if (!bvErWant) return;
	bvErT0[kind] = now;
	bvErOn |= 1u << kind;
	Sh2SetInstructionHook(BvEarlyHook);
}
static void BvEarlyRead(UINT32 now, UINT32 v)                 /* a status read while a start is young */
{
	for (INT32 i = 0; i < 2; i++) {
		if (!(bvErOn & (1u << i)) || now - bvErT0[i] >= bvEarlyClk[i]) continue;
		const UINT16 op = BvOpAt(bvErPc);
		INT32 k = (op & 0xff00) == 0x8500 ? 0 : ((op & 0xf00f) == 0x6001 || (op & 0xf00f) == 0x6005 || (op & 0xf00f) == 0x000d) ? (op >> 8) & 15 : -1;
		const INT32 at = k < 0 ? 0 : k;
		if (k < 0 && (bvErRegs & 1)) continue;
		bvEr[at].pc = bvErPc; bvEr[at].el = now - bvErT0[i]; bvEr[at].kind = i; bvEr[at].val = v;
		bvEr[at].sr = Sh2GetSR() & 0xf0; bvEr[at].n = 0;
		if (k < 0) { BvEarlySay(at, bvErPc, op, "by an instruction this check does not follow"); continue; }
		bvErRegs |= 1u << k;
	}
}
static inline INT32 BvReached(UINT32 now, UINT32 t) { return (INT32)(now - t) >= 0; }
/* B11 (T-1455): Unified 2,730-MCLK Colour DMA scanline schedule (30 MCLK/col active x 82 cols + 270 MCLK HSync pause
 * = 82.00 col/line, RMSE 4.99t -> 1.24t) + 264-scanline periodic start-hold wall at phi = 2,450 MCLK (p = 1.82e-6).
 * Runs strictly on the fixed 42.954545 MHz motherboard crystal domain (automatically scales for 25 & 24.576 MHz). */
static inline UINT32 BvLineU(UINT32 frame_mclk)
{
	const UINT32 ph = frame_mclk % BV_MCLK_LINE;
	return (ph >= BV_MCLK_HOLD_PHI) ? (ph - BV_MCLK_HOLD_PHI) : (ph + BV_MCLK_LINE - BV_MCLK_HOLD_PHI);
}
static inline UINT32 BvDurFromU(UINT32 startU, UINT32 n)
{
	if (n == 0u) return 24u;
	if (n > 0x40000u) n = 0x40000u;
	const UINT64 a0 = (startU < BV_MCLK_ACTIVE) ? (UINT64)startU : (UINT64)BV_MCLK_ACTIVE;
	const UINT64 a1 = a0 + (UINT64)n * (UINT64)BV_MCLK_COL;
	const UINT64 line1 = (a1 - 1ULL) / (UINT64)BV_MCLK_ACTIVE;
	const UINT64 u1    = ((a1 - 1ULL) % (UINT64)BV_MCLK_ACTIVE) + 1ULL;
	const UINT64 mclk  = line1 * (UINT64)BV_MCLK_LINE + u1 - (UINT64)startU;
	return 24u + BvMclkToCpu(mclk);
}
static inline UINT32 BvHold(UINT32 t0, UINT32 *outStartU)
{
	/* T-1473: Deterministic 2,730-MCLK scanline-wall alignment (PRNG coin-flip removed).
	 * Aligns Colour DMA release to BV_MCLK_HOLD_PHI inside HSync, reproducing both fp05 p_dur
	 * and Coin-Op Section 2 1-scanline SPREAD (128-192 phi/8t) purely from scanline phase. */
	(void)t0;
	const UINT32 fm = BvFrameMclkNow();
	const UINT32 ph = (UINT32)(((UINT64)fm + BvCpuToMclk(bvPhase)) % (UINT64)BV_MCLK_LINE);
	const UINT32 wait_mclk = (ph <= BV_MCLK_HOLD_PHI) ? (BV_MCLK_HOLD_PHI - ph) : (BV_MCLK_LINE - ph + BV_MCLK_HOLD_PHI);
	*outStartU = 0u;
	return BvMclkToCpu(wait_mclk);
}
static inline UINT32 BvEnd() { return bv.t0 + bv.hold + BvDurFromU(bv.startU, bv.stop); }
static inline UINT32 BvLanded(UINT32 now)
{
	const UINT32 e = now - bv.t0;
	if (e <= bv.hold + 24u) return 0u;
	const UINT64 dmclk = BvCpuToMclk(e - bv.hold - 24u);
	const UINT64 t1 = (UINT64)bv.startU + dmclk;
	const UINT64 a0 = (bv.startU < BV_MCLK_ACTIVE) ? (UINT64)bv.startU : (UINT64)BV_MCLK_ACTIVE;
	const UINT64 l1 = t1 / (UINT64)BV_MCLK_LINE;
	const UINT64 u1 = t1 % (UINT64)BV_MCLK_LINE;
	const UINT64 a1 = l1 * (UINT64)BV_MCLK_ACTIVE + (u1 < (UINT64)BV_MCLK_ACTIVE ? u1 : (UINT64)BV_MCLK_ACTIVE);
	if (a1 <= a0) return 0u;
	UINT32 k = (UINT32)((a1 - a0) / (UINT64)BV_MCLK_COL);
	if (k > 0x40000u) k = 0x40000u;
	while (k > 0u && BvDurFromU(bv.startU, k) > e - bv.hold) k--;
	while (k < 0x40000u && BvDurFromU(bv.startU, k + 1u) <= e - bv.hold) k++;
	return k;
}
static inline UINT32 BvFade(UINT32 c, UINT32 f)
{
	if (!(f & 0x40)) return c;
	UINT32 l = f & 0x3f;
	return l < 0x20 ? (c * l) >> 5 : c + (((31 - c) * (l - 0x20)) >> 5);
}
static inline UINT32 BvLength() { return (paldma_length & 0xffff) | (bv.lenHi << 16); }
static inline INT32 BvArtBusy(UINT32 now) { return bv.artOn && !BvReached(now, bv.artEnd); }
/* T-1473 (Coin-Op Sec. 2 Tests 33-45): Sprite List DMA (0x040C0082 9->8), 1,024-entry cap @ 34.5 MCLK/entry
 * (20.08 clk/entry @ 25 MHz -> 2,604 phi/8t max), BUSY_SPR bit 0, no IRQ10, CPU Sprite-RAM read /RDY stall. */
static inline INT32 BvSprBusy(UINT32 now)
{
	if (!bv.sprOn) return 0;
	if (BvReached(now, bv.sprEnd)) { bv.sprOn = 0; return 0; }
	return 1;
}
static inline void BvSprStart(UINT32 entries)
{
	const UINT32 now = BvNow();
	if (BvSprBusy(now)) return;
	if (entries == 0u) return;
	if (entries > 1024u) entries = 1024u;
	/* Coin-Op Sec. 2 Tests 33-37: (651 - 9) phi/32t / 1024 = 20.06 clk/entry = 34.5 MCLK/entry, zero fixed wait. */
	const UINT64 mclk = ((UINT64)entries * 69ULL + 1ULL) / 2ULL;
	bv.sprEnd = now + BvMclkToCpu(mclk);
	bv.sprOn = 1;
}
static inline void BvSprStallCpu()
{
	if (!bv.sprOn) return;
	const UINT32 now = BvNow();
	if (BvReached(now, bv.sprEnd)) { bv.sprOn = 0; return; }
	const INT32 rem = (INT32)(bv.sprEnd - now);
	if (rem > 0) Sh2BurnCycles(rem);
	bv.sprOn = 0;
}
/* the picture path's question (pure: it never moves a transfer on) */
static inline INT32 BvBusyPure() { return bv.on || BvArtBusy(BvNow()); }

static void BvSchedule()
{
	UINT32 d = 0;
	INT32 p = 0;
	if (bv.on) { d = BvEnd(); p = 1; }
	if (bv.artOn && (!p || (INT32)(bv.artEnd - d) < 0)) { d = bv.artEnd; p = 1; }
	bv.due = d;
	bv.pend = p;
}

/* a colour of the transfer lands: stored as the earlier client's transfer stored it */
/* diagnostic (lane E, 12-17 night: the HUD faces, text palettes 0 and 16): pens 0-2 of those palettes, traced in the
 * board trace's window (stores, landings and reads, with clock and pc); nothing emulated reads it */
static inline INT32 BvFacePen(UINT32 idx) { return ((idx & ~0x100u) - 0x1FE00u) < 3u; }

static inline void BvStore(UINT32 dst, UINT32 c, UINT32 r, UINT32 g, UINT32 b)
{
	if (bvTrN && BvFacePen(dst) && BvTrOn()) BvTr("LAND %05X %04X (transfer dst %05X fade %08X)", dst, c & 0xffff, bv.dst, bv.fade);
#ifdef LSB_FIRST
	RamPal[dst ^ 1] = (UINT16)c;
#else
	RamPal[dst] = (UINT16)c;
#endif
	/* drawn as the CPU's own palette stores and the rebuild after a loaded state draw it (5 bits to 8 by repeating the
	 * top bits: 31 is full scale): the earlier DMA path's plain << 3 made a state load (and every runahead frame)
	 * brighten the transferred colours by up to 7 of 255 (12-17, lane E, G5) */
	Cps3CurPal[dst] = BurnHighCol((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2), 0);
}

static void BvAdvance(UINT32 now)
{
	if (!bv.on) return;
	const INT32 ended = BvReached(now, BvEnd());
	UINT32 k = ended ? bv.stop : BvLanded(now);          /* at its end time every colour has landed (no rounding gap) */
	if (k > bv.stop) k = bv.stop;
	const INT32 art_collide = BvArtBusy(now) && bvArtProg && bvq.head != bvq.tail;
	if (art_collide) BvArtLand(now);
	const UINT32 chr_w = (art_collide && bvq.head != bvq.tail)
	    ? (((bvq.cur ? bvq.cSrc : bvq.e[bvq.head % BVQ_N].src) + 0x400000u) >> 1) : 0u;
	const UINT16 *src = (const UINT16 *)RomUser;
	for (UINT32 i = bv.done; i < k; i++) {
		UINT32 pal_w = bv.src + i;
		UINT32 s = (chr_w ? ((pal_w | chr_w) - 0x200000u) : (pal_w - 0x200000u));
		if ((UINT64)s * 2 + 2 > (UINT64)cps3_data_rom_size) {
			if (chr_w) { s = pal_w - 0x200000u; }
			if ((UINT64)s * 2 + 2 > (UINT64)cps3_data_rom_size) {
				BvLogLine(BVK_SRC_END, "source %08X", s * 2);
				bv.stop = i;
				k = i;
				break;
			}
		}
		UINT32 c = src[s];
#ifdef LSB_FIRST
		c = ((c << 8) | (c >> 8)) & 0xffff;
#endif
		UINT32 r = c & 0x1f, g = (c >> 5) & 0x1f, b = (c >> 10) & 0x1f;
		if (bv.fade & 0x40400040) {
			r = BvFade(r, (bv.fade >> 16) & 0x7f);           /* A8 low byte: red */
			g = BvFade(g, (bv.fade >> 24) & 0x7f);           /* A8 high byte: green */
			b = BvFade(b, bv.fade & 0x7f);
			c = (c & 0x8000) | r | (g << 5) | (b << 10);
		}
		BvStore((bv.dst + i) & 0x1ffff, c, r, g, b);
	}
	if (k > bv.done) bv.done = k;
	if (bv.done >= bv.stop && (ended || BvReached(now, BvEnd()))) {
		if (bvTrN && BvTrOn()) BvTr("colour transfer ends (%u colours, dst %05X)", bv.stop, bv.dst);
		bv.on = 0;
		Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
	}
}

static void BvTick()
{
	UINT32 now = BvNow();
	BvSprBusy(now);
	BvAdvance(now);
	if (bvArtProg) BvArtLand(now);                   /* the art data landed by now: all of it at the list's end (E29) */
	if (bv.artOn && BvReached(now, bv.artEnd)) {
		bv.artOn = 0;
		Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
	}
	BvSchedule();
}

static UINT16 BvStatus()
{
	UINT32 now = BvNow();
	BvAdvance(now);
	if (bvArtProg) BvArtLand(now);                   /* a status read sees the art data landed by now (E29) */
	UINT16 v = (UINT16)((BvSprBusy(now) ? 1 : 0) | (bv.on ? 2 : 0) | (BvArtBusy(now) ? 4 : 0));
	if ((v & 2) && now - bv.t0 < BvRise(bv.t0, 0)) v &= ~2;        /* the bits rise late (L8) */
	if ((v & 4) && now - bv.artT0 < bv.artRise) v &= ~4;
	if (bvErOn) BvEarlyRead(now, v);                 /* diagnostic (the board log's EARLY STATUS), with what the code got */
	if (bvTrN && BvTrOn()) BvTrStatus(v);
	return v;
}

/* a length written while a transfer runs (AC, or AE without a start, or a start): the running one's end moves to the first
 * colour still to be written that lies at the new end's place in its page of 256, in that page or a later one; past the
 * last page it runs round the colour memory */
static void BvRestop(const char *why)
{
	const UINT32 l = BvLength(), old = bv.stop, z = (paldma_dest + l - 1) & 0x1ffff;
	UINT32 x = bv.dst + bv.done;
	x += (z - x) & 0xff;
	while (((x & 0x1ffff) >> 8) < (z >> 8)) x += 0x100;
	bv.stop = x - bv.dst + 1;
	const INT32 on = bv.stop > l && bv.stop > old;
	BvLogLine(on ? BVK_RUNON : BVK_COLLISION, "%s while a transfer runs (dst %05X, %u landed of %u; written now: dst %05X, %u colours): it now stops at "
	          "count %u, colour %05X%s; clock %d of the frame, started %d clocks before", why, bv.dst, bv.done, old, paldma_dest & 0x1ffff, l,
	          bv.stop, x & 0x1ffff, on ? " (runs on)" : "", Sh2TotalCycles(), (INT32)(BvNow() - bv.t0));
	BvSchedule();
	Sh2StopRun();
}

/* before a write to 040C00A0..AC is stored */
static inline void BvRegPre() { BvAdvance(BvNow()); }
/* after it is stored */
static void BvReg(UINT32 a)
{
	if (!bv.on) return;
	if (a == 0x040c00ac) BvRestop("length (AC) written");
	else if (a == 0x040c00a8 || a == 0x040c00aa)
		BvLogLine(BVK_FADE_RUNNING, "fade %08X (the running one keeps %08X)", paldma_fade, bv.fade);
}

/* a write to 040C00AE */
static void BvGo(UINT32 value)
{
	UINT32 now = BvNow();
	BvAdvance(now);
	if (bvTrN && BvTrOn()) BvTr("AE %04X: src %08X dst %05X len %u fade %08X; running %d (%u of %u)", value, paldma_source, paldma_dest,
	                            (paldma_length & 0xffff) | ((value & 1) << 16), paldma_fade, bv.on, bv.done, bv.stop);
	bv.lenHi = value & 1;
	if (!(value & 2)) { if (bv.on) BvRestop("AE written (no start)"); return; }
	if (bv.on) { BvRestop("START written"); return; }
	palette_dmas++;
	if (BvArtBusy(now)) BvLogLine(BVK_COL_ON_ART, "dst %05X, %u colours", paldma_dest, BvLength());
	if (bv.stop >= 1024 && bvLog) {          /* diagnostic: the previous transfer's end, by the model's law */
		const INT32 gap = (INT32)(now - BvEnd());
		if (gap >= 0 && gap < 8000 * (INT32)BV_CPT)
			BvLogLine(BVK_NEAR, "start %d ticks after the end of a %u-colour transfer (dst %05X); clock %d of the frame; "
			          "this one dst %05X, %u colours", gap / (INT32)BV_CPT, bv.stop, bv.dst, Sh2TotalCycles(), paldma_dest, BvLength());
	}
	bv.on = 1; bv.t0 = now; bv.hold = BvHold(now, &bv.startU); bv.src = paldma_source; bv.dst = paldma_dest; bv.fade = paldma_fade;
	bv.done = 0; bv.stop = BvLength();
	BvEarlyStart(0, now);
	if ((bv.fade & 0x40400040) && (((bv.fade >> 16) & 0x7f) != ((bv.fade >> 24) & 0x7f))) {
		static UINT32 seen[64]; static INT32 nseen;
		INT32 k = 0;
		while (k < nseen && seen[k] != bv.fade) k++;
		if (k == nseen && nseen < 64) {
			seen[nseen++] = bv.fade;
			BvLogLine(BVK_FADE_RG, "fade %08X (red %02X green %02X blue %02X), dst %05X, %u colours, source %08X", bv.fade,
			          (bv.fade >> 16) & 0x7f, (bv.fade >> 24) & 0x7f, bv.fade & 0x7f, bv.dst, bv.stop, bv.src);
		}
	}
	BvSchedule();
	Sh2StopRun();
}

/* an art upload list's time by bytes written, tenths of a tick, at the lab's points (c_dur: 1, 4, 16, 64 uploads of
 * 4 KB): the model's former 115 + 1,272.5 a 4 KB plus (board - client) of c_dur cold (board 1388 5205 20484 81627;
 * client 1420 5232 20502 81573, tr2); between the points linear, outside them at the nearest segment's rate */
static const UINT32 bvArtB[6] = { 0, 4096, 16384, 65536, 262144, 0x4000000u };
static const UINT32 bvArtT[6] = { 813, 13555, 51780, 204570, 816090, 816090u + (UINT32)(((UINT64)(0x4000000u - 262144u) * 12740u) / 4096u) };
static inline UINT32 BvArtDur(UINT32 bytes)          /* motherboard-domain clocks */
{
	INT32 i = 0;
	if (bytes > 0x4000000u) bytes = 0x4000000u;
	while (i < 4 && bytes > bvArtB[i + 1]) i++;
	const UINT64 t10 = bvArtT[i] + ((UINT64)(bytes - bvArtB[i]) * (bvArtT[i + 1] - bvArtT[i])) / (bvArtB[i + 1] - bvArtB[i]);
	const UINT32 std_clks = (UINT32)((t10 * BV_CPT) / 10u);
	return bvClock24 ? std_clks : (UINT32)(((UINT64)std_clks * 3125ULL + 1536ULL) / 3072ULL);
}

/* B9 (R2-2, T-1455): BUSY_ART rises unconditionally in 17..35 SH-2 clocks (0/102 @+8c, 1/6 @+19c, 11/18 @+30c, 96/96 @+35c).
 * Cold-cache proxy (bvArtReqs > 1 || c < 1300) removed: warm 1-entry lists can also fall through before +35c. */
static inline UINT32 BvArtRise(UINT32 t0)
{
	if (bvRiseFix >= 0) return (UINT32)bvRiseFix;
	return 17u + (((t0 + bvPhase) * 2654435761u) >> 16) % 19u;
}

/* the end of an art upload list (copied at once above; the board takes this long) */
static void BvArt()
{
	UINT32 now = BvNow();
	BvAdvance(now);
	if (bv.on) BvLogLine(BVK_ART_ON_COL, "%u bytes; colour transfer dst %05X at %u of %u", bv.artBytes, bv.dst, bv.done, bv.stop);
	UINT32 start = now;
	if (BvArtBusy(now)) { BvLogLine(BVK_ART_ON_ART, "%u bytes", bv.artBytes); start = bv.artEnd; }
	if (start == now) { bv.artT0 = now; bv.artRise = BvArtRise(now); }   /* onto a running one the bit stands already */
	bv.artEnd = start + BvArtDur(bv.artDurBytes ? bv.artDurBytes : bv.artBytes);
	bv.artOn = 1;
	bvEarlyClk[1] = 35;
	BvEarlyStart(1, now);
	if (bvArtProg) BvArtListSet(start);
	if (bvTrN && BvTrOn()) BvTr("art list %u bytes, ends in %u ticks", bv.artBytes, (bv.artEnd - now) / BV_CPT);
	if (bppFile && bv.artBytes)      /* the profile: one line a list (diagnostic) */
		fprintf(bppFile, "art %u clk %d reqs %u out %u src %u esc %u alt %u raw %u ticks %u wait %u\n", (UINT32)nCurrentFrame,
		        Sh2TotalCycles(), bvArtReqs, bv.artBytes, bvArtSrc, bvArtEsc, bvArtAlt, bvArtRaw, (bv.artEnd - start) / BV_CPT,
		        (start - now) / BV_CPT);
	bvArtReqs = bvArtSrc = bvArtEsc = bvArtAlt = bvArtRaw = 0;
	bv.artBytes = 0;
	bv.artDurBytes = 0;
	BvSchedule();
	Sh2StopRun();
}

/* (12-17, lane E) INFINITE_CPS3_PROFILE=FILE: where the board timing's clocks go inside each frame's work, the final
 * game's own work window, for any program of this game (hand-off 4, 12-17): it opens at the blank handler's FRC zero
 * and closes at the end of the scheduler's first full pass after it (Game_Task: the write of frame_pass_count
 * 02007F0C that raises it from 0, after the pass's reset to 0: every task of the frame dispatched once). fp05's stamp
 * stub (0207F298 from 060CB580-060CB5FF, the final probe's witness) is not needed; when it stores, its clocks from the
 * same opening are the line's last field (0 otherwise). A diagnostic, read-only to the game: host counters only.
 * FILE: one line a frame "frame scene clocks instr nfrc pc | 13 causes | 13 regions | stamp" (cps3_timing.h BP_* /
 * BR_*; nfrc = FRC writes after the window's first, pc = the PC of the second);
 * FILE.scenes: per scene the clocks by cause x region, rewritten at each change of scene. */
static Sh2BoardProfile bpp, bppAt;
static UINT32 bppCycAt;
static INT32 bppArmed;
static UINT32 bppFrcRead, bppFrcReadOk;
static UINT32 bppSinceDump;
static UINT64 bppD[256][4];                     /* per scene: FRC read -> FRC low write: count, sum, min, max clocks */
static UINT32 bppFrc, bppFrcPc;                /* FRC writes after the first in a window, the PC of the second */
static char bppName[512];
static UINT32 bppLastScene = 0xffffffff;
static UINT32 bppPassN;                        /* writes of frame_pass_count in the open window */
static char bppPend[1536];                      /* the last closed window's line, waiting for fp05's stamp */
static INT32 bppPendOn;
static UINT32 bppStamp;                         /* fp05's stamp in the open window: clocks from its opening */
static INT32 bppStampOn;
static void BvProfFlush(UINT32 stamp)
{
	if (bppPendOn && bppFile) fprintf(bppFile, "%s | %u\n", bppPend, stamp);
	bppPendOn = 0;
}
static UINT64 bppTxt[256][16], bppPalW[256][16];   /* per scene: CPU writes to text RAM / colour RAM by sixteenth of the frame */
struct BvSceneSum { UINT64 frames, clocks, instr, c[SH2_BP_CAUSES][SH2_BP_REGIONS], n[SH2_BP_CAUSES][SH2_BP_REGIONS]; };
static BvSceneSum bppScene[256];

static void BvProfDump()
{
	char n[530];
	snprintf(n, sizeof n, "%s.scenes", bppName);
	FILE *f = fopen(n, "w");
	if (!f) return;
	for (INT32 s = 0; s < 256; s++)
		if (bppD[s][0])
			fprintf(f, "frc read to frc write, scene %02X: n %llu mean %.2f min %llu max %llu clocks\n", s,
			        (unsigned long long)bppD[s][0], (double)bppD[s][1] / (double)bppD[s][0],
			        (unsigned long long)bppD[s][2], (unsigned long long)bppD[s][3]);
	for (INT32 s = 0; s < 256; s++)
		for (INT32 w = 0; w < 2; w++) {
			UINT64 *h = w ? bppPalW[s] : bppTxt[s], t = 0;
			for (INT32 b = 0; b < 16; b++) t += h[b];
			if (!t) continue;
			fprintf(f, "%s writes by sixteenth of the frame, scene %02X:", w ? "colour RAM" : "text RAM", s);
			for (INT32 b = 0; b < 16; b++) fprintf(f, " %llu", (unsigned long long)h[b]);
			fputc('\n', f);
		}
	for (INT32 s = 0; s < 256; s++) {
		BvSceneSum &z = bppScene[s];
		if (!z.frames) continue;
		fprintf(f, "scene %02X frames %llu clocks %llu instr %llu\n", s, (unsigned long long)z.frames,
		        (unsigned long long)z.clocks, (unsigned long long)z.instr);
		for (INT32 c = 0; c < SH2_BP_CAUSES; c++) {
			fprintf(f, " cause %2d", c);
			for (INT32 r = 0; r < SH2_BP_REGIONS; r++) fprintf(f, " %llu", (unsigned long long)z.c[c][r]);
			fputc('\n', f);
		}
		for (INT32 c = 0; c < SH2_BP_CAUSES; c++) {
			fprintf(f, " count %2d", c);
			for (INT32 r = 0; r < SH2_BP_REGIONS; r++) fprintf(f, " %llu", (unsigned long long)z.n[c][r]);
			fputc('\n', f);
		}
	}
	fclose(f);
}

static void BvProfWrite(UINT32 a, INT32 size)
{
	if (size > 0) {
		const UINT32 p = a & 0x07ffffff;
		const INT32 txt = p >= 0x05040000 && p < 0x05050000, pal = p >= 0x04080000 && p < 0x040c0000;
		if (txt || pal) {
#ifdef LSB_FIRST
			const UINT32 sc = *(UINT16 *)(RamMain + (0x7f2ba ^ 2)) & 0xff;
#else
			const UINT32 sc = *(UINT16 *)(RamMain + 0x7f2ba) & 0xff;
#endif
			INT32 b = (INT32)(((INT64)Sh2TotalCycles() * 16) / bvFrameCycles);
			if (b < 0) b = 0;
			if (b > 15) b = 15;
			(txt ? bppTxt : bppPalW)[sc][b]++;
		}
	}
	if ((a >> 29) == 7) {
		const UINT32 now = Sh2GetBusCycles();
		if (size < 0) { bppFrcRead = now; bppFrcReadOk = 1; return; }          // an FRC read
		if ((a & 0x1ff) == 0x13 && bppFrcReadOk && now - bppFrcRead < 4000) {   // FRC written soon after a read
			const UINT32 d = now - bppFrcRead;
#ifdef LSB_FIRST
			UINT64 *D = bppD[*(UINT16 *)(RamMain + (0x7f2ba ^ 2)) & 0xff];
#else
			UINT64 *D = bppD[*(UINT16 *)(RamMain + 0x7f2ba) & 0xff];
#endif
			D[0]++; D[1] += d; if (d < D[2] || D[0] == 1) D[2] = d; if (d > D[3]) D[3] = d;
		}
		if ((a & 0x1ff) == 0x13) bppFrcReadOk = 0;
		if ((a & 0x1ff) == 0x12) {
			// the window opens at the FIRST FRC write after a stamp (the blank handler's zero); later ones are counted
			if (!bppArmed) { BvProfFlush(0); bppAt = bpp; bppCycAt = Sh2GetBusCycles(); bppArmed = 1; bppFrc = 0; bppPassN = 0; bppStampOn = 0; }
			else if (bppFrc++ == 0) bppFrcPc = Sh2GetPC(0);
		}
		return;
	}
	if ((a & 0x1fffffff) == 0x0207f298 && size == 4) {
		// fp05's stamp stub (DISP_STUB 060CB580-060CB5FF; the witness in the blank handler writes FFFFFFFF to the same
		// word every blank): its clocks from the window's opening, the last field of the window's line
		const UINT32 spc = Sh2GetPC(0);
		if (spc >= 0x060cb580 && spc < 0x060cb600) {
			if (bppPendOn) BvProfFlush(Sh2GetBusCycles() - bppCycAt);                      // after the pass's end
			else if (bppArmed) { bppStamp = Sh2GetBusCycles() - bppCycAt; bppStampOn = 1; }   // before it
		}
		return;
	}
	if ((a & 0x1fffffff) != 0x02007f0c || size != 4 || !bppArmed) return;
	// the scheduler's pass count, before this store: the first write in the window is the pass's reset (or a late pass's
	// end), the first later one raising it from 0 ends the frame's first full pass
	const UINT32 old = *(UINT32 *)(RamMain + 0x7f0c);
	if (bppPassN++ == 0 || old != 0) return;
	bppArmed = 0;
	const UINT32 clocks = Sh2GetBusCycles() - bppCycAt;
	if (clocks > 0x40000000u) return;              // the bus clock restarted inside the window (a reboot): no frame
#ifdef LSB_FIRST
	const UINT32 scene = *(UINT16 *)(RamMain + (0x7f2ba ^ 2)) & 0xff;
#else
	const UINT32 scene = *(UINT16 *)(RamMain + 0x7f2ba) & 0xff;
#endif
	if (scene != bppLastScene) { if (bppLastScene != 0xffffffff) BvProfDump(); bppLastScene = scene; }
	UINT64 cause[SH2_BP_CAUSES] = { 0 }, region[SH2_BP_REGIONS] = { 0 };
	BvSceneSum &z = bppScene[scene];
	for (INT32 c = 0; c < SH2_BP_CAUSES; c++)
		for (INT32 r = 0; r < SH2_BP_REGIONS; r++) {
			UINT64 d = bpp.cycles[c][r] - bppAt.cycles[c][r];
			cause[c] += d; region[r] += d; z.c[c][r] += d;
			z.n[c][r] += bpp.count[c][r] - bppAt.count[c][r];
		}
	const UINT64 instr = bpp.instr - bppAt.instr;
	z.frames++; z.clocks += clocks; z.instr += instr;
	if (!bppFile) return;
	if (++bppSinceDump >= 1000) { bppSinceDump = 0; BvProfDump(); fflush(bppFile); }   // the process may end without an exit
	INT32 n = snprintf(bppPend, sizeof bppPend, "%u %02X %u %llu %u %08X |", (UINT32)nCurrentFrame, scene, clocks, (unsigned long long)instr, bppFrc, bppFrcPc);
	for (INT32 c = 0; c < SH2_BP_CAUSES && n < (INT32)sizeof bppPend - 32; c++) n += snprintf(bppPend + n, sizeof bppPend - n, " %llu", (unsigned long long)cause[c]);
	n += snprintf(bppPend + n, sizeof bppPend - n, " |");
	for (INT32 r = 0; r < SH2_BP_REGIONS && n < (INT32)sizeof bppPend - 32; r++) n += snprintf(bppPend + n, sizeof bppPend - n, " %llu", (unsigned long long)region[r]);
	bppPendOn = 1;
	if (bppStampOn) BvProfFlush(bppStamp);
}

static void BvProfInit()
{
	const char *p = getenv("INFINITE_CPS3_PROFILE");
	if (!p || !*p || bppFile) return;
	snprintf(bppName, sizeof bppName, "%s", p);
	bppFile = fopen(bppName, "w");
	memset(&bpp, 0, sizeof bpp);
	memset(bppScene, 0, sizeof bppScene);
	bppArmed = 0; bppLastScene = 0xffffffff;
	Sh2SetBoardProfile(&bpp, BvProfWrite);
}

/* CPU palette accesses (handler 4 maps reads and writes in board mode) */
static inline UINT16 BvPalWord(UINT32 o)
{
#ifdef LSB_FIRST
	return RamPal[(o >> 1) ^ 1] & 0x7fff;
#else
	return RamPal[o >> 1] & 0x7fff;
#endif
}

#endif
