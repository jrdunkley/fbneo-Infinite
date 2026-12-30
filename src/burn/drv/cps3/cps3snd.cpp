#include "cps3.h"
#include "sh2_intf.h"

// CPS-3 sound emulation by Philip Bennett

#define CPS3_VOICES		16

// Native clock and the driver's existing 59.59949 Hz frame cadence, as
// integers. Neither host sample rate nor sound-buffer availability is chip time.
// This corrects the inherited mixer arithmetic; it is not board calibration.
static const UINT64 CPS3_AUDIO_FRAME_NUM = 42954500ULL * 100000ULL;
static const UINT64 CPS3_AUDIO_FRAME_DEN = 3ULL * 384ULL * 5959949ULL;
static const UINT32 CPS3_AUDIO_VERSION = 0x20261014;

struct Cps3AudioState {
    UINT32 version;
    UINT32 reserved;
    UINT64 phase;
    INT16 history[2][2]; // native R/L samples, before host routing/gain
};
static Cps3AudioState cps3Audio;

typedef struct {
	UINT16 regs[16];
	UINT32 pos;
	UINT32 frac; // a full 16-bit step plus the retained 12-bit fraction
} cps3_voice;

typedef struct {
	cps3_voice voice[CPS3_VOICES];
	UINT16 key;   // the voices that play: what a read of 040E0200 returns
	UINT16 latch; // the word the CPU wrote there last: a voice starts on this word's 0 -> 1 edge (R3)

	// T-1473: 0x05000C02 3-wire serial audio switch (bit 0 DATA, bit 1 CLK rise, bit 2 LATCH rise; default 0xE8)
	// Bit 6=0 (0xA8): -53.6 dB mute; bit 4=1 (0xF8): TDA1306T 50/15 us de-emphasis IIR (fixed-point, x86==x64).
	UINT8 sw_prev;
	UINT8 sw_shift;
	UINT8 sw_latch;
	UINT8 sw_pad;
	INT32 deemph_x[2];
	INT32 deemph_y[2];

	UINT8 * rombase;
	
	double gain[2];
	INT32 output_dir[2];

} cps3snd_chip;

static cps3snd_chip * chip;

