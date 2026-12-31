/**********************************************************************

CPS3 Driver (preliminary)

Decryption by Andreas Naive

Driver by David Haywood
 with help from Tomasz Slanina and ElSemi

Sound emulation by Philip Bennett

SCSI code by ElSemi

Latest fixes by MetalliC

**********************************************************************

Port to FBA by OopsWare

**********************************************************************/

#include "cps3.h"
#include "sh2_intf.h"
#include "infinite_idle.h"

// Infinite defaults. 0 = stock suspension, 1 = suspend only when no task is ready, 2 = no
// suspension (spin), 3 = spin semantics with exact idle-period skips (sfiii3 990512 scheduler).
// Presentation: 0 = the sprite list and video registers latched by the VBlank sprite-list DMA (the ROM triggers it
// at 0613696C; MAME and upstream draw that copy, which reaches the screen one frame after the board shows it:
// our notes); 1 = Fightcade's live sprite RAM with the
// registers the previous handler wrote (board timing, layers one frame behind sprites); 2 = live sprite RAM with
// the registers the next VBlank handler will write, predicted from the ROM's RAM sources (board timing, matched
// layers; sfiii3nr1 only, other drivers fall back to 0). Display only: SprList is in every savestate either way.
// 3 = the board's next scan-out (T-0300): sprite RAM, the predicted registers and character RAM with the
// character batch the next VBlank handler starts before its latch (see Cps3PresentApplyBatch). sfiii3nr1
// always uses 3; modes 0-2 remain for other drivers and, through INFINITE_CPS3_PRESENT, for diagnostics.
INT32 nInfiniteCps3Speedhack = 3;
// FBneo Infinite uses the board-derived model by default for all CPS3 drivers.
// Unresolved physical timing limits are documented with the measured evidence.
INT32 nInfiniteCps3Timing = 1;
INT32 nInfiniteCps3ZeroFrame = 2;

static bool InfiniteCps3MaySuspend();
static void InfiniteCps3ConfigureIdle();
static InfiniteCps3Idle infiniteIdle;
static void InfiniteCps3Track(UINT32 pc);
static void InfiniteCps3Wake();

#define	BE_GFX		1
#define BE_GFX_CRAM 0   // do not touch!
//#define	FAST_BOOT	1
#define SPEED_HACK	1		// Default should be 1, if not FPS would drop.

static UINT8 *Mem = NULL, *MemEnd = NULL;
static UINT8 *RamStart, *RamEnd;

static UINT8 *RomBios;
static UINT8 *RomGame;
static UINT8 *RomGame_D;
static UINT8 *RomUser;

static UINT8 *RamMain;
static UINT32 *RamSpr;
static UINT32 *SprList;
static UINT16 *RamPal;

static UINT32 *RamCRam;

static UINT32 *RamSS;

static UINT32 *RamVReg;
static UINT32 *RamVRegBuf;
static UINT8 *Cps3PresentUndo;		// presentation 3: saved character RAM (display only, not in savestates)
static FILE *Cps3PresentLog;		// INFINITE_CPS3_PRESENT_LOG diagnostics (Cps3PresentHashes)
static INT32 Cps3PresentFrame, Cps3PresentLatched;
static void Cps3PresentLatchLog();

static UINT8 *RamC000;
static UINT8 *RamC000_D;

static UINT16 *EEPROM;

UINT16 *Cps3CurPal;
static UINT32 *RamScreen;

UINT8 cps3_reset = 0;
UINT8 cps3_palette_change = 0;

UINT32 cps3_key1, cps3_key2, cps3_isSpecial;
UINT32 cps3_bios_test_hack, cps3_game_test_hack;
UINT32 cps3_speedup_ram_address, cps3_speedup_code_address;
UINT8 cps3_dip;
UINT8 cps3_fake_dip;
UINT32 cps3_region_address, cps3_ncd_address;

static UINT32 cps3_data_rom_size;

UINT8 Cps3But1[16];
UINT8 Cps3But2[16];
UINT8 Cps3But3[16];

static UINT16 Cps3Input[4] = {0, 0, 0, 0};

static ClearOpposite<2, UINT16> clear_opposite;

static UINT32 ss_bank_base = 0;
static UINT32 ss_pal_base = 0;

static UINT32 cram_bank = 0;
static UINT16 cps3_current_eeprom_read = 0;
static UINT32 gfxflash_bank = 0;

static UINT32 paldma_source = 0;
static UINT32 paldma_dest = 0;
static UINT32 paldma_fade = 0;
static UINT32 paldma_length = 0;

static UINT32 chardma_source = 0;
static UINT32 chardma_table_address = 0;

static INT32 dma_timer = 0;
static UINT16 dma_status = 0;

static INT32 palette_dmas = 0; // debugging

static UINT16 spritelist_dma = 0;
static UINT16 spritelist_dma_prev = 0;

static INT32 cps_int10_cnt = 0;

static INT32 cps3_gfx_width, cps3_gfx_height;
static INT32 cps3_gfx_max_x, cps3_gfx_max_y;
// Board, whole-picture zoom z (T-1203): down the picture the zoom's origin lies above the picture, and the two line counters do not
// start together: picture row p shows sprite line floor((p + 19) z / 64) - 19 (panel 8 of probe 2b at five zooms, both films of 12-24)
// and stage line floor((p + 20) z / 64) - 20 (R's S4 at z = 34 hex, Standard 17542-17582: with the sprites' origin the stage's rows
// just past a step show the line below; 20 is also what the scroll adds to a line before it looks into the map). So in a zoomed
// picture RamScreen's rows are PICTURE rows, each with its own two lines; across, both start at column 0.
static INT32 bvZoomed = 0;
// T-1427 PV LINE. Board (C11, C20, T-1206; both films of probe 2b, 2,250 cut lines, each drawn here at every limit): a picture line fetches
// 156 tiles of 16 source pixels in the sprite list's order, 155 when three stage layers cross it; what comes later is not drawn, tile by
// tile, a record's columns from the left of the SCREEN (mirrored records too). A record costs its columns on every line it crosses (blended,
// stretched, off the picture alike), a stage layer that is on its width register + 1. About one line in ten stops one tile sooner on a board.
// T-1455 Panel 7 (A1-ref, 4/4 cold & warm across 2 boards): T_max(nlay) = 159 - nlay (0..4 TM: 159/158/157/156/155 whole, cut at 160-nlay).
#define LN_BOARD 159
static INT32 lnLimit = 0, lnLayCost = 1, lnTile[224], lnLays[224], lnCol = 0, lnN = 0, lnY = 0, lnH = 0;
static inline INT32 LnFull(INT32 row, INT32 col) { return lnLimit && (UINT32)row < 224 && lnTile[row] + col >= lnLimit - (lnLayCost ? lnLays[row] : 0); }
static INT16 bvRowS[224], bvRowM[224];

static INT32 nExtraCycles;

// -- AMD/Fujitsu 29F016 --------------------------------------------------

enum {
	FM_NORMAL,	// normal read/write
	FM_READID,	// read ID
	FM_READSTATUS,	// read status
	FM_WRITEPART1,	// first half of programming, awaiting second
	FM_CLEARPART1,	// first half of clear, awaiting second
	FM_SETMASTER,	// first half of set master lock, awaiting on/off
	FM_READAMDID1,	// part 1 of alt ID sequence
	FM_READAMDID2,	// part 2 of alt ID sequence
	FM_READAMDID3,	// part 3 of alt ID sequence
	FM_ERASEAMD1,	// part 1 of AMD erase sequence
	FM_ERASEAMD2,	// part 2 of AMD erase sequence
	FM_ERASEAMD3,	// part 3 of AMD erase sequence
	FM_ERASEAMD4,	// part 4 of AMD erase sequence
	FM_BYTEPROGRAM
};

typedef struct
{
	INT32 status;
	INT32 flash_mode;
	INT32 flash_master_lock;
} cps3_flash_chip;

static cps3_flash_chip main_flash;

void cps3_flash_init(cps3_flash_chip * chip/*, void *data*/)
{
	memset(chip, 0, sizeof(cps3_flash_chip));
	chip->status = 0x80;
	chip->flash_mode = FM_NORMAL;
	chip->flash_master_lock = 0;
}

UINT32 cps3_flash_read(cps3_flash_chip * chip, UINT32 addr)
{
	switch( chip->flash_mode ) {
	case FM_READAMDID3:
	case FM_READID:
		
		switch (addr & 0x7fffff) {
			case 0:	return 0x04040404;	//(c->maker_id << 0) | (c->maker_id << 8) | (c->maker_id << 16) | (c->maker_id << 24);
			case 4: return 0xadadadad;	//(c->device_id << 0) | (c->device_id << 8) | (c->device_id << 16) | (c->device_id << 24);
			case 8: return 0x00000000;
			//case 12: return (c->flash_master_lock) ? 0x01010101 : 0x00000000
		}
		return 0;

	case FM_ERASEAMD4:
		chip->status ^= ( 1 << 6 ) | ( 1 << 2 );
	case FM_READSTATUS:
		return (chip->status << 0) | (chip->status << 8) | (chip->status << 16) | (chip->status << 24);

	case FM_NORMAL:
	default:
		//
		return 0;
	}
}

void cps3_flash_write(cps3_flash_chip * chip, UINT32 addr, UINT32 data)
{
	bprintf(1, _T("FLASH to write long value %8x to location %8x\n"), data, addr);
	
	switch( chip->flash_mode )	{
	case FM_NORMAL:
	case FM_READSTATUS:
	case FM_READID:
	case FM_READAMDID3:
		switch( data & 0xff ) {
		case 0xf0:
		case 0xff: chip->flash_mode = FM_NORMAL;	break;
		case 0x90: chip->flash_mode = FM_READID;	break;
		case 0x40:
		case 0x10: chip->flash_mode = FM_WRITEPART1;break;
		case 0x50:	// clear status reg
			chip->status = 0x80;
			chip->flash_mode = FM_READSTATUS;
			break;
		case 0x20: chip->flash_mode = FM_CLEARPART1;break;
		case 0x60: chip->flash_mode = FM_SETMASTER;	break;
		case 0x70: chip->flash_mode = FM_READSTATUS;break;
		case 0xaa:	// AMD ID select part 1
			if ((addr & 0xffff) == (0x555 << 2))
				chip->flash_mode = FM_READAMDID1;
			break;
		default:
			//logerror( "Unknown flash mode byte %x\n", data & 0xff );
			//bprintf(1, _T("FLASH to write long value %8x to location %8x\n"), data, addr);
			break;
		}	
		break;
	case FM_READAMDID1:
		if ((addr & 0xffff) == (0x2aa <<2) && (data & 0xff) == 0x55 ) {
			chip->flash_mode = FM_READAMDID2;
		} else {
			//logerror( "unexpected %08x=%02x in FM_READAMDID1\n", address, data & 0xff );
			chip->flash_mode = FM_NORMAL;
		}
		break;
	case FM_READAMDID2:
		if ((addr & 0xffff) == (0x555<<2) && (data & 0xff) == 0x90) {
			chip->flash_mode = FM_READAMDID3;
		} else if((addr & 0xffff) == (0x555<<2) && (data & 0xff) == 0x80) {
			chip->flash_mode = FM_ERASEAMD1;
		} else if((addr & 0xffff) == (0x555<<2) && (data & 0xff) == 0xa0) {
			chip->flash_mode = FM_BYTEPROGRAM;
		} else if((addr & 0xffff) == (0x555<<2) && (data & 0xff) == 0xf0) {
			chip->flash_mode = FM_NORMAL;
		} else {
			// logerror( "unexpected %08x=%02x in FM_READAMDID2\n", address, data & 0xff );
			chip->flash_mode = FM_NORMAL;
		}
		break;				
	}
}

// ------------------------------------------------------------------------

static UINT16 rotate_left(UINT16 value, INT32 n)
{
   INT32 aux = value>>(16-n);
   return ((value<<n)|aux) & 0xffff;
}

static UINT16 rotxor(UINT16 val, UINT16 x)
{
	UINT16 res;
	res = val + rotate_left(val,2);
	res = rotate_left(res,4) ^ (res & (val ^ x));
	return res;
}

static UINT32 cps3_mask(UINT32 address, UINT32 key1, UINT32 key2)
{
	UINT16 val;
	address ^= key1;
	val = (address & 0xffff) ^ 0xffff;
	val = rotxor(val, key2 & 0xffff);
	val ^= (address >> 16) ^ 0xffff;
	val = rotxor(val, key2 >> 16);
	val ^= (address & 0xffff) ^ (key2 & 0xffff);
	return val | (val << 16);
}

static void cps3_decrypt_bios(void)
{
	UINT32 * coderegion = (UINT32 *)RomBios;
	for (INT32 i=0; i<0x20000; i+=4) {
		UINT32 xormask = cps3_mask(i, cps3_key1, cps3_key2);
		/* a bit of a hack, don't decrypt the FLASH commands which are transfered by SH2 DMA */
		if ( (i<0x1ff00) || (i>0x1ff6b) )
			coderegion[i/4] ^= xormask;
	}
}

static void cps3_decrypt_game(void)
{
	UINT32 * coderegion = (UINT32 *)RomGame;
	UINT32 * decrypt_coderegion = (UINT32 *)RomGame_D;
	
	for (INT32 i=0; i<0x1000000; i+=4) {
		UINT32 xormask = cps3_mask(i + 0x06000000, cps3_key1, cps3_key2);
		decrypt_coderegion[i/4] = coderegion[i/4] ^ xormask;
	}
}


// Unified CPS3 hardware model (CPU + video + sound): active by default for all CPS3 drivers
// (set INFINITE_CPS3_BOARD_ALL=0 to restrict to sfiii3nr1 only).
static INT32 Cps3BoardDriverWanted()
{
	if (nInfiniteCps3Timing != 1) return 0;
	const char *all = getenv("INFINITE_CPS3_BOARD_ALL");
	if (all && all[0] == '0' && !all[1])
		return !strcmp(BurnDrvGetTextA(DRV_NAME), "sfiii3nr1") ? 1 : 0;
	return 1;
}

#include "cram_tracking.h"
#include "cps3_board.h"

static INT32 last_normal_byte = 0;

static UINT32 process_byte( UINT8 real_byte, UINT32 destination, INT32 max_length )
{
	UINT8 * dest = (UINT8 *) RamCRam;
	//printf("process byte for destination %08x\n", destination);
	destination &= 0x7fffff;

	if (real_byte&0x40) {
		INT32 tranfercount = 0;
		//printf("Set RLE Mode\n");
		INT32 cps3_rle_length = (real_byte&0x3f)+1;
		//printf("RLE Operation (length %08x\n", cps3_rle_length );
		while (cps3_rle_length) {
#if BE_GFX_CRAM
			CramStoreByte(((destination+tranfercount)&0x7fffff), (last_normal_byte&0x3f), 1);
#else
			CramStoreByte(((destination+tranfercount)&0x7fffff)^3, (last_normal_byte&0x3f), 1);
#endif
			//cps3_char_ram_dirty[((destination+tranfercount)&0x7fffff)/0x100] = 1;
			//cps3_char_ram_is_dirty = 1;
			//printf("RLE WRite Byte %08x, %02x\n", destination+tranfercount, real_byte);

			tranfercount++;
			cps3_rle_length--;
			max_length--;
			if ((destination+tranfercount) > 0x7fffff)  return max_length;
	//      if (max_length==0) return max_length; // this is meant to abort the transfer if we exceed dest length,, not working
		}
		return tranfercount;
	} else {
		//printf("Write Normal Data\n");
#if BE_GFX_CRAM
		CramStoreByte((destination&0x7fffff), real_byte, 1);
#else
		CramStoreByte((destination&0x7fffff)^3, real_byte, 1);
#endif
		last_normal_byte = real_byte;
		//cps3_char_ram_dirty[(destination&0x7fffff)/0x100] = 1;
		//cps3_char_ram_is_dirty = 1;
		return 1;
	}
}

static void cps3_do_char_dma( UINT32 real_source, UINT32 real_destination, UINT32 real_length )
{
	UINT8 * sourcedata = RomUser;
	INT32 length_remaining = real_length;
	last_normal_byte = 0;
	while (length_remaining) {
		UINT8 current_byte = sourcedata[ real_source ];
		real_source++;
		bvChSrc++;

		if (current_byte & 0x80) {
			UINT8 real_byte;
			UINT32 length_processed;
			current_byte &= 0x7f;
			bvChEsc++;

			real_byte = sourcedata[ (chardma_table_address+current_byte*2+0) ];
			//if (real_byte&0x80) return;
			length_processed = process_byte( real_byte, real_destination, length_remaining );
			length_remaining -= length_processed; // subtract the number of bytes the operation has taken
			real_destination += length_processed; // add it onto the destination
			if (real_destination>0x7fffff) return;
			if (length_remaining<=0) return; // if we've expired, exit

			real_byte = sourcedata[ (chardma_table_address+current_byte*2+1) ];
			//if (real_byte&0x80) return;
			length_processed = process_byte( real_byte, real_destination, length_remaining );
			length_remaining -= length_processed; // subtract the number of bytes the operation has taken
			real_destination += length_processed; // add it onto the destination
			if (real_destination>0x7fffff) return;
			if (length_remaining<=0) return;  // if we've expired, exit
		} else {
			UINT32 length_processed;
			length_processed = process_byte( current_byte, real_destination, length_remaining );
			length_remaining -= length_processed; // subtract the number of bytes the operation has taken
			real_destination += length_processed; // add it onto the destination
			if (real_destination>0x7fffff) return;
			if (length_remaining<=0) return;  // if we've expired, exit
		}
	}
}

static UINT16 lastb;
static UINT16 lastb2;

static UINT32 ProcessByte8(UINT8 b, UINT32 dst_offset)
{
	UINT8 * destRAM = (UINT8 *) RamCRam;
 	INT32 l=0;

 	if(lastb==lastb2) {	//rle
 		INT32 rle=(b+1)&0xff;

 		for(INT32 i=0;i<rle;++i) {
#if BE_GFX_CRAM
			CramStoreByte((dst_offset&0x7fffff), lastb, 2);
#else
			CramStoreByte((dst_offset&0x7fffff)^3, lastb, 2);
#endif
			//cps3_char_ram_dirty[(dst_offset&0x7fffff)/0x100] = 1;
			//cps3_char_ram_is_dirty = 1;

			dst_offset++;
 			++l;
 		}
 		lastb2=0xffff;
 		return l;
 	} else {
 		lastb2=lastb;
 		lastb=b;
#if BE_GFX_CRAM
		CramStoreByte((dst_offset&0x7fffff), b, 2);
#else
		CramStoreByte((dst_offset&0x7fffff)^3, b, 2);
#endif
		//cps3_char_ram_dirty[(dst_offset&0x7fffff)/0x100] = 1;
		//cps3_char_ram_is_dirty = 1;
 		return 1;
 	}
}

static void cps3_do_alt_char_dma(UINT32 src, UINT32 real_dest, UINT32 real_length )
{
	UINT8 * px = RomUser;
	UINT32 start = real_dest;
	UINT32 ds = real_dest;

	lastb=0xfffe;
	lastb2=0xffff;

	while(1) {
		UINT8 ctrl=px[ src ];
 		++src;

		for(INT32 i=0;i<8;++i) {
			UINT8 p = px[ src ];

			if(ctrl&0x80) {
				UINT8 real_byte;
				p &= 0x7f;
				real_byte = px[ (chardma_table_address+p*2+0) ];
				ds += ProcessByte8(real_byte,ds);
				real_byte = px[ (chardma_table_address+p*2+1) ];
				ds += ProcessByte8(real_byte,ds);
 			} else {
 				ds += ProcessByte8(p,ds);
 			}
 			++src;
 			ctrl<<=1;

			if((ds-start)>=real_length)
				return;
 		}
	}
}

/* (12-17, lane E, E29) the art list's data over the upload's time (cps3_board.h, bvq): the decoders above, one source
 * byte at a time, resumable; the entry's bytes come out exactly as cps3_do_char_dma / cps3_do_alt_char_dma / the raw
 * copy write them at once (INFINITE_CPS3_ARTCHECK=FILE compares every list against them) */
static UINT8 *bvChk;                    /* the check: the list decoded at once into a copy (host only, never saved) */
static FILE *bvChkFile;
static UINT32 bvChkList = 0xffffffffu, bvChkLists, bvChkSkipped, bvChkBad;

static UINT32 BvArtBytesBy(UINT32 el, UINT32 total)   /* bytes of a list landed el clocks after its start */
{
	if (BvArtDur(total) <= el) return total;
	if (BvArtDur(0) > el) return 0;
	UINT32 lo = 0, hi = total;
	while (hi - lo > 1) { const UINT32 mid = lo + (hi - lo) / 2; if (BvArtDur(mid) <= el) lo = mid; else hi = mid; }
	return lo;
}