// (12-17, lane E) Board mode, lane A's rule (our notes), on
// when the driver's board model is on (cps3SndFrame each frame; other games and legacy timing keep the inherited model):
//  R1 the chip clears a voice's key bit when a one-shot reaches its end (fp05 lab n_end 0051 0029 0007 on the board);
//  R2 the chip runs in CPU time: every access to 040E0000-03FF first renders the voices up to the native sample due at
//     the CPU's cycle in this frame, n(c) = floor((phase + NUM c / T) / DEN), so a key read sees a drop at its sample
//     and a write acts from its sample; the frame's end renders the rest as before;
//  R3 (12-24, T-1186; replaces model 1) a voice starts on the 0 -> 1 edge of the word the CPU WROTE, not of the word a read
//     returns. The chip's own end of a one-shot clears the bit a read returns (R1), not the written one, so a 1 stored
//     again with no 0 stored between starts nothing: probe 2's film, test D23 (p2.c n_sound, n_key 0000 0000 0000: the
//     voice had ended and its bit read 0; 1 was stored again; one blank later the bit read 0). A written 0 silences the
//     voice and arms its next start. That 0 is mostly the driver's own read-modify-write for ANOTHER voice, which stores
//     back the 0 it read: after one, a tied note on an ended one-shot starts again, before one it stays silent. A bit that
//     the chip clears between the read and the write of such a pair is written 1 again and also starts nothing.
//     Board mode only, by construction: without R1 the chip never ends a voice's bit, so the written word and the read
//     word are one, and a 1 stored again onto an ended voice starts nothing there either (the silicon's answer already).
//  R4 the chip's sample address is 24 bits: the image offset (register - 0x400000) is taken modulo 16 MB (lab plays 4
//     and 5, at play 1 + 16 / 32 MB, sound as play 1 on the film). What the chip reads at image offsets 12-16 MB is
//     not measured (lane A row A2, OPEN);
//  R5 the chip steps (step + 1) / 4096 bytes a sample (film v render drift: 779 ppm at step 1280, 171 at 5749).
// (12-25, T-1204) Three more from probe 2b's two films (our notes, rows A1, A3-A5; the verifier's V4):
//  R6 between two source bytes the chip draws a straight line by the 12-bit fraction (at least 6 bits of it proven), at the
//     last byte before the end address to the byte AT the end address, in a loop too (there LIKELY);
//  R7 a loop keeps its overshoot: next place = loop + (place - end) (451.016 Hz on all four plays; dropped it is 450.197);
//  R8 the end is compared in 24 bits of the register's address: an end register of 1000000 (12 MB of the image) is an end
//     at once (n_end[13] 0 on all four images, no sound on the films; one address tried).
// Not modelled: the mix's ceiling at about 23,100 of 32,768 (whether it is the board's or the recording's is open).
// R1 and R2 are checked by the lab (n_end), R3 by probe 2's (n_key); R4 and R5 rest on lane A's film sound measures.
// INFINITE_CPS3_WAV=FILE (a diagnostic, any mode): the chip's native samples, int16 little-endian, interleaved left /
// right, 625 or 626 a frame (42,954,500 / 1,152 Hz at the 59.59949 Hz cadence), appended every frame; nothing else
// changes (lane A's G4 on the client).
// The partial frame is empty at every frame boundary (nothing more to save), and stays so: an access between two frames (a
// script, a cheat) renders nothing (sndLive). cps3SndReKeys counts the case of R3 a game means: 1 stored for a voice whose
// bit the CPU had last read as 0, with no 0 stored since it started (a debug count for the board log, not a switch).
static INT32 sndBoard = 0;
static UINT64 sndFrameCycles = 1;
static INT16 sndNative[632][2];
static INT32 sndDone = 0, sndOpen = 0, sndLive = 0;
static UINT16 sndLastRead = 0xffff;    // host only: the key word the CPU read last
UINT32 cps3SndReKeys = 0, cps3SndReKeyPc = 0, cps3SndReKeyVoices = 0;
static FILE *sndWav = NULL;
static INT32 sndWavTried = 0;
/* D10 / A6 (Probe 2c, 6.1x gain span): CPS3 board-internal symmetric brick-wall ceiling at ~23,150 (-3.02 dBFS = 32768/sqrt(2)).
 * Default 23170 in board mode; override with INFINITE_CPS3_SND_CEILING=0 (legacy 32767) or custom 1..32767. */
static INT32 sndCeiling = -1;
static INT32 sndMixBuf[632][2];
static inline INT32 SndGetCeiling()
{
	if (sndCeiling < 0) {
		const char *e = getenv("INFINITE_CPS3_SND_CEILING");
		if (e && *e) {
			INT32 v = atoi(e);
			sndCeiling = (v <= 0 || v > 32767) ? 32767 : v;
		} else {
			sndCeiling = 23170;
		}
	}
	return sndCeiling;
}

void cps3SndFrame(INT32 board, INT32 frameCycles)
{
	sndBoard = board;
	sndFrameCycles = frameCycles > 0 ? (UINT64)frameCycles : 1;
	sndLive = 1;
}

void cps3SndBoard(INT32 board) { sndBoard = board; }   // at the driver's start: a state may come before the first frame

static INT32 SndFrameCount() { return (INT32)((cps3Audio.phase + CPS3_AUDIO_FRAME_NUM) / CPS3_AUDIO_FRAME_DEN); }

static void SndOpen()
{
	if (sndOpen) return;
	memset(sndNative, 0, sizeof(sndNative));
	memcpy(sndNative, cps3Audio.history, sizeof(cps3Audio.history));
	sndDone = 0;
	sndOpen = 1;
}

// Board mode, R1 and R4-R8: addresses are the registers' own, 24 bits; the image lies 0x400000 below them.
static void SndRenderBoard(const INT8 *base, INT32 from, INT32 to)
{
	if (from >= to) return;
	const UINT32 M = 0xffffff;
	memset(&sndMixBuf[from], 0, (size_t)(to - from) * sizeof(sndMixBuf[0]));
	for (INT32 i = 0; i < CPS3_VOICES; i++) {
		if (!(chip->key & (1 << i))) continue;
		cps3_voice *v = &chip->voice[i];
		const UINT32 start = (v->regs[3] << 16) | v->regs[2], loop = (v->regs[9] << 16) | v->regs[7];
		const UINT32 end = ((v->regs[11] << 16) | v->regs[10]) & M;                        // R8
		UINT32 pos = v->pos, frac = v->frac;
		const INT32 left = (INT16)v->regs[15], right = (INT16)v->regs[14];
		for (INT32 j = from; j < to; j++) {
			pos += frac >> 12;
			frac &= 0xfff;
			UINT32 at = (start + pos) & M;
			if (at >= end) {
				if (!v->regs[5]) { chip->key &= ~(1 << i); break; }                            // R1: the bit a read returns; the written word stands (R3)
				pos = loop + (at - end) - start;                                               // R7
				at = (start + pos) & M;
			}
			const INT32 a = base[((at - 0x400000) & M) ^ 1], b = base[((at + 1 - 0x400000) & M) ^ 1];   // R4
			const INT64 sample = a * 4096 + (b - a) * (INT32)frac;                                // R6
			frac += v->regs[6] + 1u;                                                              // R5
			sndMixBuf[j][0] += (INT32)((sample * right) >> 20);
			sndMixBuf[j][1] += (INT32)((sample * left) >> 20);
		}
		v->pos = pos;
		v->frac = frac;
	}
	const INT32 ceil = SndGetCeiling();
	const INT32 sw_mute = !(chip->sw_latch & 0x40u);
	const INT32 sw_deemph = (chip->sw_latch & 0x10u) != 0;
	for (INT32 j = from; j < to; j++) {
		INT32 r = sndMixBuf[j][0], l = sndMixBuf[j][1];
		if (r > ceil) r = ceil; else if (r < -ceil) r = -ceil;
		if (l > ceil) l = ceil; else if (l < -ceil) l = -ceil;
		if (sw_deemph) {
			/* TDA1306T 50/15 us de-emphasis @ 37,286.93 Hz: b0=29362/65536, b1=-1644/65536, a1=37818/65536 */
			const INT32 yr = (INT32)(((INT64)29362 * r - (INT64)1644 * chip->deemph_x[0] + (INT64)37818 * chip->deemph_y[0]) >> 16);
			const INT32 yl = (INT32)(((INT64)29362 * l - (INT64)1644 * chip->deemph_x[1] + (INT64)37818 * chip->deemph_y[1]) >> 16);
			chip->deemph_x[0] = r; chip->deemph_y[0] = yr; r = yr;
			chip->deemph_x[1] = l; chip->deemph_y[1] = yl; l = yl;
		}
		if (sw_mute) {
			/* -53.6 dB attenuation (137 / 65536 = -53.60 dB, Coin-Op Sec. 5 Test 06 A8H) */
			r = (r * 137) >> 16;
			l = (l * 137) >> 16;
		}
		sndNative[j+2][0] = (INT16)r;
		sndNative[j+2][1] = (INT16)l;
	}
}