static INT32 BvArtStep(UINT32 idx, UINT32 want)        /* decode entry idx until want bytes are out; 1 = the entry ended */
{
	const UINT32 slot = idx % BVQ_N;
	const UINT32 src0 = bvq.e[slot].src, dst0 = bvq.e[slot].dst, len = bvq.e[slot].len, mode = bvq.e[slot].mode;
	const UINT32 table = bvq.e[slot].table;
	UINT8 *rom = RomUser;
	if (!bvq.cur) {
		bvq.cur = 1; bvq.cSrc = src0; bvq.cDst = dst0; bvq.cRem = len; bvq.cLnb = 0;
		bvq.cCtrl = 0; bvq.cBit = 8; bvq.cLastb = 0xfffe; bvq.cLastb2 = 0xffff;
	}
	INT32 done = 0;
	if (mode == 0x00400000) {
		const INT32 keep = last_normal_byte;
		last_normal_byte = (INT32)bvq.cLnb;
		INT32 rem = (INT32)bvq.cRem;
		UINT32 s = bvq.cSrc, d = bvq.cDst;
		while ((INT32)len - rem < (INT32)want) {
			if (!rem) { done = 1; break; }
			UINT8 cb = rom[s++];
			UINT32 lp;
			if (cb & 0x80) {
				cb &= 0x7f;
				lp = process_byte(rom[table + cb * 2 + 0], d, rem); rem -= lp; d += lp;
				if (d > 0x7fffff || rem <= 0) { done = 1; break; }
				lp = process_byte(rom[table + cb * 2 + 1], d, rem); rem -= lp; d += lp;
				if (d > 0x7fffff || rem <= 0) { done = 1; break; }
			} else {
				lp = process_byte(cb, d, rem); rem -= lp; d += lp;
				if (d > 0x7fffff || rem <= 0) { done = 1; break; }
			}
		}
		bvq.cRem = (UINT32)rem; bvq.cSrc = s; bvq.cDst = d; bvq.cLnb = (UINT32)last_normal_byte;
		last_normal_byte = keep;
	} else if (mode == 0x00600000) {
		const UINT16 k1 = lastb, k2 = lastb2;
		lastb = (UINT16)bvq.cLastb; lastb2 = (UINT16)bvq.cLastb2;
		UINT32 s = bvq.cSrc, ds = bvq.cDst, i = bvq.cBit;
		UINT8 ctrl = (UINT8)bvq.cCtrl;
		while (ds - dst0 < want) {
			if (i == 8) { ctrl = rom[s++]; i = 0; }
			UINT8 pb = rom[s];
			if (ctrl & 0x80) {
				pb &= 0x7f;
				ds += ProcessByte8(rom[table + pb * 2 + 0], ds);
				ds += ProcessByte8(rom[table + pb * 2 + 1], ds);
			} else ds += ProcessByte8(pb, ds);
			++s; ctrl <<= 1; i++;
			if (ds - dst0 >= len) { done = 1; break; }
		}
		bvq.cSrc = s; bvq.cDst = ds; bvq.cBit = i; bvq.cCtrl = ctrl; bvq.cLastb = lastb; bvq.cLastb2 = lastb2;
		lastb = k1; lastb2 = k2;
	} else if (mode == 0) {
		UINT32 j = len - bvq.cRem;
		while (j < want && j < len) { CramStoreByte(dst0 + j, rom[(src0 + j) ^ 3], 3); j++; }
		bvq.cRem = len - j;
		done = j >= len;
	} else done = 1;
	if (done) bvq.cur = 0;
	return done;
}

static void BvArtCheckEnd(UINT32 li)
{
	if (!bvChkFile || li != bvChkList) return;
	const UINT32 ls = li % BVQ_L;
	UINT32 bad = 0, bytes = 0;
	for (UINT32 idx = bvq.l[ls].first; idx != bvq.l[ls].end; idx++) {
		if (bvq.tail - idx > BVQ_N) continue;
		const UINT32 slot = idx % BVQ_N, d = bvq.e[slot].dst & 0x7fffff, n = bvq.e[slot].len;
		if (bvq.e[slot].mode != 0x00400000 && bvq.e[slot].mode != 0x00600000 && bvq.e[slot].mode != 0) continue;
		for (UINT32 j = 0; j < n && d + j < 0x800000; j++) if (bvChk[d + j] != ((UINT8 *)RamCRam)[d + j]) bad++;
		bytes += n;
	}
	bvChkLists++; bvChkBad += bad;
	fprintf(bvChkFile, "list %u frame %u bytes %u entries %u mismatched %u\n", li, (UINT32)nCurrentFrame, bytes,
	        bvq.l[ls].end - bvq.l[ls].first, bad);
	bvChkList = 0xffffffffu;
}

static void BvArtLand(UINT32 now)
{
	while (bvq.head != bvq.tail) {
		const UINT32 slot = bvq.head % BVQ_N, li = bvq.e[slot].list, ls = li % BVQ_L;
		if (!bvq.l[ls].set || !BvReached(now, bvq.l[ls].start)) return;
		const UINT32 k = BvArtBytesBy(now - bvq.l[ls].start, bvq.l[ls].total);
		if (k <= bvq.e[slot].base) return;
		UINT32 want = k - bvq.e[slot].base;
		if (want > bvq.e[slot].len) want = bvq.e[slot].len;
		if (!BvArtStep(bvq.head, want)) return;
		bvq.head++;
		if (bvq.head == bvq.l[ls].end) {
			bvq.lhead = li + 1; BvArtCheckEnd(li);
			if (bvTrN && BvTrOn()) BvTr("art list %u landed, %u bytes", li, bvq.l[ls].total);
		}
	}
}

static void BvArtForceHead()                  /* the queue is full: the oldest entry lands at once (diagnostic count) */
{
	const UINT32 slot = bvq.head % BVQ_N, li = bvq.e[slot].list, ls = li % BVQ_L;
	BvArtStep(bvq.head, bvq.e[slot].len);
	bvq.head++; bvq.forced++;
	if (bvq.head == bvq.l[ls].end) { bvq.lhead = li + 1; BvArtCheckEnd(li); }
}

static void BvArtQueue(UINT32 mode, UINT32 src, UINT32 dst, UINT32 len)
{
	if (mode == 0x00800000) { chardma_table_address = src; return; }
	if (!bvq.open) {
		while (bvq.ltail - bvq.lhead >= BVQ_L - 1 && bvq.head != bvq.tail) BvArtForceHead();
		const UINT32 ls = bvq.ltail % BVQ_L;
		bvq.l[ls].start = 0; bvq.l[ls].total = 0; bvq.l[ls].first = bvq.tail; bvq.l[ls].end = bvq.tail; bvq.l[ls].set = 0;
		bvq.ltail++; bvq.open = 1;
	}
	while (bvq.tail - bvq.head >= BVQ_N) BvArtForceHead();
	const UINT32 li = bvq.ltail - 1, ls = li % BVQ_L, slot = bvq.tail % BVQ_N;
	bvq.e[slot].src = src; bvq.e[slot].dst = dst; bvq.e[slot].len = len; bvq.e[slot].mode = mode;
	bvq.e[slot].table = chardma_table_address; bvq.e[slot].base = bvq.l[ls].total; bvq.e[slot].list = li;
	bvq.tail++;
	bvq.l[ls].total += len; bvq.l[ls].end = bvq.tail;
}

static void BvArtListSet(UINT32 start)        /* the walk reached the list's end (BvArt): its start is known */
{
	if (!bvq.open) return;
	const UINT32 li = bvq.ltail - 1, ls = li % BVQ_L;
	bvq.l[ls].start = start; bvq.l[ls].set = 1; bvq.open = 0;
	if (bvChkFile) {                          /* the check: this list at once into a copy, only when it is the only one waiting */
		if (bvq.lhead != li || bvq.head != bvq.l[ls].first || bvq.cur || bvChkList != 0xffffffffu) { bvChkSkipped++; return; }
		if (!bvChk) bvChk = (UINT8 *)malloc(0x800000);
		if (!bvChk) return;
		memcpy(bvChk, RamCRam, 0x800000);
		UINT32 *keepRam = RamCRam; const bool keepTr = cramTrackingActive;
		const UINT32 keepTable = chardma_table_address; const INT32 keepN = last_normal_byte; const UINT16 k1 = lastb, k2 = lastb2;
		RamCRam = (UINT32 *)bvChk; cramTrackingActive = false;
		for (UINT32 idx = bvq.l[ls].first; idx != bvq.l[ls].end; idx++) {
			const UINT32 slot = idx % BVQ_N;
			chardma_table_address = bvq.e[slot].table;
			if (bvq.e[slot].mode == 0x00400000) cps3_do_char_dma(bvq.e[slot].src, bvq.e[slot].dst, bvq.e[slot].len);
			else if (bvq.e[slot].mode == 0x00600000) cps3_do_alt_char_dma(bvq.e[slot].src, bvq.e[slot].dst, bvq.e[slot].len);
			else if (bvq.e[slot].mode == 0)
				for (UINT32 j = 0; j < bvq.e[slot].len; j++) bvChk[bvq.e[slot].dst + j] = RomUser[(bvq.e[slot].src + j) ^ 3];
		}
		RamCRam = keepRam; cramTrackingActive = keepTr;
		chardma_table_address = keepTable; last_normal_byte = keepN; lastb = k1; lastb2 = k2;
		bvChkList = li;
	}
}

static void cps3_process_character_dma(UINT32 address)
{
	if (bvOn && bvArtProg) BvArtLand(BvNow());   // earlier lists' data up to now, before this list's
	bvArtReqs = 0;                               // this list's own requests: BvArt asks for their number (T-1427)
	for (INT32 i=0; i<0x1000; i+=3) {
		UINT32 dat1 = RamCRam[i+0+(address)];
		UINT32 dat2 = RamCRam[i+1+(address)];
		UINT32 dat3 = RamCRam[i+2+(address)];
		UINT32 real_source      = (dat3<<1)-0x400000;
		UINT32 real_destination =  dat2<<3;
		UINT32 real_length      = (((dat1&0x001fffff)+1)<<3);
		
		if (dat1==0x01000000) { if (bvOn) BvArt(); break; }	// end of list marker
		
		if (bvOn && (dat1 & 0x00e00000) != 0x00800000) {
			const UINT32 mode = dat1 & 0x00e00000;
			bv.artBytes += real_length;
			bv.artDurBytes += (mode == 0x00600000) ? ((real_length * 132u) / 100u) : real_length;
			if (mode == 0x00600000) bvArtAlt += real_length;
			else if (mode == 0x00000000) bvArtRaw += real_length;
			bvArtReqs++;
		}
		if (bvOn && bvArtProg) { BvArtQueue(dat1 & 0x00e00000, real_source, real_destination, real_length); continue; }
		const UINT32 bvS0 = bvChSrc, bvE0 = bvChEsc;
		switch ( dat1 & 0x00e00000 ) {
		case 0x00800000:
			chardma_table_address = real_source;
			if (!bvOn) Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
			break;
		case 0x00400000:
			cps3_do_char_dma( real_source, real_destination, real_length );
			bvArtSrc += bvChSrc - bvS0; bvArtEsc += bvChEsc - bvE0;
			if (!bvOn) Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
			break;
		case 0x00600000:
			//bprintf(PRINT_NORMAL, _T("Character DMA (alt) start %08x to %08x with %d\n"), real_source, real_destination, real_length);
			/* 8bpp DMA decompression
			   - this is used on SFIII NG Sean's Stage ONLY */
			cps3_do_alt_char_dma( real_source, real_destination, real_length );
			bvArtAlt += real_length;
			if (!bvOn) Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
			break;
		case 0x00000000:
			// Red Earth need this. 8192 byte trans to 0x00003000 (from 0x007ec000???)
			// seems some stars(6bit alpha) without compress
			//bprintf(PRINT_NORMAL, _T("Character DMA (redearth) start %08x to %08x with %d\n"), real_source, real_destination, real_length);

			//memcpy( (UINT8 *)RamCRam + real_destination, RomUser + real_source, real_length );
			for (INT32 j = 0; j < real_length; j++)
				CramStoreByte(real_destination + j, RomUser[(real_source + j) ^ 3], 3);
			bvArtRaw += real_length;
			if (!bvOn) Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
			break;
		default:
			bprintf(PRINT_NORMAL, _T("Character DMA Unknown DMA List Command Type %08x\n"), dat1);
		}
	}
}

static INT32 MemIndex()
{
	UINT8 *Next; Next = Mem;
	RomBios 	= Next; Next += 0x0080000;

	RomUser		= Next; Next += cps3_data_rom_size;	// 0x5000000;
	
	RomGame 	= Next; Next += 0x1000000;
	RomGame_D 	= Next; Next += 0x1000000;

	RamStart	= Next;
	
	RamC000		= Next; Next += 0x0000400;
	RamC000_D	= Next; Next += 0x0000400;

	RamMain		= Next; Next += 0x0080000;

	RamPal		= (UINT16 *) Next; Next += 0x0020000 * sizeof(UINT16);
	RamSpr		= (UINT32 *) Next; Next += (0x0080000/4) * sizeof(UINT32);
	SprList		= (UINT32 *) Next; Next += (0x0080000/4) * sizeof(UINT32);

	RamCRam		= (UINT32 *) Next; Next += 0x0200000 * sizeof(UINT32);
	RamSS		= (UINT32 *) Next; Next += 0x0004000 * sizeof(UINT32);
	
	RamVReg		= (UINT32 *) Next; Next += 0x0000040 * sizeof(UINT32);
	RamVRegBuf  = (UINT32 *) Next; Next += 0x0000040 * sizeof(UINT32);

	RamEnd		= Next;
	
	EEPROM		= (UINT16 *) Next; Next += 0x0000100 * sizeof(UINT16);
	
	Cps3CurPal  = (UINT16 *) Next; Next += 0x020002 * sizeof(UINT16); // iq_132 - layer disable, +1 to keep things aligned
	RamScreen	= (UINT32 *) Next; Next += (512 * 2) * (224 * 2 + 32) * sizeof(UINT32);

	MemEnd		= Next;
	return 0;
}

// DL-2829 CCU / bus readbacks observed on real 95682A-2 silicon (do not hang /RDY).
static inline INT32 BvCcuReadLong(UINT32 a, UINT32 *out)
{
	switch (a) {
	case 0x07ff0000: *out = 0x03000904u; return 1;
	case 0x07ff0004: *out = 0xb6010038u; return 1;
	case 0x07ff0008: *out = 0xe0000000u; return 1;
	case 0x07ff000c: *out = 0x01050030u; return 1;
	case 0x07ff0048: *out = 0x00000000u; return 1;
	case 0x05150000: *out = 0xffffffffu; return 1;
	default: return 0;
	}
}

// Live M32' Rev01B PPU registers (0x040C0000..00FF): V-counter (+00), sync/blank pins (+0A),
// DMA status (+0C) mirrored x8 across 00..7F, and ASCII "M32' Rev01B   \r\n" mirrored x4 across 80..BF.
static inline INT32 BvPpuRegReadWord(UINT32 a, UINT16 *out)
{
	if (a < 0x040c0000 || a >= 0x040c0100) return 0;
	if (a >= 0x040c0080 && a < 0x040c00c0) {
		static const UINT16 kRev[8] = { 0x4D33, 0x3227, 0x2052, 0x6576, 0x3031, 0x4220, 0x2020, 0x0D0A };
		*out = kRev[(a & 0x0e) >> 1];
		return 1;
	}
	if (a < 0x040c0080) {
		switch (a & 0x0e) {
		case 0x00: *out = BvCrtcV(); return 1;
		case 0x0a: *out = BvCrtcPins(); return 1;
		case 0x0c: *out = BvStatus(); return 1;
		default:   *out = 0; return 1;
		}
	}
	*out = 0;
	return 1;
}

UINT8 __fastcall cps3ReadByte(UINT32 addr)
{
	const UINT32 raw = addr;
	if (bvOn && !BvAddrIsHighUnmapped(raw)) {
		const UINT32 m = raw & 0xc7ffffff;
		UINT16 ppu;
		if (BvPpuRegReadWord(m & ~1u, &ppu)) return (m & 1u) ? (UINT8)(ppu & 0xffu) : (UINT8)(ppu >> 8);
		if (m >= 0x05050000 && m < 0x05050080) return (m & 1) ? 0x00 : 0xff;
		UINT32 ccu;
		if (BvCcuReadLong(m & ~3u, &ccu)) return (UINT8)(ccu >> (24 - 8 * (m & 3u)));
	}
	if (bvOn) BvUnmappedRead(raw, 8);
	return 0;
}

UINT16 __fastcall cps3ReadWord(UINT32 addr)
{
	const UINT32 raw = addr;
	if (bvOn && BvAddrIsHighUnmapped(raw)) { BvUnmappedRead(raw, 16); return 0; }
	addr &= 0xc7ffffff;

	if (bvOn) {
		UINT16 ppu;
		if (BvPpuRegReadWord(addr, &ppu)) return ppu;
	}
	// T-1473 (Coin-Op Page 22 04 REG READ): SSU text registers 0x05050000..007F read back 0xFF00 on real silicon.
	if (bvOn && addr >= 0x05050000 && addr < 0x05050080) return 0xff00;
	if (bvOn) {
		UINT32 ccu;
		if (BvCcuReadLong(addr & ~3u, &ccu)) return (addr & 2u) ? (UINT16)(ccu & 0xffffu) : (UINT16)(ccu >> 16);
	}
	
	switch (addr) {
	case 0x040c0000:
	case 0x040c0002:
	case 0x040c0004:
	case 0x040c0006:
		return 0;

	case 0x040c000c:
		return dma_status;

	case 0x040c000e: // ??
		return 0;

	// T-1427 PV H7: at idle three boards read FF37, FFFF, FFFF, 0000 and the same four words again from 05000008 on.
	case 0x05000000: case 0x05000008: return ~Cps3Input[1] & 0xff37;
	case 0x05000002: case 0x0500000a: return ~Cps3Input[0];
	case 0x05000004: return ~Cps3Input[3];
	case 0x05000006: return 0;

	case 0x05140000:
	case 0x05140002:
		// cd-rom read
		break;
		
	default:
		if ((addr >= 0x05000000) && (addr < 0x05000800)) {
			switch (addr & 6) {
			case 0: return ~Cps3Input[1] & 0xff37;
			case 2: return ~Cps3Input[0];
			case 4: return ~Cps3Input[3];
			default: return 0;
			}
		} else
		if ((addr >= 0x05000a00) && (addr < 0x05000a20)) {
			return 0xffff;
		} else
		if ((addr >= 0x05001000) && (addr < 0x05001204)) {
			// EEPROM
			addr -= 0x05001000;
			if (addr >= 0x100 && addr < 0x180) {
#ifdef LSB_FIRST
			cps3_current_eeprom_read = EEPROM[((addr-0x100) >> 1) ^ 1];
#else
			cps3_current_eeprom_read = EEPROM[((addr-0x100) >> 1)];
#endif
			} else
			if (addr == 0x202)
				return cps3_current_eeprom_read;
		} else {
			if (bvOn) BvUnmappedRead(raw, 16);
			bprintf(PRINT_NORMAL, _T("Attempt to read word value of location %8x\n"), addr);
		}
	}
	return 0;
}

UINT32 __fastcall cps3ReadLong(UINT32 addr)
{
	const UINT32 raw = addr;
	if (bvOn && BvAddrIsHighUnmapped(raw)) { BvUnmappedRead(raw, 32); return 0; }
	addr &= 0xc7ffffff;
	if (bvOn) {
		UINT16 hi, lo;
		if (BvPpuRegReadWord(addr, &hi) && BvPpuRegReadWord(addr + 2, &lo)) return ((UINT32)hi << 16) | lo;
	}
	if (bvOn && addr >= 0x05050000 && addr < 0x05050080) return 0xff00ff00;
	if (bvOn) {
		UINT32 ccu;
		if (BvCcuReadLong(addr, &ccu)) return ccu;
	}
		
	switch (addr) {
	case 0x04200000:
		bprintf(PRINT_NORMAL, _T("GFX Read Flash ID, cram bank %04x gfx flash bank: %04x\n"), cram_bank, gfxflash_bank);
		return 0x0404adad;

	default:
		if (bvOn) BvUnmappedRead(raw, 32);
		bprintf(PRINT_NORMAL, _T("Attempt to read long value of location %8x\n"), addr);
	}
	return 0;
}

void __fastcall cps3WriteByte(UINT32 addr, UINT8 data)
{
	addr &= 0xc7ffffff;
	
	switch (addr) {
	
	// T-1473: 0x05000C02 3-wire serial audio switch (TDA1306T mute / de-emphasis)
	case 0x05000c02:
	case 0x05000c03:
		if (bvOn) cps3SndWriteAudioSwitch(data);
		break;

	// cps3_ss_bank_base_w
	case 0x05050020: ss_bank_base = ( ss_bank_base  & 0x00ffffff ) | (data << 24); break;
	case 0x05050021: ss_bank_base = ( ss_bank_base  & 0xff00ffff ) | (data << 16); break;
	case 0x05050022: ss_bank_base = ( ss_bank_base  & 0xffff00ff ) | (data <<  8); break;
	case 0x05050023: ss_bank_base = ( ss_bank_base  & 0xffffff00 ) | (data <<  0); break;

	// cps3_ss_pal_base_w
	case 0x05050024: ss_pal_base = ( ss_pal_base & 0x00ff ) | (data << 8); break;
	case 0x05050025: ss_pal_base = ( ss_pal_base & 0xff00 ) | (data << 0); break;
	case 0x05050026: break;
	case 0x05050027: break;

	default:
		if ((addr >= 0x05050000) && (addr < 0x05060000)) {
			// VideoReg

		} else
			bprintf(PRINT_NORMAL, _T("Attempt to write byte value   %02x to location %8x\n"), data, addr);
	}
}

inline static UINT8 cps3_get_fade(INT32 c, INT32 f)
{
	// bit 7 unused, explicit masked out
	// bit 6 fade enable / disable
	// bit 5 fade mode (1 = invert input values and output)
	// bit 4-0 fade value
	if (f & 0x40) // Fading enable / disable
		c = (f & 0x20) ? ((((c ^ 0x1f) * (~f & 0x1f)) >> 5) ^ 0x1f) : (c * (f & 0x1f) >> 5);
	return c;
}

static void bankswitch_cram()
{
	Sh2MapMemory(((UINT8 *)RamCRam) + (cram_bank << 20), 0x04100000, 0x041fffff, cramTrackingActive ? (MAP_READ | MAP_FETCH) : MAP_RAM);
    if(cramTrackingActive){Sh2MapHandler(5,0x04100000,0x041fffff,MAP_WRITE);
        Sh2SetWriteByteHandler(5,CramWriteByte);Sh2SetWriteWordHandler(5,CramWriteWord);Sh2SetWriteLongHandler(5,CramWriteLong);}
	if (bvOn) {
		static const UINT32 unm[6] = { 0x0c100000, 0x14100000, 0x1c100000, 0x2c100000, 0x34100000, 0x3c100000 };
		for (INT32 i = 0; i < 6; i++) Sh2MapHandler(0, unm[i], unm[i] + 0x000fffff, MAP_READ);
	}
}