// native samples [from, to) of this frame into sndNative[j + 2]; voice state carries in pos / frac / key
static void SndRender(INT32 from, INT32 to)
{
	INT8 *base = (INT8 *)chip->rombase;
	if (sndBoard) { SndRenderBoard(base, from, to); return; }
	for (INT32 i = 0; i < CPS3_VOICES; i++) {
		if (!(chip->key & (1 << i))) continue;
		cps3_voice *v = &chip->voice[i];
		UINT32 start = ((v->regs[3] << 16) | v->regs[2]) - 0x400000;
		UINT32 end = ((v->regs[11] << 16) | v->regs[10]) - 0x400000;
		UINT32 loop = ((v->regs[9] << 16) | v->regs[7]) - 0x400000;
		UINT32 pos = v->pos, frac = v->frac;
		INT32 left = (INT16)v->regs[15], right = (INT16)v->regs[14];
		for (INT32 j = from; j < to; j++) {
			pos += frac >> 12;
			frac &= 0xfff;
			if (start + pos >= end) {
				if (v->regs[5]) pos = loop - start;
				else break; // the inherited model retains the key latch
			}
			INT32 sample = base[(start + pos) ^ 1];
			frac += v->regs[6];
			sndNative[j+2][0] = BURN_SND_CLIP(sndNative[j+2][0] + ((sample * right) >> 8));
			sndNative[j+2][1] = BURN_SND_CLIP(sndNative[j+2][1] + ((sample * left) >> 8));
		}
		v->pos = pos;
		v->frac = frac;
	}
}

// R2: render up to the sample due now
static void SndCatchUp()
{
	if (!sndBoard || !sndLive) return;
	SndOpen();
	INT64 c = Sh2TotalCycles();
	if (c < 0) c = 0;
	if ((UINT64)c > sndFrameCycles) c = (INT64)sndFrameCycles;
	INT32 n = (INT32)((cps3Audio.phase * sndFrameCycles + CPS3_AUDIO_FRAME_NUM * (UINT64)c) / (CPS3_AUDIO_FRAME_DEN * sndFrameCycles));
	const INT32 count = SndFrameCount();
	if (n > count) n = count;
	if (n > sndDone) { SndRender(sndDone, n); sndDone = n; }
}

UINT8 __fastcall cps3SndReadByte(UINT32 addr)
{
	addr &= 0x000003ff;
	SndCatchUp();
	bprintf(PRINT_NORMAL, _T("SND Attempt to read byte value of location %8x\n"), addr);
	return 0;
}

UINT16 __fastcall cps3SndReadWord(UINT32 addr)
{
	addr &= 0x000003ff;
	SndCatchUp();
	
	if (addr < 0x200)	{
		return chip->voice[addr >> 5].regs[(addr>>1) & 0xf];
	} else
	if (addr == 0x200)	{
		sndLastRead = chip->key;
		return chip->key;
	} else

	bprintf(PRINT_NORMAL, _T("SND Attempt to read word value of location %8x\n"), addr);
	return 0;
}

UINT32 __fastcall cps3SndReadLong(UINT32 addr)
{
	addr &= 0x000003ff;
	SndCatchUp();
	
	bprintf(PRINT_NORMAL, _T("SND Attempt to read long value of location %8x\n"), addr);
	return 0;
}

void __fastcall cps3SndWriteByte(UINT32 addr, UINT8 data)
{
	addr &= 0x000003ff;
	SndCatchUp();
	bprintf(PRINT_NORMAL, _T("SND Attempt to write byte value %2x to location %8x\n"), data, addr);
}

void __fastcall cps3SndWriteWord(UINT32 addr, UINT16 data)
{
	addr &= 0x000003ff;
	SndCatchUp();
	
	if (addr < 0x200) {
		chip->voice[addr >> 5].regs[(addr>>1) & 0xf] = data;
		//bprintf(PRINT_NORMAL, _T("SND Attempt to write word value %4x to Chip[%02d][%02d] %s\n"), data, addr >> 5, (addr>>2) & 7, (addr & 0x02) ? "lo" : "hi" );
	} else
	if (addr == 0x200) {
		const UINT16 on = data & ~chip->latch;                                                // R3: Key off -> Key on
		for (INT32 i = 0; i < CPS3_VOICES; i++) {
			if (on & (1 << i)) {
				chip->voice[i].frac = 0;
				chip->voice[i].pos = 0;
			}
		}
		const UINT16 again = data & chip->latch & ~chip->key & ~sndLastRead;                  // the log's case only
		if (again) { cps3SndReKeys++; cps3SndReKeyVoices = again; cps3SndReKeyPc = Sh2GetPC(0); }
		chip->key = (chip->key & data) | on;   // a 0 silences, an edge starts, a 1 that stood already changes nothing
		chip->latch = data;
	} else
		bprintf(PRINT_NORMAL, _T("SND Attempt to write word value %4x to location %8x\n"), data, addr);
	
}