void __fastcall cps3WriteWord(UINT32 addr, UINT16 data)
{
	addr &= 0xc7ffffff;
	
	switch (addr) {

	case 0x040c0080: break;
	case 0x040c0082:
		spritelist_dma_prev = spritelist_dma;
		spritelist_dma = data;
		if (bvOn && bvTrN && BvTrOn()) BvTr("LIST %04X (latch %d)", data, ((data & 9) == 8 && (spritelist_dma_prev & 9) == 9));   // diagnostic
		if ((spritelist_dma & 9) == 8 && (spritelist_dma_prev & 9) == 9) // 0->1
		{
			if (bvOn && BvSprBusy(BvNow())) break; // Coin-Op Test 37 START AGAIN: start while busy ignored
			UINT32 spr_entries = 0;
			for (int i = 0; i < 0x2000/4; i += 4)
			{
				memcpy(SprList + i, RamSpr + i, 4*sizeof(UINT32)); // copy main list record
				UINT32 dat = RamSpr[i];
				if (dat & 0x80000000)
					break;
				spr_entries++;
				UINT32 offs =   (dat & 0x00007fff) << 2;
				UINT32 length = (dat & 0x01ff0000) >> 16;
				memcpy(SprList + offs, RamSpr + offs, length*4*sizeof(UINT32)); // copy sublist
				spr_entries += length;
			}
			memcpy(RamVRegBuf, RamVReg, 0x40 * sizeof(UINT32));
			if (bvOn) BvSprStart(spr_entries);
			if (Cps3PresentLog && !Cps3PresentLatched++) Cps3PresentLatchLog();
		}
		break;

	case 0x040c0084: break;
	case 0x040c0086:
		if (cram_bank != (data & 7)) {
			cram_bank = data & 7;
			//bprintf(PRINT_NORMAL, _T("CRAM bank set to %d\n"), data);
			bankswitch_cram();
		}
		break;

	case 0x040c0088:
	//case 0x040c008a:
		gfxflash_bank = data - 2;
		//bprintf(PRINT_NORMAL, _T("gfxflash bank set to %04x\n"), data);
		break;
	
	// cps3_characterdma_w
	//case 0x040c0094:
	case 0x040c0096: 
		chardma_source = data; 
		break;
	case 0x040c0098:
	//case 0x040c009a:
		if (data & 0x0040)
			cps3_process_character_dma( chardma_source | ((data & 0x003f) << 16) );
		break;

	// cps3_palettedma_w (board mode: the transfer in flight is cps3_board.h's; a register written while one runs
	// is stored, the running one keeps its own copy, a length written onto it moves its end)
	case 0x040c00a0: if (bvOn) BvRegPre(); paldma_source = (paldma_source & 0x0000ffff) | (data << 16); if (bvOn) BvReg(addr); break;
	case 0x040c00a2: if (bvOn) BvRegPre(); paldma_source = (paldma_source & 0xffff0000) | (data <<  0); if (bvOn) BvReg(addr); break;
	case 0x040c00a4: if (bvOn) BvRegPre(); paldma_dest = (paldma_dest & 0x0000ffff) | (data << 16); if (bvOn) BvReg(addr); break;
	case 0x040c00a6: if (bvOn) BvRegPre(); paldma_dest = (paldma_dest & 0xffff0000) | (data <<  0); if (bvOn) BvReg(addr); break;
	case 0x040c00a8: if (bvOn) BvRegPre(); paldma_fade = (paldma_fade & 0x0000ffff) | (data << 16); if (bvOn) BvReg(addr); break;
	case 0x040c00aa: if (bvOn) BvRegPre(); paldma_fade = (paldma_fade & 0xffff0000) | (data <<  0); if (bvOn) BvReg(addr); break;
	case 0x040c00ac: if (bvOn) BvRegPre(); paldma_length = data; if (bvOn) { if (bvTrN && BvTrOn()) BvTr("AC %04X", data); BvReg(addr); } break;
	case 0x040c00ae:
		if (bvOn) { BvGo(data); break; }
		//bprintf(PRINT_NORMAL, _T("palettedma [%04x]  from %08x to %08x fade %08x size %d\n"), data, (paldma_source << 1), paldma_dest, paldma_fade, paldma_length);
		if (data & 0x0002) {
			for (UINT32 i=0; i<paldma_length; i++) {
				UINT16 * src = (UINT16 *)RomUser;
				UINT16 coldata = src[(paldma_source - 0x200000 + i)];
				
#ifdef LSB_FIRST
				coldata = (coldata << 8) | (coldata >> 8);
#endif

				UINT32 r = (coldata & 0x001F) >>  0;
				UINT32 g = (coldata & 0x03E0) >>  5;
				UINT32 b = (coldata & 0x7C00) >> 10;
				if (paldma_fade & 0x40400040) {
					r = cps3_get_fade(r, (paldma_fade & 0x7f000000)>>24);
					g = cps3_get_fade(g, (paldma_fade & 0x007f0000)>>16);
					b = cps3_get_fade(b, (paldma_fade & 0x0000007f)>>0);
					coldata = (coldata & 0x8000) | (r << 0) | (g << 5) | (b << 10);
				}
				
				r = r << 3;
				g = g << 3;
				b = b << 3;

#ifdef LSB_FIRST
				RamPal[(paldma_dest + i) ^ 1] = coldata;
#else
				RamPal[(paldma_dest + i)] = coldata;
#endif
				Cps3CurPal[(paldma_dest + i) ] = BurnHighCol(r, g, b, 0);
			}

			dma_status |= 4;
			dma_timer = ((25000000 / 1000000) * 100);
			palette_dmas++;
			Sh2StopRun();
		}
		break;
	
	case 0x04200554:
	case 0x04200aaa:
		// gfx flash command 
		// "0xaa 0x55 0x90" set flash to get id 
		// "0xaa 0x55 0xf0" set flash to normal read
		break;
	
	// T-1473: 0x05000C02 3-wire serial audio switch (TDA1306T mute / de-emphasis)
	case 0x05000c02:
		if (bvOn) cps3SndWriteAudioSwitch(data);
		break;

	// cps3_ss_bank_base_w
	case 0x05050020: ss_bank_base = ( ss_bank_base  & 0x0000ffff ) | (data << 16); break;
	case 0x05050022: ss_bank_base = ( ss_bank_base  & 0xffff0000 ) | (data <<  0); break;

	// cps3_ss_pal_base_w
	case 0x05050024: ss_pal_base = data; break;
	case 0x05050026: break;
			
	case 0x05100000:
		if (bvOn && bvTrN && BvTrOn()) BvTr("irq 12 acknowledged");
		Sh2SetIRQLine(12, CPU_IRQSTATUS_NONE);
		break;
	case 0x05110000:
		if (bvOn && bvTrN && BvTrOn()) BvTr("irq 10 acknowledged");
		Sh2SetIRQLine(10, CPU_IRQSTATUS_NONE);
		break;

	case 0x05140000:
	case 0x05140002:
		// cd-rom read
		
		break;
			
	default:
		if ((addr >= 0x040c0000) && (addr < 0x040c0100)) {
			// 0x040C0000 ~ 0x040C001f : cps3_unk_vidregs
			// 0x040C0020 ~ 0x040C002b : tilemap20_regs_base
			// 0x040C0030 ~ 0x040C003b : tilemap30_regs_base
			// 0x040C0040 ~ 0x040C004b : tilemap40_regs_base
			// 0x040C0050 ~ 0x040C005b : tilemap50_regs_base
			// 0x040C0060 ~ 0x040C007f : cps3_fullscreenzoom

			addr &= 0xff;
			if (bvOn && bvTrN && BvTrOn()) BvTr("VREG %02X %04X", addr, data);   // diagnostic (lane E, F16)
#ifdef LSB_FIRST
			((UINT16 *)RamVReg)[ (addr >> 1) ^ 1 ] = data;
#else
			((UINT16 *)RamVReg)[ (addr >> 1) ] = data;
#endif
			
		} else
		if ((addr >= 0x05000000) && (addr < 0x05001000)) {
			
			
		} else 
		if ((addr >= 0x05001000) && (addr < 0x05001204)) {
			// EEPROM
			addr -= 0x05001000;
			if ((addr>=0x080) && (addr<0x100))
#ifdef LSB_FIRST
			EEPROM[((addr-0x080) >> 1) ^ 1] = data;
#else
			EEPROM[((addr-0x080) >> 1)] = data;
#endif
		} else
		if ((addr >= 0x05050000) && (addr < 0x05060000)) {
			// unknow i/o

		} else
				
		bprintf(PRINT_NORMAL, _T("Attempt to write word value %04x to location %8x\n"), data, addr);
	}
}

void __fastcall cps3WriteLong(UINT32 addr, UINT32 data)
{
	addr &= 0xc7ffffff;
	
	switch (addr) {
	case 0x07ff000c:
	case 0x07ff0048:
		// some unknown data write by DMA 0 while bootup
		break;

	default:
		bprintf(PRINT_NORMAL, _T("Attempt to write long value %8x to location %8x\n"), data, addr);
	}
}

void __fastcall cps3C0WriteByte(UINT32 addr, UINT8 data)
{
	bprintf(PRINT_NORMAL, _T("C0 Attempt to write byte value %2x to location %8x\n"), data, addr);
}

void __fastcall cps3C0WriteWord(UINT32 addr, UINT16 data)
{
	bprintf(PRINT_NORMAL, _T("C0 Attempt to write word value %4x to location %8x\n"), data, addr);
}

void __fastcall cps3C0WriteLong(UINT32 addr, UINT32 data)
{
	if (addr < 0xc0000400) {
		*(UINT32 *)(RamC000 + (addr & 0x3ff)) = data;
		*(UINT32 *)(RamC000_D + (addr & 0x3ff)) = data ^ cps3_mask(addr, cps3_key1, cps3_key2);
		return ;
	}
	bprintf(PRINT_NORMAL, _T("C0 Attempt to write long value %8x to location %8x\n"), data, addr);
}

// If fastboot != 1 

UINT8 __fastcall cps3RomReadByte(UINT32 addr)
{
//	bprintf(PRINT_NORMAL, _T("Rom Attempt to read byte value of location %8x\n"), addr);
	addr &= 0xc7ffffff;
#ifdef LSB_FIRST
	addr ^= 0x03;
#endif
	return *(RomGame_D + (addr & 0x00ffffff));
}

UINT16 __fastcall cps3RomReadWord(UINT32 addr)
{
//	bprintf(PRINT_NORMAL, _T("Rom Attempt to read word value of location %8x\n"), addr);
	addr &= 0xc7ffffff;
#ifdef LSB_FIRST
	addr ^= 0x02;
#endif
	return *(UINT16 *)(RomGame_D + (addr & 0x00ffffff));
}

UINT32 __fastcall cps3RomReadLong(UINT32 addr)
{
//	bprintf(PRINT_NORMAL, _T("Rom Attempt to read long value of location %8x\n"), addr);
	addr &= 0xc7ffffff;
	
	UINT32 retvalue = cps3_flash_read(&main_flash, addr);
	if ( main_flash.flash_mode == FM_NORMAL )
		retvalue = *(UINT32 *)(RomGame_D + (addr & 0x00ffffff));
	
	UINT32 pc = Sh2GetPC(0);
	if (pc == cps3_bios_test_hack || pc == cps3_game_test_hack){
		if ( main_flash.flash_mode == FM_NORMAL )
			retvalue = *(UINT32 *)(RomGame + (addr & 0x00ffffff));
		bprintf(2, _T("CPS3 Hack : read long from %08x [%08x]\n"), addr, retvalue );
	}
	return retvalue;
}

void __fastcall cps3RomWriteByte(UINT32 addr, UINT8 data)
{
	bprintf(PRINT_NORMAL, _T("Rom Attempt to write byte value %2x to location %8x\n"), data, addr);
}

void __fastcall cps3RomWriteWord(UINT32 addr, UINT16 data)
{
	bprintf(PRINT_NORMAL, _T("Rom Attempt to write word value %4x to location %8x\n"), data, addr);
}

void __fastcall cps3RomWriteLong(UINT32 addr, UINT32 data)
{
//	bprintf(1, _T("Rom Attempt to write long value %8x to location %8x\n"), data, addr);
	addr &= 0x00ffffff;
	cps3_flash_write(&main_flash, addr, data);
	
	if ( main_flash.flash_mode == FM_NORMAL ) {
		bprintf(1, _T("Rom Attempt to write long value %8x to location %8x\n"), data, addr);
		*(UINT32 *)(RomGame + addr) = data;
		*(UINT32 *)(RomGame_D + addr) = data ^ cps3_mask(addr + 0x06000000, cps3_key1, cps3_key2);
	}
}

UINT8 __fastcall cps3RomReadByteSpe(UINT32 addr)
{
//	bprintf(PRINT_NORMAL, _T("Rom Attempt to read byte value of location %8x\n"), addr);
	addr &= 0xc7ffffff;
#ifdef LSB_FIRST
	addr ^= 0x03;
#endif
	return *(RomGame + (addr & 0x00ffffff));
}

UINT16 __fastcall cps3RomReadWordSpe(UINT32 addr)
{
//	bprintf(PRINT_NORMAL, _T("Rom Attempt to read word value of location %8x\n"), addr);
	addr &= 0xc7ffffff;
#ifdef LSB_FIRST
	addr ^= 0x02;
#endif
	return *(UINT16 *)(RomGame + (addr & 0x00ffffff));
}

UINT32 __fastcall cps3RomReadLongSpe(UINT32 addr)
{
//	bprintf(PRINT_NORMAL, _T("Rom Attempt to read long value of location %8x\n"), addr);
	addr &= 0xc7ffffff;
	
	UINT32 retvalue = cps3_flash_read(&main_flash, addr);
	if ( main_flash.flash_mode == FM_NORMAL )
		retvalue = *(UINT32 *)(RomGame + (addr & 0x00ffffff));

	return retvalue;
}

//------------------

UINT8 __fastcall cps3VidReadByte(UINT32 addr)
{
	if (bvOn) {        // board: the transfer settled to now; 15 bits
		addr &= 0xc7ffffff;
		BvAdvance(BvNow());
		UINT16 w = BvPalWord((addr - 0x04080000) & ~1);
		return (addr & 1) ? (UINT8)w : (UINT8)(w >> 8);
	}
	bprintf(PRINT_NORMAL, _T("Video Attempt to read byte value of location %8x\n"), addr);
//	addr &= 0xc7ffffff;
	return 0;
}

UINT16 __fastcall cps3VidReadWord(UINT32 addr)
{
	if (bvOn) {
		addr &= 0xc7ffffff;
		BvAdvance(BvNow());
		if (bvTrN && BvFacePen(((addr - 0x04080000) & 0x3ffff) >> 1) && BvTrOn()) BvTr("PALR %05X %04X", ((addr - 0x04080000) & 0x3ffff) >> 1, BvPalWord((addr - 0x04080000) & ~1));
		return BvPalWord((addr - 0x04080000) & ~1);
	}
	bprintf(PRINT_NORMAL, _T("Video Attempt to read word value of location %8x\n"), addr);
//	addr &= 0xc7ffffff;
	return 0;
}

UINT32 __fastcall cps3VidReadLong(UINT32 addr)
{
	if (bvOn) {
		addr &= 0xc7ffffff;
		BvAdvance(BvNow());
		UINT32 o = (addr - 0x04080000) & ~3;
		if (bvTrN && (BvFacePen((o & 0x3ffff) >> 1) || BvFacePen(((o & 0x3ffff) >> 1) + 1)) && BvTrOn()) BvTr("PALR %05X %04X %04X (long)", (o & 0x3ffff) >> 1, BvPalWord(o), BvPalWord(o + 2));
		return ((UINT32)BvPalWord(o) << 16) | BvPalWord(o + 2);
	}
	bprintf(PRINT_NORMAL, _T("Video Attempt to read long value of location %8x\n"), addr);
//	addr &= 0xc7ffffff;
	return 0;
}

void __fastcall cps3VidWriteWord(UINT32 addr, UINT16 data);
void __fastcall cps3VidWriteByte(UINT32 addr, UINT8 data)
{
	if (bvOn) {        // board: lands in its lane with the byte's bit 7 clear (m_v)
		UINT32 a = addr & 0xc7ffffff;
		if ((a >= 0x04080000) && (a < 0x040c0000)) {
			BvAdvance(BvNow());
			UINT32 o = a - 0x04080000;
#ifdef LSB_FIRST
			UINT16 w = RamPal[(o >> 1) ^ 1];
#else
			UINT16 w = RamPal[o >> 1];
#endif
			w = (o & 1) ? (UINT16)((w & 0xff00) | (data & 0x7f)) : (UINT16)((w & 0x00ff) | ((data & 0x7f) << 8));
			BvLogLine(BVK_PAL_BYTE, "colour %05X byte %u = %02X", o >> 1, o & 1, data);
			cps3VidWriteWord(a & ~1, w);
			return;
		}
	}
	bprintf(PRINT_NORMAL, _T("Video Attempt to write byte value %2x to location %8x\n"), data, addr);
}

void __fastcall cps3VidWriteWord(UINT32 addr, UINT16 data)
{
	addr &= 0xc7ffffff;
	if ((addr >= 0x04080000) && (addr < 0x040c0000)) {
		// Palette
		if (bvOn) BvAdvance(BvNow());      // board: the transfer's colours before this store land first
		UINT32 palindex = (addr - 0x04080000) >> 1;
		if (bvOn && bvTrN && BvFacePen(palindex) && BvTrOn()) BvTr("PALW %05X %04X (transfer on %d, %u of %u landed)", palindex, data, bv.on, bv.done, bv.stop);
#ifdef LSB_FIRST
		RamPal[palindex ^ 1] = data;
#else
		RamPal[palindex] = data;
#endif

		INT32 r = (data & 0x001F) << 3;	// Red
		INT32 g = (data & 0x03E0) >> 2;	// Green
		INT32 b = (data & 0x7C00) >> 7;	// Blue
		
		r |= r >> 5;
		g |= g >> 5;
		b |= b >> 5;
			
		Cps3CurPal[palindex] = BurnHighCol(r, g, b, 0);
	
	} else
	bprintf(PRINT_NORMAL, _T("Video Attempt to write word value %4x to location %8x\n"), data, addr);
}

void __fastcall cps3VidWriteLong(UINT32 addr, UINT32 data)
{
	addr &= 0xc7ffffff;
	if (bvOn && (addr >= 0x04080000) && (addr < 0x040c0000)) {   // board: lands as two words (m_v, p_store)
		cps3VidWriteWord(addr & ~3, (UINT16)(data >> 16));
		cps3VidWriteWord((addr & ~3) + 2, (UINT16)data);
		return;
	}
	if ((addr >= 0x04080000) && (addr < 0x040c0000)) {

		if ( data != 0 )
			bprintf(PRINT_NORMAL, _T("Video Attempt to write long value %8x to location %8x\n"), data, addr);
		
		
	} else 
	bprintf(PRINT_NORMAL, _T("Video Attempt to write long value %8x to location %8x\n"), data, addr);
}


static bool InfiniteCps3IsSfiii3()
{
	return cps3_speedup_ram_address == 0x0200D794 && cps3_speedup_code_address == 0x06000884;
}

static bool InfiniteCps3MaySuspend()
{
	if (Sh2GetCps3Timing()) return false;
	// Research control: execute the original polling loop without suspension.
	if (nInfiniteCps3Speedhack == 2) return false;
	if (!nInfiniteCps3Speedhack || !InfiniteCps3IsSfiii3()) return true;
	if (nInfiniteCps3Speedhack == 3) return false;
	return InfiniteCps3IdlePoll(&infiniteIdle) != 0;
}

// FNV-1a of the scheduler loop 06000850-0600094B, its literals 06000A2C-06000A3B and the start of its
// per-scan call 06137C14-06137C1F (which overwrites R3, the incremented scan counter, unread) in the
// original sfiii3 990512 program. The skip's counter rules rely on this code.
#define INFINITE_CPS3_SCHEDULER_HASH	0x1c74339e

static INT32 InfiniteCps3AllowSkip()
{
	static const UINT32 ranges[3][2] = { { 0x000850, 0x00094c }, { 0x000a2c, 0x000a3c }, { 0x137c14, 0x137c20 } };
	if (main_flash.flash_mode != FM_NORMAL) return 0;	// ROM reads would change flash status
	UINT32 hash = 0x811c9dc5;
	for (INT32 r = 0; r < 3; r++) {
		for (UINT32 a = ranges[r][0]; a < ranges[r][1]; a++) {
#ifdef LSB_FIRST
			hash = (hash ^ RomGame_D[a ^ 3]) * 0x01000193;
#else
			hash = (hash ^ RomGame_D[a]) * 0x01000193;
#endif
		}
	}
	return hash == INFINITE_CPS3_SCHEDULER_HASH;
}

// One scan of the scheduler runs from the slot-0 poll at 06000882 (R4 = 0200D794) to the next. The
// scan counter 02007F0C is incremented at 06000940 and read by the loop tests at 060008DC/060008F0
// (== 0, < 2) and by the increment at 0600093C; at 2 or more neither test can change outcome.
static void InfiniteCps3ConfigureIdle()
{
	Sh2SetIdleSkip(NULL);
	// P1 mode uses the full instruction path. The broad differential retained
	// one unexplained state witness (rp_1790697740374_8665, step 1280); focused
	// replays pass, but this does not discharge that witness. Do not enable the
	// cache-aware skip in the shipped research mode until its gate is closed.
	if (Cps3BoardDriverWanted()) {
		Sh2SetInstructionHook(NULL);
		return;
	}
	Sh2SetInstructionHook(nInfiniteCps3Speedhack == 3 ? NULL : InfiniteCps3Track);
	if (nInfiniteCps3Speedhack != 3 || !InfiniteCps3IsSfiii3()) return;
	Sh2IdleSkip skip = { 0x06000882, 4, 0x0200D794, RamMain, 0x02000000, 0x80000, 0x06000000, 0x1000000,
		0x02007F0C, 2, 0x06000940, { 0x060008DC, 0x060008F0, 0x0600093C }, InfiniteCps3AllowSkip };
	Sh2SetIdleSkip(&skip);
}