void __fastcall cps3SndWriteLong(UINT32 addr, UINT32 data)
{
	//addr &= 0x000003ff;
	SndCatchUp();
	if (addr == 0x240e0210) return; // NOP (jojoba*)
	bprintf(PRINT_NORMAL, _T("SND Attempt to write long value %8x to location %8x\n"), data, addr);
}

void cps3SndWriteAudioSwitch(UINT16 data)
{
	if (!chip || !sndBoard) return;
	SndCatchUp();
	const UINT8 d = (UINT8)(data & 0xffu);
	if ((d & 2u) && !(chip->sw_prev & 2u)) {
		chip->sw_shift = (UINT8)((chip->sw_shift << 1) | (d & 1u));
	}
	if ((d & 4u) && !(chip->sw_prev & 4u)) {
		chip->sw_latch = chip->sw_shift;
	}
	chip->sw_prev = d;
}

INT32 cps3SndInit(UINT8 * sndrom)
{
	chip = (cps3snd_chip *)BurnMalloc( sizeof(cps3snd_chip) );
	if ( chip ) {
		memset( chip, 0, sizeof(cps3snd_chip) );
		chip->rombase = sndrom;
		chip->sw_latch = 0xe8;
		
        memset(&cps3Audio, 0, sizeof(cps3Audio));
        cps3Audio.version = CPS3_AUDIO_VERSION;

		chip->gain[BURN_SND_CPS3SND_ROUTE_1] = 1.00;
		chip->gain[BURN_SND_CPS3SND_ROUTE_2] = 1.00;
		chip->output_dir[BURN_SND_CPS3SND_ROUTE_1] = BURN_SND_ROUTE_LEFT;
		chip->output_dir[BURN_SND_CPS3SND_ROUTE_2] = BURN_SND_ROUTE_RIGHT;
		
		return 0;
	}
	return 1;
}

void cps3SndSetRoute(INT32 nIndex, double nVolume, INT32 nRouteDir)
{
	chip->gain[nIndex] = nVolume;
	chip->output_dir[nIndex] = nRouteDir;
}

void cps3SndReset()
{
    // The old reset retained voice registers. Preserve that behaviour and the
    // corresponding native phase/history; init starts a new power-on timeline.
    // (12-23, T-1146's class) Board mode: the voices end with the machine, as at power-on. Retained keys went on sounding
    // for as long as the button was held and up to the restarted game's first key write. The native sample clock and its
    // two filter samples run on: they are the host's timeline, not the machine's.
    if (sndBoard && chip) {
        memset(chip->voice, 0, sizeof(chip->voice));
        chip->key = chip->latch = 0;
        chip->sw_prev = 0;
        chip->sw_shift = 0;
        chip->sw_latch = 0xe8;
        chip->deemph_x[0] = chip->deemph_x[1] = 0;
        chip->deemph_y[0] = chip->deemph_y[1] = 0;
        sndLastRead = 0xffff;
    }
}

void cps3SndExit()
{
	BurnFree( chip );
	memset(&cps3Audio, 0, sizeof(cps3Audio));
}