static void InfiniteCps3Track(UINT32 pc)
{
	if (cps3_speedup_ram_address != 0x0200D794 || cps3_speedup_code_address != 0x06000884) return;
	UINT32 slot = (*(UINT32 *)(RamMain + 0x7EEC) - 0x0200D794) / 0x40;
	InfiniteCps3IdleExec(&infiniteIdle, pc, slot);
}
static void InfiniteCps3Wake() { InfiniteCps3IdleWake(&infiniteIdle); }

UINT8 __fastcall cps3RamReadByte(UINT32 addr)
{
	if (addr == cps3_speedup_ram_address )
		if (Sh2GetPC(0) == cps3_speedup_code_address && InfiniteCps3MaySuspend())
			Sh2BurnUntilInt(0);

	addr &= 0x7ffff;
#ifdef LSB_FIRST
	return *(RamMain + (addr ^ 0x03));
#else
	return *(RamMain + addr);
#endif
}

UINT16 __fastcall cps3RamReadWord(UINT32 addr)
{
	//bprintf(PRINT_NORMAL, _T("Ram Attempt to read long value of location %8x\n"), addr);
	addr &= 0x7ffff;

	if (addr == cps3_speedup_ram_address )
		if (Sh2GetPC(0) == cps3_speedup_code_address && InfiniteCps3MaySuspend()) {
			bprintf(PRINT_NORMAL, _T("Ram Attempt to read long value of location %8x\n"), addr);
			Sh2BurnUntilInt(0);
		}
	
#ifdef LSB_FIRST
	return *(UINT16 *)(RamMain + (addr ^ 0x02));
#else
	return *(UINT16 *)(RamMain + addr);
#endif
}


UINT32 __fastcall cps3RamReadLong(UINT32 addr)
{
	if (addr == cps3_speedup_ram_address )
		if (Sh2GetPC(0) == cps3_speedup_code_address && InfiniteCps3MaySuspend())
			Sh2BurnUntilInt(0);
		
	addr &= 0x7ffff;
	return *(UINT32 *)(RamMain + addr);
}

// CPS3 Region Patch
static void Cps3PatchRegion()
{
	if ( cps3_region_address ) {

		bprintf(0, _T("Region: %02x -> %02x\n"), RomBios[cps3_region_address], (RomBios[cps3_region_address] & 0xf0) | (cps3_dip & 0x0f));				

		RomBios[cps3_region_address] = (RomBios[cps3_region_address] & 0xf0) | (cps3_dip & 0x7f);

		if ( cps3_ncd_address ) {
			if (cps3_dip & 0x10)
				RomBios[cps3_ncd_address] |= 0x01;
			else
				RomBios[cps3_ncd_address] &= 0xfe;
		}
	}
}

static INT32 Cps3Reset()
{
	// Unified board model enabled by default for all CPS3 drivers (INFINITE_CPS3_BOARD_ALL=0 limits to sfiii3nr1).
	Sh2SetCps3Timing(Cps3BoardDriverWanted() ? (bvClock24 ? 2 : 1) : 0);
	bvBusHung = 0;
	InfiniteCps3IdleReset(&infiniteIdle);
	CramCheck();
	memset(RamStart, 0, RamEnd - RamStart);
	CramImported();
	// (12-23, T-1146) the colour memory is inside that range, its host colours (Cps3CurPal) are not: rebuild them from it
	// before the next picture, as after a loaded state. Without this every entry kept its colour from before the Reset
	// until the game wrote it again.
	cps3_palette_change = 1;

	// re-map cram_bank
	cram_bank = 0;
	bankswitch_cram();

	Cps3PatchRegion();
	
	// [CD-ROM not emulated] All CHD drivers cause a Guru Meditation with the normal bios boot.
	if ((!BurnDrvGetHardwareCode()) & HARDWARE_CAPCOM_CPS3_NO_CD){
		// normal boot
		Sh2Reset();
	} else {
		// fast boot
		if (cps3_isSpecial) {
			Sh2Reset( *(UINT32 *)(RomGame + 0), *(UINT32 *)(RomGame + 4) );
			Sh2SetVBR(0x06000000);
		} else {
			Sh2Reset( *(UINT32 *)(RomGame_D + 0), *(UINT32 *)(RomGame_D + 4) );
			Sh2SetVBR(0x06000000);
		}
	}

	Sh2Cps3TimingFastBoot();
	if (cps3_dip & 0x80) {
		EEPROM[0x11] = 0x100 + (EEPROM[0x11] & 0xff);
		EEPROM[0x29] = 0x100 + (EEPROM[0x29] & 0xff);
	} else {
		EEPROM[0x11] = 0x000 + (EEPROM[0x11] & 0xff);
		EEPROM[0x29] = 0x000 + (EEPROM[0x29] & 0xff);
	}

	ss_bank_base = 0;
	ss_pal_base = 0;

	cram_bank = 0;
	cps3_current_eeprom_read = 0;
	gfxflash_bank = 0;

	paldma_source = 0;
	paldma_dest = 0;
	paldma_fade = 0;
	paldma_length = 0;

	chardma_source = 0;
	chardma_table_address = 0;

	dma_timer = -1;
	dma_status = 0;
	BvReset();
	bvChkList = 0xffffffffu;		// diagnostic: the art check's pending list went with the queue

	spritelist_dma = 0;
	spritelist_dma_prev = 0;

	cps_int10_cnt = 0;

	cps3SndReset();

	cps3_reset = 0;

	nExtraCycles = 0;

	clear_opposite.reset();

	HiscoreReset();

	return 0;
}

static void be_to_le(UINT8 * p, INT32 size)
{
	UINT8 c;
	for(INT32 i=0; i<size; i+=4, p+=4) {
		c = *(p+0);	*(p+0) = *(p+3);	*(p+3) = c;
		c = *(p+1);	*(p+1) = *(p+2);	*(p+2) = c;
	}
}

// board mode: text RAM's even bytes are not the CPU's (T1, T2; the film's m_v: they read FF),
// and Sprite RAM reads (0x04000000..0x0407FFFF) stall CPU on /RDY while Sprite List DMA runs (T-1473).
static UINT8 __fastcall cps3SSReadByte(UINT32 addr)
{
	const UINT32 a = addr & 0xc7ffffff;
	if (a < 0x05000000) {
		BvSprStallCpu();
		const UINT32 o = a & 0x7ffff;
#ifdef LSB_FIRST
		return ((UINT8 *)RamSpr)[o ^ 3];
#else
		return ((UINT8 *)RamSpr)[o];
#endif
	}
	UINT32 o = a - 0x05040000;
	return (o & 1) ? ((UINT8 *)RamSS)[(o & 0xffff) ^ 3] : 0xff;
}
static UINT16 __fastcall cps3SSReadWord(UINT32 addr)
{
	const UINT32 a = addr & 0xc7ffffff;
	if (a < 0x05000000) {
		BvSprStallCpu();
		const UINT32 o = a & 0x7fffe;
#ifdef LSB_FIRST
		return ((UINT16 *)RamSpr)[(o >> 1) ^ 1];
#else
		return ((UINT16 *)RamSpr)[o >> 1];
#endif
	}
	UINT32 o = (a - 0x05040000) & 0xfffe;
	return (UINT16)(0xff00 | (((UINT16 *)RamSS)[(o >> 1) ^ 1] & 0x00ff));
}
static UINT32 __fastcall cps3SSReadLong(UINT32 addr)
{
	const UINT32 a = addr & 0xc7ffffff;
	if (a < 0x05000000) {
		BvSprStallCpu();
		const UINT32 o = a & 0x7fffc;
		return RamSpr[o >> 2];
	}
	UINT32 o = (a - 0x05040000) & 0xfffc;
	return 0xff00ff00 | (RamSS[o >> 2] & 0x00ff00ff);
}

INT32 cps3Init()
{
	INT32 nRet, ii, offset;
	struct BurnRomInfo pri;

	BurnSetRefreshRate(59.59949);

	// calc graphic and sound roms size
	ii = 0; cps3_data_rom_size = 0;
	while (BurnDrvGetRomInfo(&pri, ii) == 0) {
		if (pri.nType & (BRF_GRA | BRF_SND))
			cps3_data_rom_size += pri.nLen;
		ii++;
	}
	
	// CHD games 
	if (cps3_data_rom_size == 0) cps3_data_rom_size = 0x5000000;	
	
	Mem = NULL;
	MemIndex();
	INT32 nLen = MemEnd - (UINT8 *)0;
	if ((Mem = (UINT8 *)BurnMalloc(nLen)) == NULL) return 1;
	memset(Mem, 0, nLen);										// blank all memory
	MemIndex();
	SprList[0] = 0x80000000;
	
	// load and decode bios roms
	ii = 0; offset = 0;
	while (BurnDrvGetRomInfo(&pri, ii) == 0) {
		if (pri.nType & BRF_BIOS) {
			nRet = BurnLoadRom(RomBios + offset, ii, 1); 
			if (nRet != 0) return 1;
			offset += pri.nLen;
		}
		ii++;
	}

#ifdef LSB_FIRST
	be_to_le( RomBios, 0x080000 );
#else
	cps3_region_address ^= 0x03;
#endif
	cps3_decrypt_bios();

	// load and decode sh-2 program roms
	ii = 0;	offset = 0;
	while (BurnDrvGetRomInfo(&pri, ii) == 0) {
		if (pri.nType & BRF_PRG) {
			if (pri.nLen == 0x800000) // sfiii4n
			{
				nRet = BurnLoadRom(RomGame + offset, ii, 1); if (nRet != 0) return 1;
				offset += pri.nLen;
				ii++;
			}
			else
			{
				nRet = BurnLoadRom(RomGame + offset + 0, ii + 0, 4); if (nRet != 0) return 1;
				nRet = BurnLoadRom(RomGame + offset + 1, ii + 1, 4); if (nRet != 0) return 1;
				nRet = BurnLoadRom(RomGame + offset + 2, ii + 2, 4); if (nRet != 0) return 1;
				nRet = BurnLoadRom(RomGame + offset + 3, ii + 3, 4); if (nRet != 0) return 1;
				offset += pri.nLen * 4;
				ii += 4;
			}
		} else {
			ii++;
		}
	}
#ifdef LSB_FIRST
	be_to_le( RomGame, 0x1000000 );
#endif
	cps3_decrypt_game();
	
	// load graphic and sound roms
	ii = 0;	offset = 0;
	while (BurnDrvGetRomInfo(&pri, ii) == 0) {
		if (pri.nType & (BRF_GRA | BRF_SND)) {
			if (pri.nLen == 0x800000) // sfiii4n
			{
				BurnLoadRom(RomUser + offset, ii, 1);
				offset += pri.nLen;
				ii++;
			}
			else
			{
				BurnLoadRom(RomUser + offset + 0, ii + 0, 2);
				BurnLoadRom(RomUser + offset + 1, ii + 1, 2);
				offset += pri.nLen * 2;
				ii += 2;
			}
		} else {
			ii++;
		}
	}

	{
		Sh2Init(1);
		InfiniteCps3ConfigureIdle();
		Sh2SetIrqAssertHook(InfiniteCps3Wake);
		InfiniteCps3IdleReset(&infiniteIdle);
		Sh2Open(0);

#ifdef SPEED_HACK
		cps3speedhack = Cps3BoardDriverWanted() ? 0 : 1;
#endif

		// Map sh-2 memory:
		Sh2MapMemory(RomBios,		0x00000000, 0x0007ffff, MAP_ROM);	// BIOS
		Sh2MapMemory(RamMain,		0x02000000, 0x0207ffff, MAP_RAM);	// Main RAM
		Sh2MapMemory((UINT8 *) RamSpr,	0x04000000, 0x0407ffff, MAP_RAM);
//		Sh2MapMemory(RamCRam,		0x04100000, 0x041fffff, MAP_RAM);	// map this while reset
//		Sh2MapMemory(RamGfx,		0x04200000, 0x043fffff, MAP_WRITE);
		Sh2MapMemory((UINT8 *) RamSS,	0x05040000, 0x0504ffff, MAP_RAM);	// 'SS' RAM (Score Screen) (text tilemap + toles)
		bvOn = BvWanted();
		{ const char *e = getenv("INFINITE_CPS3_CLOCK"); bvClock24 = (e && (atoi(e) == 24 || atoi(e) == 24576)) ? 1 : 0;
		  bvFrameCycles = bvClock24 ? BV_FRAME_CYCLES_24 : BV_FRAME_CYCLES_25; }
		cps3SndBoard(bvOn);
		{ const char *e = getenv("INFINITE_CPS3_BOARD_LOG"); bvErWant = bvOn && e && *e; }
		{ const char *e = getenv("INFINITE_CPS3_BUSY_RISE"); bvRiseFix = (e && *e) ? (INT32)strtoul(e, NULL, 10) : -1; }   // a proof's switch
		{ const char *e = getenv("INFINITE_CPS3_BUSY_PHASE"); bvPhase = (e && *e) ? (UINT32)strtoul(e, NULL, 10) : 0; }   // a proof's switch
		{ const char *e = getenv("INFINITE_CPS3_ART_AT_ONCE"); bvArtProg = !(e && e[0] == '1' && !e[1]); }
		{ const char *e = getenv("INFINITE_CPS3_ARTCHECK"); if (bvOn && bvArtProg && e && e[0] && !bvChkFile) bvChkFile = fopen(e, "w"); }
		if (Cps3BoardDriverWanted()) BvProfInit();   // diagnostic only
		if (bvOn) PkInit();   // diagnostic only
		{ const char *e = getenv("INFINITE_CPS3_LINE_LIMIT");
		  if (!bvOn) { lnLimit = 0; lnLayCost = 0; }
		  else if (e && *e) { lnLimit = atoi(e); lnLayCost = (lnLimit == LN_BOARD) ? 1 : 0; }
		  else { lnLimit = LN_BOARD; lnLayCost = 1; }
		  static INT32 said = 0; if (pkFile && !said) { said = 1; fprintf(pkFile, "# TILES: T frame tiles@picture line/layers band (lines of 152-160) cut (161 or more) gone (dots at 151, at 159-nlay) | lines=tiles/layers\n"); } }
		if (bvOn) {
			Sh2MapMemory((UINT8 *) RamSpr, 0x04000000, 0x0407ffff, MAP_WRITE | MAP_FETCH);
			Sh2MapHandler(6, 0x04000000, 0x0407ffff, MAP_READ);
			Sh2MapMemory((UINT8 *) RamSS, 0x05040000, 0x0504ffff, MAP_WRITE | MAP_FETCH);
			Sh2MapHandler(6, 0x05040000, 0x0504ffff, MAP_READ);
			Sh2SetReadByteHandler(6, cps3SSReadByte);
			Sh2SetReadWordHandler(6, cps3SSReadWord);
			Sh2SetReadLongHandler(6, cps3SSReadLong);
		}
		
		Sh2SetReadByteHandler (0, cps3ReadByte);
		Sh2SetReadWordHandler (0, cps3ReadWord);
		Sh2SetReadLongHandler (0, cps3ReadLong);
		Sh2SetWriteByteHandler(0, cps3WriteByte);
		Sh2SetWriteWordHandler(0, cps3WriteWord);
		Sh2SetWriteLongHandler(0, cps3WriteLong);

		Sh2MapMemory(RamC000_D,		0xc0000000, 0xc00003ff, MAP_FETCH);	// Executes code from here
		Sh2MapMemory(RamC000,		0xc0000000, 0xc00003ff, MAP_READ);
		Sh2MapHandler(1,		0xc0000000, 0xc00003ff, MAP_WRITE);

		Sh2SetWriteByteHandler(1, cps3C0WriteByte);
		Sh2SetWriteWordHandler(1, cps3C0WriteWord);
		Sh2SetWriteLongHandler(1, cps3C0WriteLong);

		if ((!BurnDrvGetHardwareCode()) & HARDWARE_CAPCOM_CPS3_NO_CD) 
		{
			if (cps3_isSpecial) {
				Sh2MapMemory(RomGame,	0x06000000, 0x06ffffff, MAP_READ);	// Decrypted SH2 Code
				Sh2MapMemory(RomGame_D,	0x06000000, 0x06ffffff, MAP_FETCH);	// Decrypted SH2 Code
			} else {
				Sh2MapMemory(RomGame_D,	0x06000000, 0x06ffffff, MAP_READ | MAP_FETCH);	// Decrypted SH2 Code
			}
		} else {
			Sh2MapMemory(RomGame_D,		0x06000000, 0x06ffffff, MAP_FETCH);	// Decrypted SH2 Code
			Sh2MapHandler(2,		0x06000000, 0x06ffffff, MAP_READ | MAP_WRITE);

			if (cps3_isSpecial) {
				Sh2SetReadByteHandler (2, cps3RomReadByteSpe);
				Sh2SetReadWordHandler (2, cps3RomReadWordSpe);
				Sh2SetReadLongHandler (2, cps3RomReadLongSpe);
				Sh2SetWriteByteHandler(2, cps3RomWriteByte);
				Sh2SetWriteWordHandler(2, cps3RomWriteWord);
				Sh2SetWriteLongHandler(2, cps3RomWriteLong);
			} else {
				Sh2SetReadByteHandler (2, cps3RomReadByte);
				Sh2SetReadWordHandler (2, cps3RomReadWord);
				Sh2SetReadLongHandler (2, cps3RomReadLong);
				Sh2SetWriteByteHandler(2, cps3RomWriteByte);
				Sh2SetWriteWordHandler(2, cps3RomWriteWord);
				Sh2SetWriteLongHandler(2, cps3RomWriteLong);
			}
		}

		Sh2MapHandler(3,			0x040e0000, 0x040e02ff, MAP_RAM);
		Sh2SetReadByteHandler (3, cps3SndReadByte);
		Sh2SetReadWordHandler (3, cps3SndReadWord);
		Sh2SetReadLongHandler (3, cps3SndReadLong);
		Sh2SetWriteByteHandler(3, cps3SndWriteByte);
		Sh2SetWriteWordHandler(3, cps3SndWriteWord);
		Sh2SetWriteLongHandler(3, cps3SndWriteLong);
		
		Sh2MapMemory((UINT8 *)RamPal,		0x04080000, 0x040bffff, MAP_READ);	// 16bit BE Colors
		Sh2MapHandler(4,			0x04080000, 0x040bffff, bvOn ? (MAP_READ | MAP_WRITE) : MAP_WRITE);

		Sh2SetReadByteHandler (4, cps3VidReadByte);
		Sh2SetReadWordHandler (4, cps3VidReadWord);
		Sh2SetReadLongHandler (4, cps3VidReadLong);
		Sh2SetWriteByteHandler(4, cps3VidWriteByte);
		Sh2SetWriteWordHandler(4, cps3VidWriteWord);
		Sh2SetWriteLongHandler(4, cps3VidWriteLong);
		if (bvOn) {
			// I3: unmapped A[28:27] != 0 external bus aliases go to Handler 0 instead of mirroring valid CS0..CS3.
			Sh2MapHandler(0, 0x08000000, 0x1fffffff, MAP_READ);
			Sh2MapHandler(0, 0x28000000, 0x3fffffff, MAP_READ);
		}

#ifdef SPEED_HACK
		if (!Cps3BoardDriverWanted()) {
			// install speedup read handler (legacy timing only; board timing spins cleanly without suspension)
			Sh2MapHandler(5,			0x02000000 | (cps3_speedup_ram_address & 0x030000),
								0x0200ffff | (cps3_speedup_ram_address & 0x030000), MAP_READ);
			Sh2SetReadByteHandler (5, cps3RamReadByte);
			Sh2SetReadWordHandler (5, cps3RamReadWord);
			Sh2SetReadLongHandler (5, cps3RamReadLong);
		}
#endif

	}
	
	BurnDrvGetVisibleSize(&cps3_gfx_width, &cps3_gfx_height);	
	RamScreen	+= (512 * 2) * 16 + 16; // safe draw	
	cps3SndInit(RomUser);
	cps3SndSetRoute(BURN_SND_CPS3SND_ROUTE_1, 1.00, BURN_SND_ROUTE_LEFT);
	cps3SndSetRoute(BURN_SND_CPS3SND_ROUTE_2, 1.00, BURN_SND_ROUTE_RIGHT);
	
	pBurnDrvPalette = (UINT32*)Cps3CurPal;
		
	Cps3Reset();
	return 0;
}

INT32 cps3Exit()
{
	PkExit();
	if (bvLog && bvErUnused) { fprintf(bvLog, "early status reads thrown away unused: %u\n", bvErUnused); fflush(bvLog); }
	CramTrackingExit();
	bprintf(0, _T("CPS-3 Driver exit....\n"));
	Sh2Exit();
	
	BurnFree(Mem);
	BurnFree(Cps3PresentUndo);

	cps3SndExit();
	if (bppFile) { BvProfFlush(0); BvProfDump(); fclose(bppFile); bppFile = NULL; }
	if (bvChkFile) { fprintf(bvChkFile, "lists %u skipped %u mismatched %u forced %u\n", bvChkLists, bvChkSkipped, bvChkBad, bvq.forced); fclose(bvChkFile); bvChkFile = NULL; }
	if (bvChk) { free(bvChk); bvChk = NULL; }   // the profiler's last scene sums (diagnostic)	
	
	return 0;
}


static void cps3_drawgfxzoom_0(UINT32 code, UINT32 pal, INT32 flipx, INT32 flipy, INT32 x, INT32 y)
{
	if ((x > (cps3_gfx_width - 8)) || (y > (cps3_gfx_height - 8))) return;
	UINT16 * dst = (UINT16 *) pBurnDraw;
	UINT8 * src = (UINT8 *)RamSS;
	UINT16 * color = Cps3CurPal + (pal << 4);
	dst += (y * cps3_gfx_width + x);
	src += code * 64;
	
	if ( flipy ) {
		dst += cps3_gfx_width * 7;
#ifdef LSB_FIRST
		if ( flipx )
			for(INT32 i=0; i<8; i++, dst-= cps3_gfx_width, src += 8) {
				if ( src[ 2] & 0xf ) dst[7] = color [ src[ 2] & 0xf ];
				if ( src[ 2] >>  4 ) dst[6] = color [ src[ 2] >>  4 ];
				if ( src[ 0] & 0xf ) dst[5] = color [ src[ 0] & 0xf ];
				if ( src[ 0] >>  4 ) dst[4] = color [ src[ 0] >>  4 ];
				if ( src[ 6] & 0xf ) dst[3] = color [ src[ 6] & 0xf ];
				if ( src[ 6] >>  4 ) dst[2] = color [ src[ 6] >>  4 ];
				if ( src[ 4] & 0xf ) dst[1] = color [ src[ 4] & 0xf ];
				if ( src[ 4] >>  4 ) dst[0] = color [ src[ 4] >>  4 ];
			}
		else
			for(INT32 i=0; i<8; i++, dst-= cps3_gfx_width, src += 8) {
				if ( src[ 2] & 0xf ) dst[0] = color [ src[ 2] & 0xf ];
				if ( src[ 2] >>  4 ) dst[1] = color [ src[ 2] >>  4 ];
				if ( src[ 0] & 0xf ) dst[2] = color [ src[ 0] & 0xf ];
				if ( src[ 0] >>  4 ) dst[3] = color [ src[ 0] >>  4 ];
				if ( src[ 6] & 0xf ) dst[4] = color [ src[ 6] & 0xf ];
				if ( src[ 6] >>  4 ) dst[5] = color [ src[ 6] >>  4 ];
				if ( src[ 4] & 0xf ) dst[6] = color [ src[ 4] & 0xf ];
				if ( src[ 4] >>  4 ) dst[7] = color [ src[ 4] >>  4 ];
			}
		
	} else {
		if ( flipx )
			for(INT32 i=0; i<8; i++, dst+= cps3_gfx_width, src += 8) {
				if ( src[ 2] & 0xf ) dst[7] = color [ src[ 2] & 0xf ];
				if ( src[ 2] >>  4 ) dst[6] = color [ src[ 2] >>  4 ];
				if ( src[ 0] & 0xf ) dst[5] = color [ src[ 0] & 0xf ];
				if ( src[ 0] >>  4 ) dst[4] = color [ src[ 0] >>  4 ];
				if ( src[ 6] & 0xf ) dst[3] = color [ src[ 6] & 0xf ];
				if ( src[ 6] >>  4 ) dst[2] = color [ src[ 6] >>  4 ];
				if ( src[ 4] & 0xf ) dst[1] = color [ src[ 4] & 0xf ];
				if ( src[ 4] >>  4 ) dst[0] = color [ src[ 4] >>  4 ];
			}
		else
			for(INT32 i=0; i<8; i++, dst+= cps3_gfx_width, src += 8) {
				if ( src[ 2] & 0xf ) dst[0] = color [ src[ 2] & 0xf ];
				if ( src[ 2] >>  4 ) dst[1] = color [ src[ 2] >>  4 ];
				if ( src[ 0] & 0xf ) dst[2] = color [ src[ 0] & 0xf ];
				if ( src[ 0] >>  4 ) dst[3] = color [ src[ 0] >>  4 ];
				if ( src[ 6] & 0xf ) dst[4] = color [ src[ 6] & 0xf ];
				if ( src[ 6] >>  4 ) dst[5] = color [ src[ 6] >>  4 ];
				if ( src[ 4] & 0xf ) dst[6] = color [ src[ 4] & 0xf ];
				if ( src[ 4] >>  4 ) dst[7] = color [ src[ 4] >>  4 ];
			}
	}
#else
		if ( flipx )
			for(int i=0; i<8; i++, dst-= cps3_gfx_width, src += 8) {
				if ( src[ 1] & 0xf ) dst[7] = color [ src[ 1] & 0xf ];
				if ( src[ 1] >>  4 ) dst[6] = color [ src[ 1] >>  4 ];
				if ( src[ 3] & 0xf ) dst[5] = color [ src[ 3] & 0xf ];
				if ( src[ 3] >>  4 ) dst[4] = color [ src[ 3] >>  4 ];
				if ( src[ 5] & 0xf ) dst[3] = color [ src[ 5] & 0xf ];
				if ( src[ 5] >>  4 ) dst[2] = color [ src[ 5] >>  4 ];
				if ( src[ 7] & 0xf ) dst[1] = color [ src[ 7] & 0xf ];
				if ( src[ 7] >>  4 ) dst[0] = color [ src[ 7] >>  4 ];
			}
		else
			for(int i=0; i<8; i++, dst-= cps3_gfx_width, src += 8) {
				if ( src[ 1] & 0xf ) dst[0] = color [ src[ 1] & 0xf ];
				if ( src[ 1] >>  4 ) dst[1] = color [ src[ 1] >>  4 ];
				if ( src[ 3] & 0xf ) dst[2] = color [ src[ 3] & 0xf ];
				if ( src[ 3] >>  4 ) dst[3] = color [ src[ 3] >>  4 ];
				if ( src[ 5] & 0xf ) dst[4] = color [ src[ 5] & 0xf ];
				if ( src[ 5] >>  4 ) dst[5] = color [ src[ 5] >>  4 ];
				if ( src[ 7] & 0xf ) dst[6] = color [ src[ 7] & 0xf ];
				if ( src[ 7] >>  4 ) dst[7] = color [ src[ 7] >>  4 ];
			}

	} else {
		if ( flipx )
			for(int i=0; i<8; i++, dst+= cps3_gfx_width, src += 8) {
				if ( src[ 1] & 0xf ) dst[7] = color [ src[ 1] & 0xf ];
				if ( src[ 1] >>  4 ) dst[6] = color [ src[ 1] >>  4 ];
				if ( src[ 3] & 0xf ) dst[5] = color [ src[ 3] & 0xf ];
				if ( src[ 3] >>  4 ) dst[4] = color [ src[ 3] >>  4 ];
				if ( src[ 5] & 0xf ) dst[3] = color [ src[ 5] & 0xf ];
				if ( src[ 5] >>  4 ) dst[2] = color [ src[ 5] >>  4 ];
				if ( src[ 7] & 0xf ) dst[1] = color [ src[ 7] & 0xf ];
				if ( src[ 7] >>  4 ) dst[0] = color [ src[ 7] >>  4 ];
			}
		else
			for(int i=0; i<8; i++, dst+= cps3_gfx_width, src += 8) {
				if ( src[ 1 ] & 0xf ) dst[0] = color [ src[ 1 ] & 0xf ];
				if ( src[ 1 ] >>  4 ) dst[1] = color [ src[ 1 ] >>  4 ];
				if ( src[ 3 ] & 0xf ) dst[2] = color [ src[ 3 ] & 0xf ];
				if ( src[ 3 ] >>  4 ) dst[3] = color [ src[ 3 ] >>  4 ];
				if ( src[ 5 ] & 0xf ) dst[4] = color [ src[ 5 ] & 0xf ];
				if ( src[ 5 ] >>  4 ) dst[5] = color [ src[ 5 ] >>  4 ];
				if ( src[ 7 ] & 0xf ) dst[6] = color [ src[ 7 ] & 0xf ];
				if ( src[ 7 ] >>  4 ) dst[7] = color [ src[ 7 ] >>  4 ];
			}
	}

#endif
	
}

static void cps3_drawgfxzoom_1(UINT32 code, UINT32 pal, INT32 flipx, INT32 flipy, INT32 x, INT32 y, INT32 drawline)
{
	UINT32 * dst = RamScreen;
	UINT8 * src = (UINT8 *) RamCRam;
	dst += (drawline * 1024 + x);

#if BE_GFX_CRAM

	if ( flipy ) {
		src += code * 256 + 16 * (15 - (drawline - y));
		if ( flipx ) {
			if ( src[ 0] ) dst[15] = src[ 0] | pal;
			if ( src[ 1] ) dst[14] = src[ 1] | pal;
			if ( src[ 2] ) dst[13] = src[ 2] | pal;
			if ( src[ 3] ) dst[12] = src[ 3] | pal;
			if ( src[ 4] ) dst[11] = src[ 4] | pal;
			if ( src[ 5] ) dst[10] = src[ 5] | pal;
			if ( src[ 6] ) dst[ 9] = src[ 6] | pal;
			if ( src[ 7] ) dst[ 8] = src[ 7] | pal;
			if ( src[ 8] ) dst[ 7] = src[ 8] | pal;
			if ( src[ 9] ) dst[ 6] = src[ 9] | pal;
			if ( src[10] ) dst[ 5] = src[10] | pal;
			if ( src[11] ) dst[ 4] = src[11] | pal;
			if ( src[12] ) dst[ 3] = src[12] | pal;
			if ( src[13] ) dst[ 2] = src[13] | pal;
			if ( src[14] ) dst[ 1] = src[14] | pal;
			if ( src[15] ) dst[ 0] = src[15] | pal;
		} else {
			if ( src[ 0] ) dst[ 0] = src[ 0] | pal;
			if ( src[ 1] ) dst[ 1] = src[ 1] | pal;
			if ( src[ 2] ) dst[ 2] = src[ 2] | pal;
			if ( src[ 3] ) dst[ 3] = src[ 3] | pal;
			if ( src[ 4] ) dst[ 4] = src[ 4] | pal;
			if ( src[ 5] ) dst[ 5] = src[ 5] | pal;
			if ( src[ 6] ) dst[ 6] = src[ 6] | pal;
			if ( src[ 7] ) dst[ 7] = src[ 7] | pal;
			if ( src[ 8] ) dst[ 8] = src[ 8] | pal;
			if ( src[ 9] ) dst[ 9] = src[ 9] | pal;
			if ( src[10] ) dst[10] = src[10] | pal;
			if ( src[11] ) dst[11] = src[11] | pal;
			if ( src[12] ) dst[12] = src[12] | pal;
			if ( src[13] ) dst[13] = src[13] | pal;
			if ( src[14] ) dst[14] = src[14] | pal;
			if ( src[15] ) dst[15] = src[15] | pal;
		}
	} else {
		src += code * 256 + 16 * (drawline - y);
		if ( flipx ) {
			if ( src[ 0] ) dst[15] = src[ 0] | pal;
			if ( src[ 1] ) dst[14] = src[ 1] | pal;
			if ( src[ 2] ) dst[13] = src[ 2] | pal;
			if ( src[ 3] ) dst[12] = src[ 3] | pal;
			if ( src[ 4] ) dst[11] = src[ 4] | pal;
			if ( src[ 5] ) dst[10] = src[ 5] | pal;
			if ( src[ 6] ) dst[ 9] = src[ 6] | pal;
			if ( src[ 7] ) dst[ 8] = src[ 7] | pal;
			if ( src[ 8] ) dst[ 7] = src[ 8] | pal;
			if ( src[ 9] ) dst[ 6] = src[ 9] | pal;
			if ( src[10] ) dst[ 5] = src[10] | pal;
			if ( src[11] ) dst[ 4] = src[11] | pal;
			if ( src[12] ) dst[ 3] = src[12] | pal;
			if ( src[13] ) dst[ 2] = src[13] | pal;
			if ( src[14] ) dst[ 1] = src[14] | pal;
			if ( src[15] ) dst[ 0] = src[15] | pal;
		} else {
			if ( src[ 0] ) dst[ 0] = src[ 0] | pal;
			if ( src[ 1] ) dst[ 1] = src[ 1] | pal;
			if ( src[ 2] ) dst[ 2] = src[ 2] | pal;
			if ( src[ 3] ) dst[ 3] = src[ 3] | pal;
			if ( src[ 4] ) dst[ 4] = src[ 4] | pal;
			if ( src[ 5] ) dst[ 5] = src[ 5] | pal;
			if ( src[ 6] ) dst[ 6] = src[ 6] | pal;
			if ( src[ 7] ) dst[ 7] = src[ 7] | pal;
			if ( src[ 8] ) dst[ 8] = src[ 8] | pal;
			if ( src[ 9] ) dst[ 9] = src[ 9] | pal;
			if ( src[10] ) dst[10] = src[10] | pal;
			if ( src[11] ) dst[11] = src[11] | pal;
			if ( src[12] ) dst[12] = src[12] | pal;
			if ( src[13] ) dst[13] = src[13] | pal;
			if ( src[14] ) dst[14] = src[14] | pal;
			if ( src[15] ) dst[15] = src[15] | pal;
		}
	}
	
#else

	if ( flipy ) {
		src += code * 256 + 16 * (15 - (drawline - y));
		if ( flipx ) {
			if ( src[ 3] ) dst[15] = src[ 3] | pal;
			if ( src[ 2] ) dst[14] = src[ 2] | pal;
			if ( src[ 1] ) dst[13] = src[ 1] | pal;
			if ( src[ 0] ) dst[12] = src[ 0] | pal;
			if ( src[ 7] ) dst[11] = src[ 7] | pal;
			if ( src[ 6] ) dst[10] = src[ 6] | pal;
			if ( src[ 5] ) dst[ 9] = src[ 5] | pal;
			if ( src[ 4] ) dst[ 8] = src[ 4] | pal;
			if ( src[11] ) dst[ 7] = src[11] | pal;
			if ( src[10] ) dst[ 6] = src[10] | pal;
			if ( src[ 9] ) dst[ 5] = src[ 9] | pal;
			if ( src[ 8] ) dst[ 4] = src[ 8] | pal;
			if ( src[15] ) dst[ 3] = src[15] | pal;
			if ( src[14] ) dst[ 2] = src[14] | pal;
			if ( src[13] ) dst[ 1] = src[13] | pal;
			if ( src[12] ) dst[ 0] = src[12] | pal;
		} else {
			if ( src[ 3] ) dst[ 0] = src[ 3] | pal;
			if ( src[ 2] ) dst[ 1] = src[ 2] | pal;
			if ( src[ 1] ) dst[ 2] = src[ 1] | pal;
			if ( src[ 0] ) dst[ 3] = src[ 0] | pal;
			if ( src[ 7] ) dst[ 4] = src[ 7] | pal;
			if ( src[ 6] ) dst[ 5] = src[ 6] | pal;
			if ( src[ 5] ) dst[ 6] = src[ 5] | pal;
			if ( src[ 4] ) dst[ 7] = src[ 4] | pal;
			if ( src[11] ) dst[ 8] = src[11] | pal;
			if ( src[10] ) dst[ 9] = src[10] | pal;
			if ( src[ 9] ) dst[10] = src[ 9] | pal;
			if ( src[ 8] ) dst[11] = src[ 8] | pal;
			if ( src[15] ) dst[12] = src[15] | pal;
			if ( src[14] ) dst[13] = src[14] | pal;
			if ( src[13] ) dst[14] = src[13] | pal;
			if ( src[12] ) dst[15] = src[12] | pal;
		}
	} else {
		src += code * 256 + 16 * (drawline - y);
		if ( flipx ) {
			if ( src[ 3] ) dst[15] = src[ 3] | pal;
			if ( src[ 2] ) dst[14] = src[ 2] | pal;
			if ( src[ 1] ) dst[13] = src[ 1] | pal;
			if ( src[ 0] ) dst[12] = src[ 0] | pal;
			if ( src[ 7] ) dst[11] = src[ 7] | pal;
			if ( src[ 6] ) dst[10] = src[ 6] | pal;
			if ( src[ 5] ) dst[ 9] = src[ 5] | pal;
			if ( src[ 4] ) dst[ 8] = src[ 4] | pal;
			if ( src[11] ) dst[ 7] = src[11] | pal;
			if ( src[10] ) dst[ 6] = src[10] | pal;
			if ( src[ 9] ) dst[ 5] = src[ 9] | pal;
			if ( src[ 8] ) dst[ 4] = src[ 8] | pal;
			if ( src[15] ) dst[ 3] = src[15] | pal;
			if ( src[14] ) dst[ 2] = src[14] | pal;
			if ( src[13] ) dst[ 1] = src[13] | pal;
			if ( src[12] ) dst[ 0] = src[12] | pal;
		} else {
			if ( src[ 3] ) dst[ 0] = src[ 3] | pal;
			if ( src[ 2] ) dst[ 1] = src[ 2] | pal;
			if ( src[ 1] ) dst[ 2] = src[ 1] | pal;
			if ( src[ 0] ) dst[ 3] = src[ 0] | pal;
			if ( src[ 7] ) dst[ 4] = src[ 7] | pal;
			if ( src[ 6] ) dst[ 5] = src[ 6] | pal;
			if ( src[ 5] ) dst[ 6] = src[ 5] | pal;
			if ( src[ 4] ) dst[ 7] = src[ 4] | pal;
			if ( src[11] ) dst[ 8] = src[11] | pal;
			if ( src[10] ) dst[ 9] = src[10] | pal;
			if ( src[ 9] ) dst[10] = src[ 9] | pal;
			if ( src[ 8] ) dst[11] = src[ 8] | pal;
			if ( src[15] ) dst[12] = src[15] | pal;
			if ( src[14] ) dst[13] = src[14] | pal;
			if ( src[13] ) dst[14] = src[13] | pal;
			if ( src[12] ) dst[15] = src[12] | pal;
		}
	}

#endif
}

enum
{
	CPS3_TRANSPARENCY_PEN_INDEX,
	CPS3_TRANSPARENCY_PEN_INDEX_BLEND
};

// the record drawn last is charged to its lines when the next one comes (the tiles inside it are counted by column)
static void LnFlush()
{
	if (!lnN) return;
	if (bvZoomed) { for (INT32 p = 0; p < 224; p++) if (bvRowS[p] >= lnY && bvRowS[p] < lnY + lnH) lnTile[p] += lnN; }
	else for (INT32 p = lnY < 0 ? 0 : lnY; p < lnY + lnH && p < 224; p++) lnTile[p] += lnN;
	lnN = 0;
}

static void LnRecord(const UINT32 *list, const UINT32 *rec, INT32 gscrolly)
{
	static const INT32 tiles[4] = { 8, 1, 2, 4 };
	const UINT32 v3 = rec[2];
	lnH = ((v3 >> 24) & 127) + 1;
	lnY = (0x3ff - ((list[1] & 0x3ff) + (rec[1] & 0x3ff) + gscrolly) - ((v3 & 0x0300) == 0x0300 ? (lnH + 1) / 2 + 17 : 18)) & 0x3ff;
	if (lnY & 0x200) lnY -= 0x400;
	if (tiles[(v3 >> 2) & 3] == 1 && (tiles[v3 & 3] == 1 || (v3 & 0x0300) != 0x0300)) lnH = ((lnH - 1) & 31) + 1;   // as the record is drawn
	lnN = tiles[v3 & 3];
}

static void LnMap(INT32 p, const UINT32 *regs) { if ((UINT32)p < 224 && (regs[1] & 0x8000)) { lnTile[p] += ((regs[1] >> 16) & 0x3ff) + 1; lnLays[p]++; } }

static void cps3_drawgfxzoom_2(UINT32 code, UINT32 pal, INT32 flipx, INT32 flipy, INT32 sx, INT32 sy, INT32 scalex, INT32 scaley, INT32 alpha, INT32 transparency)
{
	if (!scalex || !scaley) return;

	UINT8 * source_base = (UINT8 *) RamCRam + code * 256;
	
	INT32 sprite_screen_height = (scaley * 16 + 0x8000) >> 16;
	INT32 sprite_screen_width  = (scalex * 16 + 0x8000) >> 16;
	if (sprite_screen_width && sprite_screen_height) {
		// compute sprite increment per screen pixel
		INT32 dx = (16 << 16) / sprite_screen_width;
		INT32 dy = (16 << 16) / sprite_screen_height;

		INT32 ex = sx + sprite_screen_width;
		INT32 ey = sy + sprite_screen_height;

		INT32 x_index_base;
		INT32 y_index;

		if( flipx )	{
			x_index_base = (sprite_screen_width - 1) * dx;
			dx = -dx;
		} else
			x_index_base = 0;

		if( flipy )	{
			y_index = (sprite_screen_height - 1) * dy;
			dy = -dy;
		} else 
			y_index = 0;

		{
			if( sx < 0)
			{ /* clip left */
				INT32 pixels = 0-sx;
				sx += pixels;
				x_index_base += pixels*dx;
			}
			if( sy < 0 )
			{ /* clip top */
				INT32 pixels = 0-sy;
				sy += pixels;
				y_index += pixels*dy;
			}
			if( ex > cps3_gfx_max_x+1 )
			{ /* clip right */
				INT32 pixels = ex-cps3_gfx_max_x-1;
				ex -= pixels;
			}
			if( ey > cps3_gfx_max_y+1 )
			{ /* clip bottom */
				INT32 pixels = ey-cps3_gfx_max_y-1;
				ey -= pixels;
			}
		}

		if( ex > sx ) {
			switch( transparency ) {
			case CPS3_TRANSPARENCY_PEN_INDEX:
				for( INT32 y=sy; y<ey; y++ ) {
					if (LnFull(y, lnCol)) { y_index += dy; continue; }
					UINT8 * source = source_base + (y_index>>16) * 16;
					UINT32 * dest = RamScreen + y * 512 * 2;
					INT32 x_index = x_index_base;
					for(INT32 x=sx; x<ex; x++ ) {
#if BE_GFX_CRAM
						UINT8 c = source[ (x_index>>16) ];
#else
						UINT8 c = source[ (x_index>>16) ^ 3 ];
#endif
						if( c )	dest[x] = pal<<alpha | c;
						x_index += dx;
					}
					y_index += dy;
				}
				break;
			case CPS3_TRANSPARENCY_PEN_INDEX_BLEND:
				for( INT32 y=sy; y<ey; y++ ) {
					if (LnFull(y, lnCol)) { y_index += dy; continue; }
					UINT8 * source = source_base + (y_index>>16) * 16;
					UINT32 * dest = RamScreen + y * 512 * 2;
					INT32 x_index = x_index_base;
					for(INT32 x=sx; x<ex; x++ ) {
#if BE_GFX_CRAM
						UINT8 c = source[ (x_index>>16)];
#else
						UINT8 c = source[ (x_index>>16) ^ 3 ];
#endif
						if (c) {
							if (alpha == 6) {
								// board (T-1212, both films of 12-24, all four bits): the pen REPLACES bits 13-16 of the colour
								// index underneath, colour = RAM[(pen << 13) + (i & 0x1fff)]; nothing of them is kept. A pen whose
								// low four bits are 0 (16, 32 ..) leaves the pixel as it is, as before: not measured.
								if (bvOn) { if (c & 0xf) { pkBl[(dest[x] >> 13) & 15][c & 15]++; dest[x] = (dest[x] & 0x1fff) | ((c & 0xf) << 13); } }
								else dest[x] |= (c & 0xf) << 13;
							} else if (bvOn)
								// Panel 3 H7 (B1, proven 4/4 on 2 boards): MAME SSV replace clears bit 16 when 8-bit shadow overwrites 6-bit blend.
								dest[x] = (dest[x] & 0x07fff) | ((c & 1) << 15) | ((pal & 0x1) << 16);
							else
								dest[x] |= ((c & 1) << 15) | ((pal & 0x1) << 16);
						}
						x_index += dx;
					}
					y_index += dy;
				}
				break;
			}
		}
	}
}