UINT32 cps3SndStateVersion() { return chip ? CPS3_AUDIO_VERSION : 0; }
UINT32 cps3SndStateSize() { return sizeof(cps3Audio); }
bool cps3SndStateCompatible(const void *data, UINT32 size)
{
    if (!chip || !data || size != sizeof(cps3Audio)) return false;
    Cps3AudioState state;
    memcpy(&state, data, sizeof(state));
    return state.version == CPS3_AUDIO_VERSION && !state.reserved && state.phase < CPS3_AUDIO_FRAME_DEN;
}

void cps3SndUpdate()
{
    const UINT64 initial = cps3Audio.phase;
    const INT32 count = SndFrameCount();
    // At the fixed CPS3 cadence count is 625 or 626. Two historical samples
    // permit continuous causal linear interpolation across frame boundaries.
    SndOpen();
    SndRender(sndDone, count);
    cps3Audio.phase = (initial + CPS3_AUDIO_FRAME_NUM) % CPS3_AUDIO_FRAME_DEN;
    INT16 (*native)[2] = sndNative;
    sndOpen = sndDone = sndLive = 0;
    memcpy(cps3Audio.history, native + count, sizeof(cps3Audio.history));
    if (!sndWavTried) {
        sndWavTried = 1;
        const char *w = getenv("INFINITE_CPS3_WAV");
        if (w && *w) sndWav = fopen(w, "wb");
    }
    if (sndWav) {
        INT16 lr[626 * 2];
        for (INT32 j = 0; j < count; j++) { lr[2 * j] = native[j + 2][1]; lr[2 * j + 1] = native[j + 2][0]; }
        fwrite(lr, sizeof(INT16) * 2, count, sndWav);
        fflush(sndWav);
    }

    // Rendering is presentation only. Muted, rollback and runahead frames
    // above advance exactly the same native state, including filter history.
    if (!pBurnSoundOut || nBurnSoundLen <= 0) return;
    const UINT64 denominator = CPS3_AUDIO_FRAME_DEN * (UINT32)nBurnSoundLen;
    UINT64 at = initial * (UINT32)nBurnSoundLen;
    for (INT32 j = 0; j < nBurnSoundLen; j++, at += CPS3_AUDIO_FRAME_NUM) {
        const UINT32 index = (UINT32)(at / denominator);
        const UINT64 fraction = at % denominator;
        INT32 channel[2];
        for (INT32 c = 0; c < 2; c++) {
            const INT64 a = native[index][c], b = native[index+1][c];
            channel[c] = (INT32)(a + (b-a) * (INT64)fraction / (INT64)denominator);
        }
        INT32 left = 0, right = 0;
        for (INT32 route = 0; route < 2; route++) {
            INT32 value = (INT32)(channel[1-route] * chip->gain[route]);
            if (chip->output_dir[route] & BURN_SND_ROUTE_LEFT) left += value;
            if (chip->output_dir[route] & BURN_SND_ROUTE_RIGHT) right += value;
        }
        pBurnSoundOut[j*2] = BURN_SND_CLIP(right);
        pBurnSoundOut[j*2+1] = BURN_SND_CLIP(left);
    }
}

INT32 cps3SndScan(INT32 nAction)
{
	if (nAction & ACB_DRIVER_DATA) {
		
		SCAN_VAR( chip->voice );
		SCAN_VAR( chip->key );
		SCAN_VAR( cps3Audio );
		// board mode: the written key word is state of its own (R3). Elsewhere it equals the key word at every moment, and the
		// other games' states keep their 1.1 layout.
		if (sndBoard) {
			SCAN_VAR( chip->latch );
			SCAN_VAR( chip->sw_prev );
			SCAN_VAR( chip->sw_shift );
			SCAN_VAR( chip->sw_latch );
			SCAN_VAR( chip->deemph_x );
			SCAN_VAR( chip->deemph_y );
		}
		if (nAction & ACB_WRITE) {
			if (!sndBoard) chip->latch = chip->key;
			sndOpen = sndDone = 0;          // no partial frame crosses a load
			sndLastRead = 0xffff;           // the log's memory belongs to the timeline left
		}
	}
	return 0;
}