// Board (T-1203; panel 6 of probe 2b and the game's FIGHT!, both films of 12-24): a record of cols x rows tiles drawn at
// w x h pixels takes the source pixel under the MIDDLE of each drawn pixel. Down the picture the record is one piece: drawn
// line y shows art line floor(16 rows (2 y + 1) / (2 h)). Across, every tile stands for itself: tile k starts at
// floor(k w / cols), ends where the next one starts, and its own width t samples it: floor((16 x + 8) / t). The two agree
// wherever w is a multiple of cols (all of panel 6); the messages at 110, 98 and 86 over four tiles tell them apart (18
// records in 3 film frames, each fits this law best of 100 tried; at the middle +- 1/16 pixel the vertical one fits worse).
// A flipped record: the source pixel's number is mirrored (a flipped one with w no multiple of cols: not measured).
// A column's width counts modulo 32 like a single tile's, 0 as 32, and the next column stands right behind it: four tiles asked
// at 1 pixel in all draw 32 + 32 + 32 + 1 (panel 2's G7, both films). No record of the game's asks for less than a pixel a column.
// tile0: the record's first tile (already a multiple of its tile count), the tiles run down each column, then across.
static void cps3_drawrecord_board(UINT32 tile0, INT32 cols, INT32 rows, UINT32 pal, INT32 flipx, INT32 flipy, INT32 sx, INT32 sy, INT32 w, INT32 h, INT32 gran, INT32 transparency)
{
	INT16 srcx[128];
	INT32 x0 = sx < 0 ? -sx : 0, x1 = 0;
	for (INT32 k = 0; k < cols; k++) {
		// T-1427 PV N2: a column asked for at 64 pixels or more is drawn as one of 32 whose last pixel is missing: 31 wide (64 on both films of
		// probe 2b, 79 and 128 on probe 1's: rows C7, N2). Under 64 the width counts modulo 32, 0 as 32 (15 .. 32, 48).
		const INT32 ask = ((k + 1) * w) / cols - (k * w) / cols, t = ((ask - 1) & 31) + 1;
		const INT32 full = ask >= 64 ? 32 : t, wide = ask >= 64 ? 31 : t;
		for (INT32 x = 0; x < wide; x++) {
			const INT32 s = 16 * k + (16 * x + 8) / full;
			srcx[x1 + x] = (INT16)(flipx ? 16 * cols - 1 - s : s);
		}
		x1 += wide;
	}
	if (sx + x1 > cps3_gfx_max_x + 1) x1 = cps3_gfx_max_x + 1 - sx;
	for (INT32 row = (bvZoomed || sy < 0) ? 0 : sy; row <= cps3_gfx_max_y; row++) {
		const INT32 y = (bvZoomed ? bvRowS[row] : row) - sy;
		if (y < 0) continue;
		if (y >= h) break;
		if (LnFull(row, 0)) continue;
		INT32 v = (8 * rows * (2 * y + 1)) / h;
		if (flipy) v = 16 * rows - 1 - v;
		UINT32 *dest = RamScreen + row * 512 * 2 + sx;
		for (INT32 x = x0; x < x1; x++) {
			const INT32 u = srcx[x];
			if (LnFull(row, flipx ? cols - 1 - (u >> 4) : u >> 4)) continue;
			const UINT8 *source = (UINT8 *)RamCRam + ((tile0 + (u >> 4) * rows + (v >> 4)) & 0x7fff) * 256 + (v & 15) * 16;
#if BE_GFX_CRAM
			const UINT8 c = source[u & 15];
#else
			const UINT8 c = source[(u & 15) ^ 3];
#endif
			if (!c) continue;
			if (transparency == CPS3_TRANSPARENCY_PEN_INDEX) dest[x] = pal << gran | c;
			else if (gran == 6) { if (c & 0xf) { pkBl[(dest[x] >> 13) & 15][c & 15]++; dest[x] = (dest[x] & 0x1fff) | ((c & 0xf) << 13); } }   // as in cps3_drawgfxzoom_2
			else dest[x] = (dest[x] & 0x07fff) | ((c & 1) << 15) | ((pal & 0x1) << 16);   // Panel 3 H7 (B1): MAME SSV replace
		}
	}
}

// Board (T-1203, films of 12-24, chapters 0D and 15): a six-bit map cell (0x200) draws pen AND 63, pens 64, 128 and 192 nothing.
static void cps3_drawmapline6_board(UINT32 code, UINT32 pal, INT32 flipx, INT32 x, INT32 subline, INT32 row)
{
	UINT32 *dst = RamScreen + row * 1024 + x;
	const UINT8 *src = (UINT8 *)RamCRam + code * 256 + 16 * subline;
	UINT32 over = 0;	// pens over 63, for the picture check
	for (INT32 i = 0; i < 16; i++) {
#if BE_GFX_CRAM
		const UINT8 c = src[flipx ? 15 - i : i];
#else
		const UINT8 c = src[(flipx ? 15 - i : i) ^ 3];
#endif
		over += c >> 6 ? 1 : 0;
		if (c & 63) dst[i] = (c & 63) | pal;
	}
	PkMapPens(code, pal, over);
}

// drawline: the scene line, row: where it stands in RamScreen (the same unless a board's picture is zoomed)
static void cps3_draw_tilemapsprite_line(INT32 drawline, INT32 row, UINT32 * regs )
{
	INT32 scrolly = ((regs[0] & 0x0000ffff) >> 0) + 4;
	INT32 line = (drawline + scrolly) & 0x3ff;

	if (!(regs[1] & 0x00008000)) return;
	if (bvOn && (regs[1] & 0x4000) && (regs[1] & 0x3fff)) BvTmapLowBits(regs);

	const UINT32 mapbase  = ((regs[2] & 0x007f0000) >> 16) << 10;
	const UINT32 linebase = ((regs[2] & 0x7f000000) >> 24) << 10;
	const UINT32 ctrl     = regs[1] & 0x0000ffff;
	const INT32  lscr_en  = (ctrl & 0x4000) != 0;
	const INT32  lzoom_en = bvOn && ((ctrl & 0x2000) != 0);

	const INT32 tileline    = (line / 16) + 1;
	const INT32 tilesubline = line & 15;

	// C9 low bits (0x03FF, scrn_line_prm): line-table index offset (0/457,984 color errors across all 11 Panel 4 phases).
	const UINT32 line_idx = (UINT32)(line + 16 + (bvOn && lscr_en ? (INT32)(ctrl & 0x03ff) : 0)) & 0x3ff;
	const UINT32 line_ent = (lscr_en || lzoom_en) ? RamSpr[linebase + line_idx] : 0;

	INT32 scrollx = (regs[0] & 0xffff0000) >> 16;
	if (lscr_en) {
		scrollx += (line_ent >> 16) & 0x3ff;
	}

	if (row < 0 || row > cps3_gfx_max_y + 4) return;

	if (lzoom_en) {
		// C9 bit 0x2000 (per-line horizontal zoom): unified 5-bit per-tile DDA scaler (ask>=64 -> 31 px, post-scale fine scroll).
		const INT32 cols = ((regs[1] >> 16) & 0x03ff) + 1;
		const INT32 W    = (INT32)(line_ent & 0xffff) + 1;
		const INT32 base_tile = (scrollx >> 4) & 63;
		INT32 pos = -(scrollx & 15);
		UINT32 *dst = RamScreen + row * 1024;

		for (INT32 k = 0; k < cols; k++) {
			if (LnFull(row, k)) break;
			if (pos > cps3_gfx_max_x) break;

			const INT32 ask  = ((k + 1) * W) / cols - (k * W) / cols;
			const INT32 t    = ((ask - 1) & 31) + 1;
			const INT32 full = (ask >= 64) ? 32 : t;
			const INT32 wide = (ask >= 64) ? 31 : t;

			const UINT32 dat    = RamSpr[mapbase + ((tileline & 63) * 64) + ((base_tile + k) & 63)];
			const UINT32 tileno = (dat & 0xfffe0000) >> 17;
			const INT32  bpp    = (dat & 0x00000200) >> 9;
			const UINT32 pal    = (dat & 0x000001ff) << (bpp ? 6 : 8);
			const INT32  yflip  = (dat & 0x00000800) >> 11;
			const INT32  xflip  = (dat & 0x00001000) >> 12;
			const INT32  sy     = yflip ? (15 - tilesubline) : tilesubline;
			const UINT8 *src    = (UINT8 *)RamCRam + (tileno & 0x7fff) * 256 + sy * 16;

			for (INT32 x = 0; x < wide; x++) {
				const INT32 sx = pos + x;
				if (sx < 0) continue;
				if (sx > cps3_gfx_max_x) break;
				INT32 u = (16 * x + 8) / full;
				if (u > 15) u = 15;
				if (xflip) u = 15 - u;
#if BE_GFX_CRAM
				UINT8 c = src[u];
#else
				UINT8 c = src[u ^ 3];
#endif
				if (bpp) c &= 63;
				if (c) dst[sx] = pal | c;
			}
			pos += wide;
		}
		return;
	}

	for (INT32 x=0;x<(cps3_gfx_max_x/16)+2;x++) {
		if (LnFull(row, x)) break;

		const UINT32 dat    = RamSpr[mapbase+((tileline&63)*64)+((x+scrollx/16)&63)];
		const INT32  tileno = (dat & 0xfffe0000)>>17;
		INT32        colour = (dat & 0x000001ff)>>0;
		const INT32  bpp    = (dat & 0x00000200)>>9;
		const INT32  yflip  = (dat & 0x00000800)>>11;
		const INT32  xflip  = (dat & 0x00001000)>>12;

		if (!bpp) colour <<= 8;
		else colour <<= 6;

		if (bvOn && bpp) cps3_drawmapline6_board(tileno, colour, xflip, (x*16)-scrollx%16, yflip ? 15 - tilesubline : tilesubline, row);
		else cps3_drawgfxzoom_1(tileno,colour,xflip,yflip,(x*16)-scrollx%16,row-tilesubline, row);
	}
}

// Presentation mode 2. The VBlank handler (ROM 0612DDCC) derives the eight global scroll pairs from these
// RAM sources before it triggers the sprite-list DMA. 0612E610 also writes the four tilemap scroll pairs;
// they must use that same latch or scrolling separates their pixel sampling from the live clipping windows
// (T-0227, Ryu's sky). Other register fields retain their current values. Global-pair validation:
// our notes; tilemap-pair evidence: our notes.
static UINT32 Cps3NextLatchRegs[0x40];

static inline UINT16 Cps3MainWord(UINT32 addr)
{
	return (UINT16)((RamMain[(addr - 0x02000000) ^ 3] << 8) | RamMain[(addr + 1 - 0x02000000) ^ 3]);
}

static UINT32 *Cps3PredictNextLatchRegs()
{
	memcpy(Cps3NextLatchRegs, RamVReg, sizeof(Cps3NextLatchRegs));
	for (INT32 i = 0; i < 8; i++) {
		UINT16 x = (Cps3MainWord(0x0206A088 + i * 16) - Cps3MainWord(0x0200DCD2) + Cps3MainWord(0x0200DCD6)) & 1023;
		UINT16 y = (Cps3MainWord(0x0206A090 + i * 16) + Cps3MainWord(0x0200DCD4) + Cps3MainWord(0x0200DCD8) - 2) & 1023;
		Cps3NextLatchRegs[i] = ((UINT32)x << 16) | y;
	}
	for (INT32 i = 0; i < 4; i++) {
		UINT16 x = (Cps3MainWord(0x0206A108 + i * 16) + Cps3MainWord(0x0200DCD2) + Cps3MainWord(0x0200DCDE)) & 1023;
		INT32 yoffset = RamMain[5 ^ 3] ? 4 : Cps3MainWord(0x0200DCE0) - 260;
		UINT16 y = (-Cps3MainWord(0x0206A110 + i * 16) + Cps3MainWord(0x0200DCD4) + yoffset) & 1023;
		Cps3NextLatchRegs[8 + i * 4] = ((UINT32)x << 16) | y;
	}
	if (bvOn) {
		// board (lane E 12-17, the film's F16): the VBlank handler's tilemap pass (0612E610, after the sprite-list latch,
		// before the scan-out) writes each tilemap's words 1 and 2 too, and the board shows them with that latched list:
		// at every 2I super start the handler turns tilemaps 0 and 1 off one frame before the list holds the super's
		// screen, and the board shows that frame's background black. Predicted from the RAM the pass reads: its enable
		// pass 0612E14C when byte 0206A1E0 is set (masks 06605548 / bits 0660554A, from word 0206A1DE), the shadows
		// 0206A154 + 10k, the line words 0206A1BE / 0206A1CE + 4k and the map / line bases 0206A184 / 0206A188 + 16k.
		UINT16 sh6[4];
		for (INT32 k = 0; k < 4; k++) sh6[k] = Cps3MainWord(0x0206A15A + k * 10);
		if (RamMain[(0x0206A1E0 - 0x02000000) ^ 3]) {
			const UINT8 *rom = cps3_isSpecial ? RomGame : RomGame_D;
			UINT16 v = Cps3MainWord(0x0206A1DE);
			for (INT32 j = 0; j < 3; j++) {
				UINT16 mask = *(UINT16 *)(rom + ((0x00605548 + j * 4) ^ 2));
				UINT16 bits = *(UINT16 *)(rom + ((0x0060554A + j * 4) ^ 2));
				for (INT32 k = 0; k < 4; k++, mask <<= 1) {
					if ((v & mask) == mask) sh6[k] |= bits; else sh6[k] &= ~bits;
				}
			}
		}
		for (INT32 k = 0; k < 4; k++) {
			UINT16 w4 = Cps3MainWord(0x0206A158 + k * 10);
			UINT16 w6 = (sh6[k] & 0xF000) | (Cps3MainWord(0x0206A1BE + k * 4) & 1023) | (Cps3MainWord(0x0206A1CE + k * 4) & 0x0C00);
			UINT16 w8 = Cps3MainWord(0x0206A15C + k * 10);
			UINT32 a = ((UINT32)Cps3MainWord(0x0206A184 + k * 16) << 16) | Cps3MainWord(0x0206A186 + k * 16);
			UINT32 b = ((UINT32)Cps3MainWord(0x0206A188 + k * 16) << 16) | Cps3MainWord(0x0206A18A + k * 16);
			if (a) w8 = (UINT16)(((INT32)(a + 0xDC000000u) >> 12) & 127);
			if (b) w8 |= (UINT16)(((INT32)(b + 0xDC000000u) >> 4) & 0x7F00);
			Cps3NextLatchRegs[9 + k * 4] = ((UINT32)w4 << 16) | w6;
			Cps3NextLatchRegs[10 + k * 4] = ((UINT32)w8 << 16) | (RamVReg[10 + k * 4] & 0xffff);
		}
		// check (log only): what the previous picture drew against what this frame's handler wrote
		static UINT32 prevPred[24]; static INT32 havePrev = 0; static UINT32 prevFrame = 0;
		if (havePrev && prevFrame + 1 == (UINT32)nCurrentFrame) {
			for (INT32 w = 0; w < 24; w++) {
				if (w >= 8 && ((w - 8) & 3) == 3) continue;
				if (prevPred[w] != RamVReg[w]) BvLogLine(BVK_PREDICT, "register word %d: drawn %08X, written %08X", w, prevPred[w], RamVReg[w]);
			}
		}
		memcpy(prevPred, Cps3NextLatchRegs, sizeof prevPred); havePrev = 1; prevFrame = (UINT32)nCurrentFrame;
	}
	return Cps3NextLatchRegs;
}

// Presentation 3 (T-0300). The next VBlank handler first calls 0613809A (at 06000594): when no DMA is busy
// (240C000C & 6) and the queue state word 0207603C is clear, it starts the drain half's next character batch
// (06138168 kind 1: half 02078A3C, up to 341 queued 12-byte requests from 02076044 + half * 0xFFC). Only then
// does it write the registers predicted above (06005C00) and trigger the sprite-list DMA (0613696C at
// 060005B0). Emulated character DMA completes at its trigger, so that batch is in character RAM at the latch.
// Presentation 3 decodes that batch into character RAM for the draw and then puts back every byte it wrote
// and the decoder state: display only, nothing reaches savestates, netplay or replays.
#define CPS3_PRESENT_MARGIN 512      // RLE runs can end past a request's length (process_byte, ProcessByte8)
static UINT32 Cps3PresentSpan[341][3];  // byte offset, length, undo offset
static INT32 Cps3PresentSpans;
static INT32 Cps3PresentBatchRequests;  // requests decoded for this draw (diagnostics)

static inline UINT32 Cps3MainLong(UINT32 addr)
{
	return ((UINT32)Cps3MainWord(addr) << 16) | Cps3MainWord(addr + 2);
}

static void Cps3PresentApplyBatch()
{
	Cps3PresentSpans = 0;
	Cps3PresentBatchRequests = 0;
	if ((bvOn ? BvBusyPure() : (dma_timer > 0 || (dma_status & 6))) || Cps3MainLong(0x0207603C)) return;
	UINT32 half = Cps3MainLong(0x02078A3C);
	if (half > 1) return;
	UINT32 count = Cps3MainLong(0x0207803C + half * 4);
	UINT32 first = Cps3MainLong(0x02078044 + half * 4);
	if (count > 341) count = 341;
	if (!count || first > 341 || count > 341 - first) return;
	if (!Cps3PresentUndo) Cps3PresentUndo = (UINT8 *)BurnMalloc(0x800000);
	if (!Cps3PresentUndo) return;
	UINT8 *cram = (UINT8 *)RamCRam;
	const UINT32 table = chardma_table_address;
	const INT32 normal = last_normal_byte;
	const UINT16 b1 = lastb, b2 = lastb2;
	UINT32 used = 0;
	for (UINT32 i = 0; i < count; i++) {
		UINT32 at = 0x02076044 + (INT16)(half * 0xFFC) + (INT16)(12 * (first + i));
		UINT32 dat1 = Cps3MainLong(at), dat2 = Cps3MainLong(at + 4), dat3 = Cps3MainLong(at + 8);
		if (dat1 == 0x01000000) break;	// end of list marker, as cps3_process_character_dma
		UINT32 real_source = (dat3 << 1) - 0x400000;
		UINT32 real_destination = dat2 << 3;
		UINT32 real_length = ((dat1 & 0x001fffff) + 1) << 3;
		UINT32 mode = dat1 & 0x00e00000;
		if (mode == 0x00800000) { chardma_table_address = real_source; continue; }
		if (mode != 0x00400000 && mode != 0x00600000 && mode != 0) continue;
		UINT32 lo = real_destination & ~3u, hi = real_destination + real_length + CPS3_PRESENT_MARGIN;
		if (real_destination >= 0x800000 || hi > 0x800000 || used + (hi - lo) > 0x800000) break;   // never near the top in sfiii3
		if (mode == 0 && real_source + real_length > cps3_data_rom_size) break;
		memcpy(Cps3PresentUndo + used, cram + lo, hi - lo);
		Cps3PresentSpan[Cps3PresentSpans][0] = lo;
		Cps3PresentSpan[Cps3PresentSpans][1] = hi - lo;
		Cps3PresentSpan[Cps3PresentSpans][2] = used;
		Cps3PresentSpans++;
		used += hi - lo;
		if (mode == 0x00400000) cps3_do_char_dma(real_source, real_destination, real_length);
		else if (mode == 0x00600000) cps3_do_alt_char_dma(real_source, real_destination, real_length);
		else for (UINT32 j = 0; j < real_length; j++) cram[real_destination + j] = RomUser[(real_source + j) ^ 3];
		Cps3PresentBatchRequests++;
	}
	chardma_table_address = table;
	last_normal_byte = normal;
	lastb = b1; lastb2 = b2;
}

static void Cps3PresentRestore()
{
	UINT8 *cram = (UINT8 *)RamCRam;
	for (INT32 i = Cps3PresentSpans - 1; i >= 0; i--)
		memcpy(cram + Cps3PresentSpan[i][0], Cps3PresentUndo + Cps3PresentSpan[i][2], Cps3PresentSpan[i][1]);
	Cps3PresentSpans = 0;
}

static INT32 Cps3Is3sProgram()
{
	if (!RomGame_D) return 0;
	const UINT32 *p = (const UINT32 *)RomGame_D;
	return p[0x880 / 4] == 0x28026040u && p[0x884 / 4] == 0x88008d1bu;
}

static INT32 Cps3PresentationMode()
{
	if (strcmp(BurnDrvGetTextA(DRV_NAME), "sfiii3nr1") != 0 || !Cps3Is3sProgram())
		return (nInfiniteCps3ZeroFrame == 1) ? 1 : 0; // RAM predictor is sfiii3nr1-specific; test ROMs use clean board latch
	static INT32 diagnostic = -2;
	if (diagnostic == -2) {
		const char *s = getenv("INFINITE_CPS3_PRESENT");
		diagnostic = (s && s[0] >= '0' && s[0] <= '3' && !s[1]) ? s[0] - '0' : -1;
		const char *log = getenv("INFINITE_CPS3_PRESENT_LOG");
		if (log && *log) Cps3PresentLog = fopen(log, "w");
	}
	return diagnostic >= 0 ? diagnostic : 3;
}

// Diagnostics: FNV-1a of the sprite list as the draw walks it, of the registers it uses (global scroll 0-7,
// tilemap 8-23) and of every sprite cell's character tiles. 'P' = what a presentation drew at the end of a
// frame, 'L' = the first sprite-list latch of a frame (SprList, RamVRegBuf, character RAM at that moment).
// Presentation 3 is exact when each frame's P equals the next frame's L.
static UINT32 Cps3Fnv(UINT32 h, const void *data, UINT32 n)
{
	const UINT8 *b = (const UINT8 *)data;
	while (n--) { h ^= *b++; h *= 16777619u; }
	return h;
}

static void Cps3PresentHashes(char kind, const UINT32 *list, const UINT32 *regs)
{
	static const UINT32 sizes[4] = { 8, 1, 2, 4 };
	UINT32 hl = 2166136261u, ht = 2166136261u, cells = 0;
	for (UINT32 top = 0; top < 0x2000 / 4; top += 4) {
		hl = Cps3Fnv(hl, list + top, 16);
		UINT32 command = list[top];
		if (command & 0x80000000) break;
		UINT32 start = (command & 0x00007ff0) << 2, count = (command >> 16) & 511;
		if (start + count * 4 > 0x80000 / 4) break;
		hl = Cps3Fnv(hl, list + start, count * 16);
		for (UINT32 i = 0; i < count; i++) {
			const UINT32 *cell = list + start + i * 4;
			UINT32 x = cell[2] & 3, y = (cell[2] >> 2) & 3;
			if (!x || !y) continue;
			UINT32 tile = (cell[0] & 0xfffe0000) >> 17, tiles = sizes[x] * sizes[y];
			if (tile + tiles > 0x8000) continue;
			ht = Cps3Fnv(ht, (UINT8 *)RamCRam + tile * 256, tiles * 256);
			cells++;
		}
	}
	fprintf(Cps3PresentLog, "%c %d %08x %08x %08x %u %d\n", kind, Cps3PresentFrame, hl, Cps3Fnv(2166136261u, regs, 24 * 4), ht, cells,
		kind == 'P' ? Cps3PresentBatchRequests : -1);
	if (getenv("INFINITE_CPS3_PRESENT_REGS")) {
		fprintf(Cps3PresentLog, "%c%c %d", kind, kind, Cps3PresentFrame);
		for (INT32 i = 0; i < 24; i++) fprintf(Cps3PresentLog, " %08x", regs[i]);
		fprintf(Cps3PresentLog, "\n");
	}
	fflush(Cps3PresentLog);
}

static void Cps3PresentLatchLog()
{
	Cps3PresentHashes('L', SprList, RamVRegBuf);
}

// diagnostic (INFINITE_CPS3_PICTURE_CHECK), T-1427 PV N1 / N2: a record of a shape that is on no film is drawn by the nearest law and named here
static void PkUnproven(UINT32 tile, UINT32 size, INT32 cols, INT32 rows, INT32 w, INT32 h, INT32 fx, INT32 fy)
{
	const INT32 with = (size & 0x0300) == 0x0300;
	if ((!with && (fy || (fx && cols * rows == 1))) || (cols == 1 && w > 32 && w < 64 && w != 48) || (cols == 2 && w == 128) || (rows == 2 && h > 64)
		|| (rows == 1 && h > 32 && h != 34 && h != 48 && h != 64 && h != 128))
		if (PkNew(5 + (fx | fy << 1), tile, size)) fprintf(pkFile, "U %u %04X %08X mirrored %d%d %s\n", (UINT32)nCurrentFrame, tile, size, fx, fy, with ? "with 0300" : "without 0300");
}

INT32 DrvCps3Draw()
{
	UINT32 fullscreenzoom = RamVReg[ 6 * 4 + 3 ] & 0xff;
	UINT32 fullscreenzoomwidecheck = RamVReg[6 * 4 + 1];

	BurnDrvGetVisibleSize(&cps3_gfx_width, &cps3_gfx_height);

	if (((fullscreenzoomwidecheck & 0xffff0000) >> 16) == 0x0265 || strcmp(BurnDrvGetTextA(DRV_NAME), "sfiii3ws") == 0)
	{
		INT32 Width, Height;
		BurnDrvGetVisibleSize(&Width, &Height);
		
		if (Width != 496) {
			BurnDrvSetVisibleSize(496, 224);
			BurnDrvSetAspect(16, 9);
			ReinitialiseVideo();
			return 1;
		}
	} else {
		INT32 Width, Height;
		BurnDrvGetVisibleSize(&Width, &Height);
		
		if (Width != 384) {
			BurnDrvSetVisibleSize(384, 224);
			BurnDrvSetAspect(4, 3);
			ReinitialiseVideo();
			return 1;
		}
	}
	
	// Board: like the scrolls and the tilemap words (Cps3PredictNextLatchRegs), the zoom belongs to the next VBlank handler: it
	// latches the list (0613696C) and then stores the zoom words from 0200DCB4 when byte 0200DCD0 is set (06005FB8), before the
	// scan-out. Without it a moving zoom stands one frame behind its own picture.
	if (bvOn && Cps3PresentationMode() >= 2 && RamMain[(0x0200DCD0 - 0x02000000) ^ 3]) fullscreenzoom = Cps3MainWord(0x0200DCBA) & 0xff;
	if (fullscreenzoom > 0x80) fullscreenzoom = 0x80;
	UINT32 fsz = (fullscreenzoom << (16 - 6));
	
	cps3_gfx_max_x = ((cps3_gfx_width * fsz)  >> 16) - 1;	// 384 ( 496 for SFIII2 Only)
	cps3_gfx_max_y = ((cps3_gfx_height * fsz) >> 16) - 1;	// 224
	// Board: the two line counters of a zoomed picture (bvRowS above). The text layer is not zoomed.
	bvZoomed = bvOn && fsz && fsz != 0x10000;
	if (bvZoomed) {
		cps3_gfx_max_y = cps3_gfx_height - 1;
		for (INT32 p = 0; p < 224; p++) {
			bvRowS[p] = (INT16)((INT32)(((p + 19) * fsz) >> 16) - 19);
			bvRowM[p] = (INT16)((INT32)(((p + 20) * fsz) >> 16) - 20);
		}
	}
	// Board, MONITOR FLIP (T-1203; chapter 0E of probe 2b, both films of 12-24): register 040C0068 bit 0080 turns the picture. The chip
	// counts its lines and columns as always (c = floor((q + 19) z / 64) on drawn line q for the sprites, q + 20 for the maps) and
	// runs through the scene the other way: sprites show line -20 - c, maps -21 - c, column 383 - floor(j z / 64); the game adds
	// 262 to the sprites' and 264 to the maps' scroll for it. Here the scene is drawn upright with those two taken off again, and the
	// finished picture, text layer included, is turned at the end.
	const bool bvFlip = bvOn && fsz && (RamVReg[0x68 / 4] & 0x00800000);
	if (bvFlip) {
		cps3_gfx_max_x = cps3_gfx_width - 1;
		if (bvZoomed) for (INT32 p = 0; p < 224; p++) {
			bvRowS[p] = (INT16)(242 - (INT32)(((223 - p + 19) * fsz) >> 16));
			bvRowM[p] = (INT16)(243 - (INT32)(((223 - p + 20) * fsz) >> 16));
		}
	}

	if (nBurnLayer & 1)
	{
		UINT32 * pscr = RamScreen;
		INT32 clrsz = (cps3_gfx_max_x + 1) * sizeof(INT32);
		for(INT32 yy = 0; yy<=cps3_gfx_max_y; yy++, pscr += 512*2)
			memset(pscr, 0, clrsz);
	}
	else
	{
		Cps3CurPal[0x20000] = BurnHighCol(0xff, 0x00, 0xff, 0);

		INT32 i;
		for (i = 0; i < 1024 * 448; i++) {
			RamScreen[i] = 0x20000;
		}
	}

	INT32 nPresent = Cps3PresentationMode();
	// T-0245: the decode is display only (not emulated state), so CRAM page tracking pauses for it and
	// resumes once Cps3PresentRestore has put every byte back (QA builds compare all 8 MiB there).
	const bool cramTracked = cramTrackingActive;
	if (nPresent == 3) { cramTrackingActive = false; Cps3PresentApplyBatch(); }
	UINT32 *SprSrc = ((nPresent || (cps3_fake_dip & 1)) ? RamSpr : SprList);
	UINT32 *presentRegs = (nPresent >= 2) ? Cps3PredictNextLatchRegs() : (nPresent ? RamVReg : RamVRegBuf);
	if (bvFlip) {
		static UINT32 turned[0x40];
		memcpy(turned, presentRegs, 8 * 4);
		memcpy(turned + 8, (nPresent >= 2 ? presentRegs : RamVReg) + 8, 0x38 * 4);
		for (INT32 k = 0; k < 8; k++) turned[k] = (turned[k] & 0xffff0000) | ((turned[k] - 262) & 0x3ff);
		for (INT32 k = 8; k < 24; k += 4) turned[k] = (turned[k] & 0xffff0000) | ((turned[k] - 264) & 0x3ff);
		presentRegs = turned;
	}
	if (Cps3PresentLog) Cps3PresentHashes('P', SprSrc, presentRegs);

	// Draw Sprites
	memset(lnTile, 0, sizeof lnTile); memset(lnLays, 0, sizeof lnLays); lnN = 0;
	{
		for (INT32 i=0x00000/4;i<0x2000/4;i+=4) {

			if (SprSrc[i+0]&0x80000000) break;

			INT32 gscroll		= (SprSrc[i+0]&0x70000000)>>28;
			INT32 length		= (SprSrc[i+0]&0x01ff0000)>>14; // how many entries in the sprite table
			UINT32 start		= (SprSrc[i+0]&0x00007ff0)>>4;

			INT32 xpos			= (SprSrc[i+1]&0x03ff0000)>>16;
			INT32 ypos			= (SprSrc[i+1]&0x000003ff)>>0;

			INT32 whichbpp		= (SprSrc[i+2]&0x40000000)>>30; // not 100% sure if this is right, jojo title / characters
			INT32 whichpal		= (SprSrc[i+2]&0x20000000)>>29;
			INT32 global_xflip	= (SprSrc[i+2]&0x10000000)>>28;
			INT32 global_yflip	= (SprSrc[i+2]&0x08000000)>>27;
			INT32 global_alpha	= (SprSrc[i+2]&0x04000000)>>26; // alpha / shadow? set on sfiii2 shadows, and big black image in jojo intro
			INT32 global_bpp	= (SprSrc[i+2]&0x02000000)>>25;
			INT32 global_pal	= (SprSrc[i+2]&0x01ff0000)>>16;

			UINT32 *displayRegs = presentRegs;
			INT32 gscrollx		= (displayRegs[gscroll]&0x03ff0000)>>16;
			INT32 gscrolly		= (displayRegs[gscroll]&0x000003ff)>>0;
			
			start = (start * 0x100) >> 2;
		
			for (INT32 j=0; j<length; j+=4) {
				
				UINT32 value1 = (SprSrc[start+j+0]);
				UINT32 value2 = (SprSrc[start+j+1]);
				UINT32 value3 = (SprSrc[start+j+2]);

				INT32 tilestable[4] = { 8,1,2,4 };

				UINT32 tileno = (value1&0xfffe0000)>>17;
				INT32 flipx = (value1 & 0x00001000)>>12;
				INT32 flipy = (value1 & 0x00000800)>>11;
				INT32 alpha = (value1 & 0x00000400)>>10; //? this one is used for alpha effects on warzard
				INT32 bpp =   (value1 & 0x00000200)>>9;
				INT32 pal =   (value1 & 0x000001ff);

				INT32 count;
				INT32 xpos2 = (value2 & 0x03ff0000)>>16;
				INT32 ypos2 = (value2 & 0x000003ff)>>0;

				INT32 ysizedraw2 = ((value3 & 0x7f000000)>>24) + 1;
				INT32 xsizedraw2 = ((value3 & 0x007f0000)>>16) + 1;
				INT32 xx,yy;

				INT32 ysize2 = ((value3 & 0x0000000c)>>2);
				INT32 xsize2 = ((value3 & 0x00000003)>>0);
				UINT32 xinc,yinc;

				LnFlush();
				if (ysize2==0) continue;

				if (xsize2==0)
				{
					if (nBurnLayer & 1)
					{
						INT32 tilemapnum = ((value3 & 0x00000030)>>4);
						UINT32 * regs = ((nPresent >= 2 || bvFlip) ? presentRegs : RamVReg) + 8 + tilemapnum * 4;

						if (bvZoomed) {
							// the record's lines are counted by the sprites' counter (LIKELY: it stands in their list), the map's by its own
							for (INT32 p = 0; p < 224; p++) {
								if (((bvRowS[p] + 19 + ypos2 + gscrolly) & 0x3ff) > ysizedraw2) continue;
								cps3_draw_tilemapsprite_line(bvRowM[p], p, regs);
								if (((bvRowS[p] + 19 + ypos2 + gscrolly) & 0x3ff) < ysizedraw2) LnMap(p, regs);
								if (pkFile && (regs[1] & 0x8000)) PkMapLine(bvRowS[p], tilemapnum);
							}
						} else for (yy = 0; yy <= ysizedraw2; yy++)
						{
							INT32 cury_pos = ypos2 + gscrolly - yy;
							cury_pos = ~cury_pos;
							cury_pos -= 18;
							cury_pos &= 0x3ff;

							if (cury_pos >= 0 && cury_pos <= cps3_gfx_max_y+1) {
								cps3_draw_tilemapsprite_line(cury_pos, cury_pos, regs);
								if (yy < ysizedraw2) LnMap(cury_pos, regs);
								if (pkFile && (regs[1] & 0x8000)) PkMapLine(cury_pos, tilemapnum);
							}
						}
					}
				} else {
					if (~nSpriteEnable & 1) continue;
					LnRecord(SprSrc + i, SprSrc + start + j, gscrolly);
					if (pkFile) PkRecord(SprSrc + i, SprSrc + start + j, gscrollx, gscrolly);
					if (pkFile) PkUnproven(tileno, value3, tilestable[xsize2], tilestable[ysize2], xsizedraw2, ysizedraw2, flipx ^ global_xflip, flipy ^ global_yflip);

					if (bvOn && (value3 & 0x0300) != 0x0300) {
						// T-1427 PV N1. A record WITHOUT Capcom's 0x0300 (the 1.2 game writes none; probe 1, live 1.1 and older builds do) stands with
						// its top-left AT its position; for the rest it is drawn like one with 0x0300: n = columns x rows tiles from the first
						// one rounded down to a multiple of n, at the size asked, mirrored in place. One law for the unzoomed (lane F's F6, F8, F26),
						// the zoomed and the flipped (the roll's leaves and EVENTS' plates on probe 1's film: rows N1, F14; G7 of its panel 2: F8).
						// NOT on any film: mirrored top to bottom; one tile alone mirrored: drawn by the same law, named in the board log.
						const INT32 fx = flipx ^ global_xflip, fy = flipy ^ global_yflip;
						const INT32 cols = tilestable[xsize2], rows = tilestable[ysize2], n = cols * rows;
						INT32 bx = (xpos + xpos2 + gscrollx) & 0x3ff; if (bx & 0x200) bx -= 0x400;
						INT32 by = (0x3ff - (ypos + ypos2 + gscrolly) - 18) & 0x3ff; if (by & 0x200) by -= 0x400;
						if (fy || (fx && n == 1)) BvLogLine(BVK_RECORD_FLIP, "tile %05X size %08X", tileno, value3);
						else if (fx || (n > 1 && (xsizedraw2 != 16 * cols || ysizedraw2 != 16 * rows))) BvLogLine(BVK_RECORD, "tile %05X size %08X", tileno, value3);
						UINT32 first = tileno & ~(UINT32)(n - 1);
						cps3_drawrecord_board(first, cols, rows, whichpal ? global_pal : pal, fx, fy, bx, by,
							xsizedraw2, rows == 1 ? ((ysizedraw2 - 1) & 31) + 1 : ysizedraw2,
							(whichbpp ? global_bpp : bpp) ? 6 : 8,
							(global_alpha || alpha) ? CPS3_TRANSPARENCY_PEN_INDEX_BLEND : CPS3_TRANSPARENCY_PEN_INDEX);
						continue;
					}

					ysize2 = tilestable[ysize2];
					xsize2 = tilestable[xsize2];

					if (bvOn) {
						// board (T-1198; probe 2b's panels 5 and 6 and the game on both films of 12-24): a record of n = columns x rows
						// tiles starts at its tile number rounded DOWN to a multiple of n, with Capcom's 0x0300 as without: tile
						// (first & ~(n - 1)) + k. Capcom's own records all start on a multiple. n = 32 and 64 are not measured.
						const INT32 n = xsize2 * ysize2;
						tileno &= ~(UINT32)(n - 1);
						if (bvZoomed || xsizedraw2 != 16 * xsize2 || ysizedraw2 != 16 * ysize2) {
							// drawn at another size than its tiles (or in a zoomed picture): left and top = the middle less half the size, an odd size rounded UP,
							// flipped or not (lane F0's F0-8, FIGHT! on both films; the stock driver rounds the height down, and the width
							// down when flipped). One tile alone counts its size modulo 32 at the place of the size asked (panel 2: 48 asked
							// draws 16, 64 asked 31). A tile
							// of a larger record over 32 pixels is not measured (none in the tour).
							const INT32 fx = flipx ^ global_xflip, fy = flipy ^ global_yflip;
							INT32 bx = (xpos + xpos2 + gscrollx + 1 - (xsizedraw2 + 1) / 2) & 0x3ff;
							INT32 by = (0x3ff - (ypos + ypos2 + gscrolly) - 17 - (ysizedraw2 + 1) / 2) & 0x3ff;
							if (bx & 0x200) bx -= 0x400;
							if (by & 0x200) by -= 0x400;
							cps3_drawrecord_board(tileno, xsize2, ysize2, whichpal ? global_pal : pal, fx, fy, bx, by,
								xsizedraw2, n == 1 ? ((ysizedraw2 - 1) & 31) + 1 : ysizedraw2,
								(whichbpp ? global_bpp : bpp) ? 6 : 8,
								(global_alpha || alpha) ? CPS3_TRANSPARENCY_PEN_INDEX_BLEND : CPS3_TRANSPARENCY_PEN_INDEX);
							continue;
						}
					}

					xinc = ((xsizedraw2)<<16) / ((xsize2));
					yinc = ((ysizedraw2)<<16) / ((ysize2));

					UINT32 xscale = xinc / 16;
					UINT32 yscale = yinc / 16;

					/* Let's approximate to the nearest greater integer value
					 to avoid holes in between tiles */
					if (xscale & 0xffff)    xscale += (1<<16) / 16;
					if (yscale & 0xffff)    yscale += (1<<16) / 16;

					xsize2-=1;
					ysize2-=1;

					flipx ^= global_xflip;
					flipy ^= global_yflip;

					if (!flipx) xpos2 += (xsizedraw2 / 2);
					else xpos2 -= (xsizedraw2 / 2);

					ypos2 += (ysizedraw2 / 2);

					if (!flipx) xpos2 -= ((xsize2 + 1) * xinc) >> 16;
					else  xpos2 += (xsize2 * xinc) >> 16;

					if (flipy) ypos2 -= (ysize2 * yinc) >> 16;

					/* use the palette value from the main list or the sublists? */
					INT32 actualpal = whichpal ? global_pal : pal;

					/* use the bpp value from the main list or the sublists? */
					INT32 color_granularity = ((whichbpp ? global_bpp : bpp) ? 6 : 8);

					INT32 trans = (global_alpha || alpha) ? CPS3_TRANSPARENCY_PEN_INDEX_BLEND : CPS3_TRANSPARENCY_PEN_INDEX;

					{
						count = 0;
						for (xx=0;xx<xsize2+1;xx++) {
							INT32 current_xpos;
							lnCol = flipx ? xsize2 - xx : xx;

							if (!flipx) current_xpos = (xpos + xpos2 + ((xx * xinc) >> 16));
							else current_xpos = (xpos + xpos2 - ((xx * xinc) >> 16));

							current_xpos += gscrollx;
							current_xpos += 1;
							current_xpos &=0x3ff;
							if (current_xpos&0x200) current_xpos-=0x400;

							for (yy=0;yy<ysize2+1;yy++) {
								INT32 current_ypos;

								if (flipy) current_ypos = (ypos + ypos2 + ((yy * yinc) >> 16));
								else current_ypos = (ypos + ypos2 - ((yy * yinc) >> 16));

								current_ypos += gscrolly;
								current_ypos = 0x3ff-current_ypos;
								current_ypos -= 17;
								current_ypos &=0x3ff;

								if (current_ypos&0x200) current_ypos-=0x400;

								{
									cps3_drawgfxzoom_2(tileno+count,actualpal,flipx,flipy,current_xpos,current_ypos,xscale,yscale, color_granularity, trans);
									count++;
								}
							}
						}
					}
				}
			}
		}
	}
	
	LnFlush();
	if (pkFile) PkPicture(fullscreenzoom);   // diagnostic only
	if (!pBurnDraw) { bvAlarmN = 0; if (nPresent == 3) { Cps3PresentRestore(); cramTrackingActive = cramTracked; CramCheck(); } return 0; }   // the picture check alone

	if (bvAlarmN) {
		// board mode: the unmeasured records' boxes, flat, over every sprite and tilemap (nothing blends into them:
		// pen 0x20000 is past the colour memory, the layer-off pen of the stock driver, here the alarm colour)
		Cps3CurPal[0x20000] = BurnHighCol(0xff, 0x00, 0xff, 0);
		for (INT32 k = 0; k < bvAlarmN; k++) {
			INT32 x0 = bvAlarm[k][0], y0 = bvAlarm[k][1], x1 = x0 + bvAlarm[k][2], y1 = y0 + bvAlarm[k][3];
			if (x0 < 0) x0 = 0;
			if (y0 < 0 && !bvZoomed) y0 = 0;
			if (x1 > cps3_gfx_max_x + 1) x1 = cps3_gfx_max_x + 1;
			if (y1 > cps3_gfx_max_y + 1 && !bvZoomed) y1 = cps3_gfx_max_y + 1;
			for (INT32 y = 0; y <= cps3_gfx_max_y; y++) if ((bvZoomed ? bvRowS[y] : y) >= y0 && (bvZoomed ? bvRowS[y] : y) < y1) for (INT32 x = x0; x < x1; x++) RamScreen[y * 1024 + x] = 0x20000;
		}
		bvAlarmLast = bvAlarmN;
		bvAlarmN = 0;
	} else bvAlarmLast = 0;

	if (bvOn && bvTrN && BvTrOn()) {
		// diagnostic (lane E, F16 / F17): the composed index picture, the registers drawn and the colour words
		static const char *sd = NULL; static INT32 sdTried = 0;
		if (!sdTried) { sdTried = 1; sd = getenv("INFINITE_CPS3_SCREEN_DUMP"); }
		if (sd && *sd) {
			char fn[512]; snprintf(fn, sizeof fn, "%s_%u.bin", sd, (UINT32)nCurrentFrame);
			FILE *f = fopen(fn, "wb");
			if (f) {
				UINT32 hdr[4] = { 0x45534344u, (UINT32)nCurrentFrame, (UINT32)nPresent, (UINT32)cps3_gfx_width };
				fwrite(hdr, 4, 4, f);
				fwrite(presentRegs, 4, 64, f); fwrite(RamVReg, 4, 64, f); fwrite(RamVRegBuf, 4, 64, f);
				for (INT32 y = 0; y < 224; y++) fwrite(RamScreen + y * 1024, 4, 512, f);
				fwrite(RamPal, 2, 0x20000, f);
				fwrite(SprSrc, 4, 0x80000 / 4, f);
				fclose(f);
			}
		}
	}

	if (bvOn) {
		// diagnostic (lane E, 12-17, G3 N2): INFINITE_CPS3_PALCHECK=FILE: the host colours against the colour memory at the
		// picture (pens whose cached colour is not their colour word's), one line a frame with the first pens
		static FILE *pcf = NULL; static INT32 pcTried = 0;
		if (!pcTried) { pcTried = 1; const char *e = getenv("INFINITE_CPS3_PALCHECK"); if (e && *e) pcf = fopen(e, "w"); }
		if (pcf) {
			UINT32 n = 0; char buf[400]; INT32 at = 0;
			for (INT32 i = 0; i < 0x20000; i++) {
#ifdef LSB_FIRST
				INT32 data = RamPal[i ^ 1];
#else
				INT32 data = RamPal[i];
#endif
				INT32 r = (data & 0x001F) << 3, g = (data & 0x03E0) >> 2, bb = (data & 0x7C00) >> 7;
				r |= r >> 5; g |= g >> 5; bb |= bb >> 5;
				UINT16 want = (UINT16)BurnHighCol(r, g, bb, 0);
				if (Cps3CurPal[i] != want) {
					if (n < 8 && at < 300) at += snprintf(buf + at, sizeof buf - at, " %05X:%04X/%04X/%04X", i, data & 0xffff, Cps3CurPal[i], want);
					n++;
				}
			}
			if (n) { fprintf(pcf, "frame %u pens %u%s\n", (UINT32)nCurrentFrame, n, buf); fflush(pcf); }
			{
				UINT32 hi = 0, v0 = 0, vmin = 0xffffffffu, vmax = 0;
				for (INT32 y = 0; y <= cps3_gfx_max_y; y++) for (INT32 x = 0; x <= cps3_gfx_max_x; x++) {
					const UINT32 v = RamScreen[y * 1024 + x];
					if (v >= 0x20000) { if (!hi) v0 = v; hi++; if (v < vmin) vmin = v; if (v > vmax) vmax = v; }
				}
				if (hi) { fprintf(pcf, "frame %u pixels with pen >= 0x20000: %u (first %X, %X-%X), alarm boxes %d, layers %X\n", (UINT32)nCurrentFrame, hi, v0, vmin, vmax, bvAlarmLast, nBurnLayer); fflush(pcf); }
			}
		}
	}

	{
		UINT32 srcx, srcy = 0;
		UINT32 * srcbitmap;
		UINT16 * dstbitmap = (UINT16 * )pBurnDraw;

		for (INT32 rendery=0; rendery<224; rendery++) {
			srcbitmap = RamScreen + (bvZoomed ? rendery : (srcy >> 16)) * 1024;
			srcx=0;
			if (bvFlip) for (INT32 j = cps3_gfx_width - 1; j >= 0; j--) {	// j: the column as the turned beam counts it
				const INT32 x = cps3_gfx_width - 1 - (INT32)((j * fsz) >> 16);
				*dstbitmap++ = Cps3CurPal[ x >= 0 ? srcbitmap[x] : 0 ];
			}
			else for (INT32 renderx=0; renderx<cps3_gfx_width; renderx++, dstbitmap ++) {
				*dstbitmap = Cps3CurPal[ srcbitmap[srcx>>16] ];
				srcx += fsz;
			}
			srcy += fsz;
		}
	}
	
	if (nBurnLayer & 2)
	{
		// bank select? (sfiii2 intro)
		INT32 bank = (ss_bank_base & 0x01000000) ? 0x0000 : 0x0800;

		INT32 prev_rowscroll = 0;

		for (INT32 line = 0; line < 224; line++) {
			INT32 y = line / 8;
			INT32 count = (y * 64) + bank;
			// 'combo meter' in JoJo games uses rowscroll
			INT32 rowscroll = RamSS[((line - 1) & 0x1ff) + 0x4000 / 4] >> 16;
			// if neither rowscroll nor count are varying from previous loop, skipping directly to next loop should be fine
			if (rowscroll == prev_rowscroll && (y*8 != line)) continue;
			prev_rowscroll = rowscroll;

			for (INT32 x = 0; x < 64; x++, count++) {
				UINT32 data = RamSS[count]; // +0x800 = 2nd bank, used on sfiii2 intro..
				UINT32 tile = bvOn ? (((data >> 16) & 0xff) | ((data & 1) << 8)) : ((data >> 16) & 0x1ff);   // board: T1/T2
				INT32 pal = (data & 0x003f) >> 1;
				INT32 flipx = data & 0x0080;
				INT32 flipy = data & 0x0040;
				pal += ss_pal_base << 5;

				if (!bvOn && tile == 0) continue; // C14 (T-1455): real CPS3 silicon renders SS tile 0 (64/64 exact match)

				tile+=0x200;

				INT32 effx = (x*8)-rowscroll;
				if (effx < -7 || effx > cps3_gfx_width) continue;
				cps3_drawgfxzoom_0(tile,pal,flipx,flipy,effx,y*8);
			}
		}
	}
	if (bvFlip) {
		for (UINT16 *a = (UINT16 *)pBurnDraw, *b = a + cps3_gfx_width * 224 - 1; a < b; a++, b--) { const UINT16 t = *a; *a = *b; *b = t; }
	}
	if (nPresent == 3) { Cps3PresentRestore(); cramTrackingActive = cramTracked; CramCheck(); }
	return 0;
}

// diagnostic (INFINITE_CPS3_PICTURE_CHECK): the line's tiles of this picture, and with a line of 152 or more the dots that go missing
static void LnCheck()
{
	static UINT16 pic[3][384 * 224];
	UINT8 *b0 = pBurnDraw; const INT32 p0 = nBurnPitch, q0 = nBurnBpp, l0 = lnLimit, lc0 = lnLayCost; FILE *k0 = pkFile;
	INT32 at = 0, band = 0, cut = 0; UINT32 gone[2] = { 0, 0 };
	pkFile = NULL; nBurnPitch = 768; nBurnBpp = 2;
	pBurnDraw = (UINT8 *)pic[0]; lnLimit = 0; lnLayCost = 0; DrvCps3Draw();
	for (INT32 p = 0; p < 224; p++) { if (lnTile[p] > lnTile[at]) at = p; band += lnTile[p] >= 152 && lnTile[p] <= 160; cut += lnTile[p] > 160; }
	if (band + cut) {
		fprintf(k0, "T %u %d@%d/%d band %d cut %d gone", (UINT32)nCurrentFrame, lnTile[at], at, lnLays[at], band, cut);
		static INT32 t[224], l[224]; memcpy(t, lnTile, sizeof t); memcpy(l, lnLays, sizeof l);
		for (INT32 j = 0; j < 2; j++) {
			pBurnDraw = (UINT8 *)pic[1 + j]; lnLimit = j ? LN_BOARD : 151; lnLayCost = j ? 1 : 0; DrvCps3Draw();
			for (INT32 i = 0; i < 384 * 224; i++) gone[j] += pic[0][i] != pic[1 + j][i];
			fprintf(k0, " %u", gone[j]);
		}
		fprintf(k0, " |");
		for (INT32 p = 0, q; p < 224; p = q) { for (q = p + 1; q < 224 && t[q] == t[p] && l[q] == l[p]; q++) {} if (t[p] >= 152) fprintf(k0, " %d-%d=%d/%d", p, q - 1, t[p], l[p]); }
		fputc('\n', k0);
	}
	pBurnDraw = b0; nBurnPitch = p0; nBurnBpp = q0; lnLimit = l0; lnLayCost = lc0; pkFile = k0;
	memset(pkBl, 0, sizeof pkBl); pkPen = 0;
}

INT32 cps3Frame()
{
	// feels a bit hacky, and sfiii2 can change mode without resetting through its service menu,
	// so maybe there is a better way to do this ?
	// sfiii3 got that mode too, but it's heavily glitched so let's keep it hidden -barbudreadmon
	if ( cps3_region_address ) {
		if ((cps3_dip&0x80) == 0x80 && (RomBios[cps3_region_address]&0x80) != 0x80) {
			cps3_reset = 1;
			RomBios[cps3_region_address] |= 0x80;
		}
		else if ((cps3_dip&0x80) != 0x80 && (RomBios[cps3_region_address]&0x80) == 0x80) {
			cps3_reset = 1;
			RomBios[cps3_region_address] &= ~0x80;
		}
	}

	if (cps3_reset)
		Cps3Reset();
		
	if (cps3_palette_change) {
		for(INT32 i=0;i<0x0020000;i++) {
#ifdef LSB_FIRST
			INT32 data = RamPal[i ^ 1];
#else
			INT32 data = RamPal[i];
#endif
			INT32 r = (data & 0x001F) << 3;	// Red
			INT32 g = (data & 0x03E0) >> 2;	// Green
			INT32 b = (data & 0x7C00) >> 7;	// Blue
			r |= r >> 5;
			g |= g >> 5;
			b |= b >> 5;
			Cps3CurPal[i] = BurnHighCol(r, g, b, 0);
		}
		cps3_palette_change = 0;
	}

//	EEPROM[0x11] = 0x100 + (EEPROM[0x11] & 0xff);
//	EEPROM[0x29] = 0x100 + (EEPROM[0x29] & 0xff);

	Cps3Input[0] = 0;
	Cps3Input[1] = 0;
	//Cps3Input[2] = 0;
	Cps3Input[3] = 0;
	for (INT32 i=0; i<16; i++) {
		Cps3Input[0] |= (Cps3But1[i] & 1) << i;
		Cps3Input[1] |= (Cps3But2[i] & 1) << i;
		Cps3Input[3] |= (Cps3But3[i] & 1) << i;
	}

	// Hack to press all three attack buttons with one button
	if (strncmp(BurnDrvGetTextA(DRV_NAME), "jojo", 4) == 0) {
		if (Cps3Input[3] & (1 << 2)) { // p1 'all attacks' button
			Cps3Input[3] &= ~(1 << 2); // clear 'all attacks' button
			Cps3Input[0] |= (1 << 4) | (1 << 5) | (1 << 6); // press Weak, Medium, and Strong attack buttons
		}
		
		if (Cps3Input[3] & (1 << 5)) { // p2 'all attacks' button
			Cps3Input[3] &= ~(1 << 5); // clear 'all attacks' button
			Cps3Input[0] |= (1 << 12) | (1 << 13) | (1 << 14); // press Weak, Medium, and Strong attack buttons
		}
	}

	// Clear Opposites
	clear_opposite.check(0, Cps3Input[0], 0x0001, 0x0002, 0x0004, 0x0008, nSocd[0]);
	clear_opposite.check(1, Cps3Input[0], 0x0100, 0x0200, 0x0400, 0x0800, nSocd[1]);

	Sh2NewFrame();
	Cps3PresentFrame++;
	Cps3PresentLatched = 0;

	INT32 nInterleave = 4;
	// board mode: authentic factory 25.000 MHz (419,467 clks) or repro 24.576 MHz (412,353 clks via INFINITE_CPS3_CLOCK=24)
	INT32 nCyclesTotal[1] = { bvOn ? bvFrameCycles : (INT32)(25000000.0 / BurnGetRefreshRate()) };
	INT32 nCyclesDone[1] = { nExtraCycles };
	cps3SndFrame(bvOn, nCyclesTotal[0]);   // board mode: the sound chip in CPU time (lane A's rule)

	if (Sh2GetCps3Timing()) Sh2CarryCycles(nExtraCycles); else Sh2Idle(nExtraCycles);
	palette_dmas = 0;

	if (bvOn) {
		if (bvBusHung) {
			Sh2Idle(nCyclesTotal[0] - Sh2TotalCycles());
		} else {
			for (INT32 i = 0; i < nInterleave && !bvBusHung; i++) {
				const INT32 target = (i + 1) * nCyclesTotal[0] / nInterleave;
				while (Sh2TotalCycles() < target && !bvBusHung) {
					INT32 run = target - Sh2TotalCycles();
					if (bv.pend) {
						INT32 d = (INT32)(bv.due - BvNow());
						if (d <= 0) { BvTick(); continue; }
						if (d < run) run = d;
					}
					nCyclesDone[0] += Sh2Run(run);
					if (bv.pend && (INT32)(bv.due - BvNow()) <= 0) BvTick();
				}
			}
			if (!bvBusHung) BvTick();
		}
	} else
	for (INT32 i = 0; i < nInterleave; i++)
	{
		do {
			if (dma_timer > 0)
			{
				nCyclesDone[0] += Sh2Run(dma_timer);
				dma_timer = -1;
				dma_status &= ~6;
				Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
			}
			CPU_RUN_SYNCINT(0, Sh2); // (try to) finish line
		} while (dma_timer != -1);

		// Fightcade raises IRQ10 every third slice. The board raises it only when a DMA
		// completes (P1: no IRQ10 in 200 frames without a kick, never two; P2 the same;
		// MAME has no periodic source), so board timing omits it. Legacy timing keeps it.
		if (!Sh2GetCps3Timing()) {
			if (cps_int10_cnt >= 2) {
				cps_int10_cnt = 0;
				Sh2SetIRQLine(10, CPU_IRQSTATUS_ACK);
			} else cps_int10_cnt++;
		}
	}
	if (!bvBusHung) Sh2SetIRQLine(12, CPU_IRQSTATUS_ACK);

	nExtraCycles = Sh2TotalCycles() - nCyclesTotal[0];

#if 0
	if (palette_dmas || nExtraCycles) {
		bprintf(0, _T("palette dmas / extra cyc:  %d   %d\n"), palette_dmas, nExtraCycles);
	}
#endif

	cps3SndUpdate();
	if (bvOn && cps3SndReKeys != bvSndReKeys) {
		bvSndReKeys = cps3SndReKeys;
		BvLogLine(BVK_SND_REKEY, "total %u, voices %04X, written near %08X", bvSndReKeys, cps3SndReKeyVoices, cps3SndReKeyPc);
	}

	if (bvOn && bvArtProg) BvArtLand(BvNow());   // the art data landed by the frame's end, drawn or not (E29)

	if (pkFile && bvOn) LnCheck();   // diagnostic only; before the picture itself
	if (pBurnDraw || pkFile) DrvCps3Draw();   // pkFile: the picture check reads every frame, shown or not (display only)

	return 0;
}

INT32 cps3Scan(INT32 nAction, INT32 *pnMin)
{
	if (pnMin) *pnMin =  0x029672;

	struct BurnArea ba;
	
	if (nAction & ACB_NVRAM) {
		// Save EEPROM configuration
		ba.Data		= EEPROM;
		ba.nLen		= 0x0000100 * sizeof(UINT16);
		ba.nAddress = 0;
		ba.szName	= "EEPROM RAM";
		BurnAcb(&ba);
	}
	
	if (nAction & ACB_MEMORY_RAM) {
		
		ba.Data		= RamMain;
		ba.nLen		= 0x0080000;
		ba.nAddress = 0;
		ba.szName	= "Main RAM";
		BurnAcb(&ba);

		ba.Data		= RamSpr;
		ba.nLen		= (0x0080000/4) * sizeof(UINT32);
		ba.nAddress = 0;
		ba.szName	= "Sprite RAM";
		BurnAcb(&ba);

		ba.Data		= SprList;
		ba.nLen		= (0x0080000/4) * sizeof(UINT32);
		ba.nAddress = 0;
		ba.szName	= "Sprite List";
		BurnAcb(&ba);

		ba.Data		= RamSS;
		ba.nLen		= 0x0004000 * sizeof(UINT32);
		ba.nAddress = 0;
		ba.szName	= "Char ROM";
		BurnAcb(&ba);
		
		ba.Data		= RamVReg;
		ba.nLen		= 0x0000040 * sizeof(UINT32);
		ba.nAddress = 0;
		ba.szName	= "Video REG";
		BurnAcb(&ba);

		ba.Data		= RamVRegBuf;
		ba.nLen		= 0x0000040 * sizeof(UINT32);
		ba.nAddress = 0;
		ba.szName	= "Video REG_BUF";
		BurnAcb(&ba);
		
		ba.Data		= RamC000;
		ba.nLen		= 0x0000400 * 2; // includes _D (!)
		ba.nAddress = 0;
		ba.szName	= "RAM C000";
		BurnAcb(&ba);
		
		ba.Data		= RamPal;
		ba.nLen		= 0x0020000 * sizeof(UINT16);
		ba.nAddress = 0;
		ba.szName	= "Palette";
		BurnAcb(&ba);

		// Speculative char-DMA writes must be restored with the rest of a
		// runahead state. Otherwise its graphics RAM leaks into the real frame.
		if (~nAction & ACB_NET_OPT) {
			ba.Data		= RamCRam;
			ba.nLen		= 0x0200000 * sizeof(UINT32);
			ba.nAddress = 0;
			ba.szName	= "Sprite ROM";
			CramCheck();
			BurnAcb(&ba);
			if(nAction & ACB_WRITE)CramImported();
		}

/*		// so huge. need not backup it while NOCD
		// otherwize, need backup gfx also
		ba.Data		= RomGame;
		ba.nLen		= 0x1000000;
		ba.nAddress = 0;
		ba.szName	= "Game ROM";
		BurnAcb(&ba);
*/
	}
	
	if (nAction & ACB_DRIVER_DATA) {
		
		Sh2Scan(nAction);
		cps3SndScan(nAction);

		SCAN_VAR(ss_bank_base);
		SCAN_VAR(ss_pal_base);
		SCAN_VAR(cram_bank);
		SCAN_VAR(cps3_current_eeprom_read);
		SCAN_VAR(gfxflash_bank);

		SCAN_VAR(paldma_source);
		SCAN_VAR(paldma_dest);
		SCAN_VAR(paldma_fade);
		SCAN_VAR(paldma_length);

		SCAN_VAR(chardma_source);
		SCAN_VAR(chardma_table_address);

		SCAN_VAR(spritelist_dma);
		SCAN_VAR(spritelist_dma_prev);

		SCAN_VAR(dma_status);
		SCAN_VAR(dma_timer);

		SCAN_VAR(main_flash);
		
		SCAN_VAR(last_normal_byte);
		SCAN_VAR(lastb);
		SCAN_VAR(lastb2);
		
		SCAN_VAR(cps_int10_cnt);

		SCAN_VAR(nExtraCycles);
		SCAN_VAR(infiniteIdle);
		if (bvOn) SCAN_VAR(bv);        // board mode: the transfers in flight (cps3_board.h)
		if (bvOn) SCAN_VAR(bvq);       // board mode: the art list's data not yet landed (E29)

		clear_opposite.scan();

		if (nAction & ACB_WRITE) {
			
			BvEarlyClear();                // diagnostic: its reads belong to the timeline left
			// rebuild current palette
			cps3_palette_change = 1;
			
			// remap RamCRam
			bankswitch_cram();
		}
	}
	
	return 0;
}
