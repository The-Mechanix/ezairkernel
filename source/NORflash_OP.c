/* Unofficial AIR A05 (2026-11-23): cross-system review; see REVIEW_A05.md. */
/* Unofficial AIR A04 (2026-11-23): ROM flow, addon and emulator follow-up; see REVIEW_A04.md. */
/* Unofficial AIR A03 (2026-11-23): full-kernel follow-up repairs; see REVIEW_A03.md. */
/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* Modified in the unofficial AIR A01/A02 reviews (2026-11-22):
   checked NOR source IO, deferred publication, bounded metadata and allocation. */
#include <gba_interrupt.h>
#include <gba_input.h>
#include <stdio.h>
#include <stdlib.h>
#include <gba_base.h>
#include <gba_dma.h>
#include <string.h>
#include <gba_systemcalls.h>

#include "ez_define.h"
#include "NORflash_OP.h"
#include "ezkernel.h"
#include "draw.h"
#include "lang.h"
#include "Ezcard_OP.h"
#include "GBApatch.h"
#include "file_utils.h"
#include "air_profile.h"
#include "collections.h"
//#define DEBUG

extern FM_NOR_FS pNorFS[MAX_NOR]EWRAM_BSS;
extern u8 pReadCache [MAX_pReadCache_size]EWRAM_BSS;
extern u32 gl_currentpage;
extern u32 gl_norOffset;
extern FIL gfile;
extern TCHAR currentpath[MAX_path_len];
extern u32 game_total_NOR;
extern u32 iTrimSize;

extern u8 NOR_FAT_buffer[NOR_FAT_SIZE]EWRAM_BSS;
//---------------------------------------------------------------
static u8 nor_needs_recovery;
static u8 unmatched_game_header;

int AirNorNeedsRecovery(void)
{
    return nor_needs_recovery;
}

void IWRAM_CODE Chip_Reset()
{
	u16 previous_ime = REG_IME;
	REG_IME = 0;
	SetRompage_MODE(0x8000,SYSTEM_MODE_OS);//select flash1
	*((vu16 *)(FlashBase_S98)) = 0xF0 ;
	SetRompage_MODE(0x0000,SYSTEM_MODE_OS);//select flash0
	*((vu16 *)(FlashBase_S98)) = 0xF0 ;
	REG_IME = previous_ime;
}
//---------------------------------------------------------------
/* Game erases must never target system, metadata or out-of-range pages.
   The chip ends contain four 32 KiB sectors per 128 KiB block. */
static void IWRAM_CODE Block_Erase(u32 blockAdd)
{
    if (blockAdd < First_game_address || blockAdd >= NOR_end_address ||
        (blockAdd & (MAX_pReadCache_size - 1))) return;
    u16 previous_ime = REG_IME;
    REG_IME = 0;
    u32 address = blockAdd & 0x7fffff;
    u32 step = (blockAdd == 0x3fe0000 || blockAdd == 0x4000000 ||
                blockAdd == 0x7fe0000) ? 0x8000 : MAX_pReadCache_size;
    SetRompage_MODE(gl_currentpage + ((blockAdd >> 23) << 12), SYSTEM_MODE_OS);
    for (u32 off = 0; off < MAX_pReadCache_size; off += step) {
        vu16 *sector = (vu16 *)(FlashBase_S98 + address + off);
        *((vu16 *)(FlashBase_S98 + 0x555 * 2)) = 0xaa;
        *((vu16 *)(FlashBase_S98 + 0x2aa * 2)) = 0x55;
        *((vu16 *)(FlashBase_S98 + 0x555 * 2)) = 0x80;
        *((vu16 *)(FlashBase_S98 + 0x555 * 2)) = 0xaa;
        *((vu16 *)(FlashBase_S98 + 0x2aa * 2)) = 0x55;
        *sector = 0x30;
        u16 v1, v2;
        do {
            v1 = *sector;
            v2 = *sector;
        } while (v1 != v2);
    }
    SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
    REG_IME = previous_ime;
}

// --------------------------------------------------------------------
void IWRAM_CODE Set_NOR_status(u16  status)
{
	*(vu16 *)0x9fe0000 = 0xd200;
	*(vu16 *)0x8000000 = 0x1500;
	*(vu16 *)0x8020000 = 0xd200;
	*(vu16 *)0x8040000 = 0x1500;
	*(vu16 *)0x9820000 = status;
	*(vu16 *)0x9fc0000 = 0x1500;
}
// --------------------------------------------------------------------
void IWRAM_CODE WriteFlash_with64word(u32 address,u8 *buffer,u32 size)
{
    if (address < First_game_address || address >= NOR_end_address ||
        ((address | size) & 63) || !buffer ||
        size > MAX_pReadCache_size - (address & (MAX_pReadCache_size - 1))) return;
	vu16 page,v1,v2;
	register u32 loopwrite ;
	vu16* buf = (vu16*)buffer ;
	u32 i;

	Chip_Reset();
	page=gl_currentpage;
	while(address>=0x800000)
	{
		address-=0x800000;
		page+=0x1000;
	}
	SetRompage_MODE(page,SYSTEM_MODE_OS);

	//
	v1=0;v2=1;
	for(loopwrite=0;loopwrite<(size/64);loopwrite++)
	{
		*((vu16 *)(FlashBase_S98+0x555*2)) = 0xAA ;
		*((vu16 *)(FlashBase_S98+0x2AA*2)) = 0x55 ;
		*((vu16 *)(FlashBase_S98+address+loopwrite*64)) = 0x25;
		*((vu16 *)(FlashBase_S98+address+loopwrite*64)) = 31;
		//Set_NOR_status(1);
		for(i=0;i<=31;i++)
		{
			*((vu16 *)(FlashBase_S98+address+loopwrite*64 +2*i )) = buf[loopwrite*32+i];
		}	
		//Set_NOR_status(0);
		*((vu16 *)(FlashBase_S98+address+loopwrite*64)) = 0x29;
		do
		{
			v1 = *((vu16 *)(FlashBase_S98+address+loopwrite*64)) ;
			v2 = *((vu16 *)(FlashBase_S98+address+loopwrite*64)) ;
		}while(v1!=v2);
		
		//DelayMicroseconds(50);
		
	}
	SetRompage_MODE(gl_currentpage,SYSTEM_MODE_OS);
}
//---------------------------------------------------------------
/* Both the allocator and the storage screen use the same definition of free.
   A live index entry protects its full range even with a stale free bitmap. */
static u32 NorOccupiedRun(u32 page)
{
    if (NOR_FAT_buffer[page]) return 1;
    u32 address = First_game_address + (page << 17);
    for (u32 i = 0; i < game_total_NOR && i < MAX_NOR; ++i) {
        u32 start = (u32)pNorFS[i].rompage << 17;
        u32 size = pNorFS[i].filesize;
        if (pNorFS[i].rompage >= (First_game_address >> 17) &&
            pNorFS[i].rompage < (NOR_end_address >> 17) &&
            size <= NOR_end_address - start && address >= start &&
            address - start < size)
            return 1 + ((size - (address - start) - 1) >> 17);
    }
    return 0;
}

u32 Find_NOR_space(u32 needsize)
{
    u32 free_run = 0;
    if (!needsize || (needsize & 0x1FFFF) ||
        needsize > NOR_end_address - First_game_address) return 0;
    u32 needed = needsize >> 17;
    for (u32 page = 0; page < NOR_FAT_SIZE;) {
        u32 used = NorOccupiedRun(page);
        if (used) {
            free_run = 0;
            page += used;
        } else {
            ++page;
            if (++free_run == needed)
                return First_game_address + ((page - needed) << 17);
        }
    }
    return 0;
}

static u32 last_requested_size;
static u32 last_mismatch_address;

u32 AirLastNorMismatchAddress(void)
{
    return last_mismatch_address;
}

u32 AirLastNorRequestedSize(void)
{
    return last_requested_size;
}

/* Keep the allocator read-only. Record the fully padded, patched size for
   the out-of-space screen, even when the game index itself is full. */
u32 AirFindGameSpace(u32 bytes)
{
    last_requested_size = bytes;
    return game_total_NOR < MAX_NOR ? Find_NOR_space(bytes) : 0;
}

void AirReadNorSpace(AirNorSpace *space, u8 *map)
{
    u32 free_run = 0;
    space->free_pages = space->largest_gap = 0;
    space->slots = MAX_NOR - (game_total_NOR < MAX_NOR ? game_total_NOR : MAX_NOR);
    space->mode_b_index = MAX_NOR;
    if (map) memset(map, 0, (NOR_FAT_SIZE + 7) / 8);
    for (u32 i = 0; i < game_total_NOR && i < MAX_NOR; ++i) {
        if (pNorFS[i].rompage == (First_game_address >> 17)) {
            space->mode_b_index = i;
            break;
        }
    }
    for (u32 page = 0; page < NOR_FAT_SIZE;) {
        u32 used = NorOccupiedRun(page);
        if (used) {
            if (map) for (u32 i = page; i < page + used; ++i)
                map[i >> 3] |= 1u << (i & 7);
            page += used;
            free_run = 0;
        } else {
            ++space->free_pages;
            if (++free_run > space->largest_gap) space->largest_gap = free_run;
            ++page;
        }
    }
}

/* Both staging and metadata arrays are halfword-aligned in the linked GBA
   layout. The alias type permits reading their object representation. */
static int IWRAM_CODE NorCompareWords(uintptr_t base, const void *bytes, u32 size, u32 offset)
{
    typedef u16 alias_u16 __attribute__((may_alias));
    const volatile u16 *flash = (const volatile u16 *)base;
    const alias_u16 *expected = bytes;
    for (u32 i = 0; i < size / 2; ++i) {
        u16 different = flash[i] ^ expected[i];
        if (different) {
            last_mismatch_address = offset + i * 2 + ((different & 0xff) == 0);
            return 0;
        }
    }
    return 1;
}

/* Return zero for an erased block or the first non-FF bus address.
   Called only with IRQs masked. Never fetch code from an unmapped bank. */
static u32 IWRAM_CODE NorFirstNonblank(u32 address)
{
    SetRompage_MODE(gl_currentpage + ((address >> 23) << 12), SYSTEM_MODE_OS);
    const volatile u16 *flash = (const volatile u16 *)(FlashBase_S98 + (address & 0x7fffff));
    u32 first = 0;
    for (u32 i = 0; i < MAX_pReadCache_size / 2; ++i) {
        u16 data = flash[i];
        if (data != 0xffff) {
            first = address + 2 * i + ((data & 255) == 255);
            break;
        }
    }
    SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
    return first;
}

/* Avoid unnecessary erases on a mostly empty cartridge. Check the
   entire block after every erase, including all four chip-end sectors. */
int IWRAM_CODE AirEraseGameBlock(u32 address)
{
    if (address < First_game_address || address >= NOR_end_address ||
        (address & (MAX_pReadCache_size - 1))) return 0;
    u16 previous_ime = REG_IME;
    REG_IME = 0;
    u32 error = 0;
    if (NorFirstNonblank(address)) {
        Block_Erase(address);
        error = NorFirstNonblank(address);
    }
    REG_IME = previous_ime;
    if (error) {
        last_mismatch_address = error;
        nor_needs_recovery = 1;
        return 0;
    }
    return 1;
}

/* Do not free any pages until the reduced index is verified.
   A partial operation must never report success or retry another erase. */
int AirStoreNorRemoval(void)
{
    Save_NORgame_info((u16 *)pNorFS, sizeof pNorFS);
    if (NorCompareWords(FlashBase_S98 + NOR_info_offset, pNorFS,
                        sizeof pNorFS, NOR_info_offset)) {
        Save_NOR_FAT_info();
        if (NorCompareWords(FlashBase_S98 + NOR_FAT_offset, NOR_FAT_buffer,
                            sizeof NOR_FAT_buffer, NOR_FAT_offset)) return 1;
    }
    nor_needs_recovery = 1;
    return 0;
}

/* 0 leaves the list alone. 1 (success) or 2 (partial operation)
   requires the caller to scan again before accepting another selection. */
u32 FormatNor(void)
{
    DrawHZText12(gl_formatnor_info, 0, 60, 103, gl_color_text, 1);
    for (;;) {
        delay(500);
        scanKeys();
        u16 keys = keysDown();
        if (keys & KEY_B) return 0;
        if (!(keys & KEY_A)) continue;
        if (Read_S98NOR_ID() != NOR_ID) { Show_error_num(1); return 0; }
        for (u32 page = 0; page < NOR_FAT_SIZE; ++page) {
            char msg[24];
            snprintf(msg, sizeof msg, "%lu/%u", (unsigned long)(page + 1), NOR_FAT_SIZE);
            DrawPic((u16 *)(gImage_MENU + 78*128*2), 56, 103, 128, 13, 0, 0, 1);
            DrawHZText12(msg, 0, 60, 103, gl_color_text, 1);
            if (!AirEraseGameBlock(First_game_address + (page << 17))) {
                Show_error_num(7);
                return 2;
            }
        }
        memset(pNorFS, 0, sizeof pNorFS);
        memset(NOR_FAT_buffer, 0, sizeof NOR_FAT_buffer);
        if (!AirStoreNorRemoval()) { Show_error_num(8); return 2; }
        game_total_NOR = 0;
        gl_norOffset = First_game_address;
        nor_needs_recovery = 0;
        (void)AirCollectionsForgetAll();
        return 1;
    }
}

/* The cache contains the complete final block: game, addon or emulator,
   and deterministic padding. No ROM instructions or IRQ handler may run
   until the OS mapping is restored. The GBA Game Pak bus is 16 bits wide. */
int IWRAM_CODE AirProgramGameBlock(u32 address)
{
    if (address < First_game_address || address >= NOR_end_address ||
        (address & (MAX_pReadCache_size - 1))) return 0;

    /* An erased suffix already reads FF. Inspect the final image (after
       all patches), round up to whole 64-byte program commands and still
       erase and verify the entire block, even an entirely blank one. */
    typedef u32 alias_word __attribute__((may_alias));
    const alias_word *image = (const alias_word *)pReadCache;
    u32 words = MAX_pReadCache_size / 4;
    while (words && image[words - 1] == 0xffffffffu) --words;
    u32 program_bytes = (words * 4 + 63u) & ~63u;
    /* Never issue program commands to an erased prefix. In particular
       the three header commands for Mode B belong to the final step. */
    u32 first = 0;
    while (first < words && image[first] == 0xffffffffu) ++first;
    u32 skip = (first * 4) & ~63u;

    u16 previous_ime = REG_IME;
    REG_IME = 0;
    Block_Erase(address);
    WriteFlash_with64word(address + skip, pReadCache + skip, program_bytes - skip);

    SetRompage_MODE(gl_currentpage + ((address >> 23) << 12), SYSTEM_MODE_OS);
    int ok = NorCompareWords(FlashBase_S98 + (address & 0x7fffff), pReadCache,
                             MAX_pReadCache_size, address);
    SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
    REG_IME = previous_ime;
    return ok;
}

/* The first physical slot boots in Mode B independently of the index.
   Only install its header once every block passed and the SD file closed.
   Each installer owns its 192 saved bytes on its own stack. */
int IWRAM_CODE AirCommitModeBHeader(u16 header[96])
{
    if (!header || header[0xb2/2] != 0x0096) return 0;
    u16 previous_ime = REG_IME;
    REG_IME = 0;
    u16 page = gl_currentpage + ((First_game_address >> 23) << 12);
    SetRompage_MODE(page, SYSTEM_MODE_OS);
    const volatile u16 *flash = (const volatile u16 *)FlashBase_S98;
    int ok = 1;
    for (u32 i = 0; i < 96; ++i) {
        u16 data = flash[i];
        if (data != 0xffff) {
            last_mismatch_address = First_game_address + 2*i + ((data & 255) == 255);
            ok = 0;
            break;
        }
    }
    SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
    if (ok) {
        WriteFlash_with64word(First_game_address, (u8 *)header, 192);
        SetRompage_MODE(page, SYSTEM_MODE_OS);
        ok = NorCompareWords(FlashBase_S98, header, 192, First_game_address);
        SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
    }
    REG_IME = previous_ime;
    return ok;
}

/* First persist and read back the complete bitmap. Only then publish the
   index and verify it, including the existing records. No automatic rewrite
   follows a failed compare. A torn operation may already have changed NOR. */
int AirPublishNorGame(const FM_NOR_FS *record)
{
    u32 page = record->rompage;
    u32 size = record->filesize;
    if (game_total_NOR >= MAX_NOR || page < (First_game_address >> 17) ||
        page >= (NOR_end_address >> 17) || !size || (size & 0x1ffff) ||
        size > NOR_end_address - (page << 17)) return 0;

    memset(NOR_FAT_buffer + (page - (First_game_address >> 17)), 0xff, size >> 17);
    Save_NOR_FAT_info();
    if (NorCompareWords(FlashBase_S98 + NOR_FAT_offset, NOR_FAT_buffer,
                        sizeof NOR_FAT_buffer, NOR_FAT_offset)) {
        memcpy(&pNorFS[game_total_NOR], record, sizeof *record);
        Save_NORgame_info((u16 *)pNorFS, sizeof pNorFS);
        if (NorCompareWords(FlashBase_S98 + NOR_info_offset, pNorFS,
                            sizeof pNorFS, NOR_info_offset)) return 1;
    }
    nor_needs_recovery = 1;
    return 0;
}
//-----------------------------------------------------------
static int NorBytesEqual(const void *data, u32 size, u8 byte)
{
    const u8 *p = data;
    while (size--) if (*p++ != byte) return 0;
    return 1;
}

void Check_NOR_flash(void)
{
    u8 occupied[(NOR_FAT_SIZE + 7) / 8] = {0};
    Read_NORgame_info();
    gl_norOffset = First_game_address;
    game_total_NOR = GetFileListFromNor();
    Read_NOR_FAT_info();
    nor_needs_recovery = 0;

    /* Accept a virgin, fully erased index and bitmap in RAM only. A real
       game header on that supposedly blank cart warrants a read-only stop. */
    if (!game_total_NOR && !unmatched_game_header &&
        NorBytesEqual(pNorFS, sizeof pNorFS, 0xff) &&
        NorBytesEqual(NOR_FAT_buffer, sizeof NOR_FAT_buffer, 0xff)) {
        memset(pNorFS, 0, sizeof pNorFS);
        memset(NOR_FAT_buffer, 0, sizeof NOR_FAT_buffer);
        return;
    }
    /* Unmatched records can describe actual games whose header could not
       be read. Never erase the evidence or recycle their pages on a scan. */
    for (u32 i = game_total_NOR; i < MAX_NOR; ++i) {
        if (!NorBytesEqual(&pNorFS[i], sizeof pNorFS[i], 0) &&
            !NorBytesEqual(&pNorFS[i], sizeof pNorFS[i], 0xff)) {
            nor_needs_recovery = 1;
            return;
        }
    }
    for (u32 i = 0; i < game_total_NOR; ++i) {
        /* These records passed the physical scanner's complete bounds checks. */
        u32 first = pNorFS[i].rompage - (First_game_address >> 17);
        u32 end = first + (pNorFS[i].filesize >> 17);
        for (u32 page = first; page < end; ++page)
            occupied[page >> 3] |= 1u << (page & 7);
    }
    for (u32 i = 0; i < NOR_FAT_SIZE; ++i) {
        if ((NOR_FAT_buffer[i] != 0) != ((occupied[i >> 3] >> (i & 7)) & 1)) {
            nor_needs_recovery = 1;
            return;
        }
    }
}
//-----------------------------------------------------------
u32 IWRAM_CODE Loadfile2NOR(TCHAR *filename, u32 NORaddress,u16 have_patch,u8 SAVEMODE)
{
    u32 filesize, fileneedsize, Write2Addr, blocknum, nes_patch;
    u32 result = 3;
    UINT read_count;
    char msg[128];
    FM_NOR_FS tmpNorFS;
    u16 mode_b_header[96];
    size_t name_length = AirBoundedLength(filename, sizeof tmpNorFS.filename);
    (void)NORaddress;
    if (Read_S98NOR_ID() != NOR_ID) return 1;
    if (!name_length || name_length == sizeof tmpNorFS.filename) return 3;
    if (f_open(&gfile, filename, FA_READ) != FR_OK) return 3;
    /* Check the full-width FatFs size before narrowing it or rounding it up. */
    if (f_size(&gfile) < 0xC0 ||
        f_size(&gfile) > 0x2000000) goto close_source;
    filesize = (u32)f_size(&gfile);
    fileneedsize = (filesize + 0x3FFFF) & ~0x3FFFFu;
    if (have_patch) {
        /* The reset/cheat payload is bounded to 8 KiB by SetTrimSize(). */
        int slot_error = AirCheckAddonSlot(&gfile, filesize, SAVEMODE);
        if (slot_error) { result = slot_error; goto close_source; }
        if (fileneedsize < iTrimSize + 0x2000)
            fileneedsize = (iTrimSize + 0x2000 + 0x3FFFF) & ~0x3FFFFu;
    }
    if (fileneedsize > NOR_end_address - First_game_address) goto close_source;
    memset(&tmpNorFS, 0, sizeof(tmpNorFS));
    /* Resolve forward NES literals while reads are still reversible. */
    {
        u32 first = filesize > MAX_pReadCache_size ? MAX_pReadCache_size : filesize;
        if (first < MAX_pReadCache_size)
            memset(pReadCache + first, 0xff, MAX_pReadCache_size - first);
        if (f_read(&gfile, pReadCache, first, &read_count) != FR_OK || read_count != first)
            goto close_source;
        /* The checked first block already contains the complete game title. */
        memcpy(tmpNorFS.gamename, pReadCache + 0xA0, sizeof tmpNorFS.gamename);
        /* Publish only images the existing NOR scanner can recognize.
           Keep its historical accepted header classes exactly; this is not
           a stronger logo/checksum policy. All bytes are in the staged cache. */
        u16 b2 = (u16)pReadCache[0xb2] | ((u16)pReadCache[0xb3] << 8);
        u16 logo = (u16)pReadCache[6] | ((u16)pReadCache[7] << 8);
        u8 marker = pReadCache[0xbe];
        if (b2 != 0x0096 || (marker != 0x00 && marker != 0xce && marker != 0xcf && logo != 0x51ae))
            goto close_source;
        if (have_patch && !AirValidateEntry(((u32*)pReadCache)[0], filesize)) goto close_source;
        nes_patch = AirPrepareNesPatch(&gfile, filesize);
        /* AirPrepareNesPatch restores the sequential cursor to `first` after
           any literal lookahead. Reuse this validated block rather than
           seeking backwards and reading it a second time. */
        if (!nes_patch) goto close_source;
        /* The wrapped-NES compatibility payload lives at fixed ROM 0xff800. */
        if (nes_patch == 2) {
            if (have_patch && !AirResolveNesAddon(filesize)) goto close_source;
            if (fileneedsize < 0x100000) fileneedsize = 0x100000;
            if (have_patch && fileneedsize < iTrimSize + 0x2000)
                fileneedsize = (iTrimSize + 0x2000 + 0x3ffff) & ~0x3ffffu;
        }
    }
    Check_NOR_flash();
    if (AirNorNeedsRecovery()) { result = 5; goto close_source; }
    Write2Addr = AirFindGameSpace(fileneedsize);
    if (!Write2Addr) { result = 2; goto close_source; }
    /* Use this scan for ownership too. The prompt draws to VRAM and
       uses separate FatFs handles, preserving the staged first block. */
    if (!AirConfirmInstallSave(currentpath, filename, 0)) {
        result = AIR_INSTALL_CANCELED;
        goto close_source;
    }
    tmpNorFS.rompage = Write2Addr >> 17;
    tmpNorFS.filesize = fileneedsize;
    tmpNorFS.have_patch = have_patch;
    tmpNorFS.savemode = SAVEMODE;
    memcpy(tmpNorFS.filename, filename, name_length + 1);
    Clear(0,0,240,160,gl_color_cheat_black,1);
    DrawHZText12(filename,36,12,74,gl_color_text,1);
    DrawHZText12(gl_writing,0,70,160-15,gl_color_text,1);
    Chip_Reset();
    for (blocknum = 0; blocknum < fileneedsize; blocknum += 0x20000) {
        u32 amount = blocknum < filesize ? filesize - blocknum : 0;
        if (amount > 0x20000) amount = 0x20000;
        sprintf(msg, "%luMb/%luMb", (unsigned long)(blocknum / 0x20000),
                (unsigned long)(fileneedsize / 0x20000));
        Clear(70+54,160-15,100,15,gl_color_cheat_black,1);
        DrawHZText12(msg,0,70+54,160-15,gl_color_text,1);
        if (blocknum != 0) {
            if (amount < MAX_pReadCache_size)
                memset(pReadCache + amount, 0xff, MAX_pReadCache_size - amount);
            if (amount && (f_read(&gfile, pReadCache, amount, &read_count) != FR_OK ||
                           read_count != amount)) goto close_source;
        }
        if (have_patch) {
            if (gl_reset_on == 1 || gl_cheat_on == 1) {
                PatchInternal((u32*)pReadCache, 0x20000, blocknum);
                if (AirPatchOverflowed()) goto close_source;
                GBApatch_NOR((u32*)pReadCache, 0x20000, blocknum);
            }
        } else if (blocknum < filesize || nes_patch == 2) {
            GBApatch_Cleanrom_NOR((u32*)pReadCache, blocknum);
        }
        if (Write2Addr == First_game_address && blocknum == 0) {
            memcpy(mode_b_header, pReadCache, sizeof mode_b_header);
            memset(pReadCache, 0xff, sizeof mode_b_header);
        }
        if (!AirProgramGameBlock(blocknum + Write2Addr)) { result = 4; goto close_source; }
    }
    if (f_close(&gfile) != FR_OK) return 3;
    if (Write2Addr == First_game_address && !AirCommitModeBHeader(mode_b_header)) return 4;
    /* Every staged byte was read back and the source file closed. */
    return AirPublishNorGame(&tmpNorFS) ? 0 : 5;
close_source:
    if (f_close(&gfile) != FR_OK) return 3;
    return result;
}
//-----------------------------------------------------------
void* IWRAM_CODE my_memcpy(void *destination, const void *source, u32 num)
{
    u8 *dest = destination;
    u8 *src  = (u8*)source;
    while (num) {
        *dest++ = *src++;
        num--;
    }
    return destination;
}

int IWRAM_CODE my_memcmp(void *ptr, const void *ptr2, u32 size)
{
  u8 *p1 = (u8 *)ptr;
  u8 *p2 = (u8 *)ptr2;
  u8 *p3 = (u8 *)ptr + size;

  while(p1 != p3) {
    if (*p1 != *p2) return 1;
    p1++;
    p2++;
  }
    return 0;
}

//-----------------------------------------------------------
u32 IWRAM_CODE GetFileListFromNor(void)
{
    u32 count = 0, mapped_page = ~0u;
    u16 previous_ime = REG_IME;
    REG_IME = 0;
    unmatched_game_header = 0;
    for (u32 address = First_game_address;
         address < NOR_end_address && count < MAX_NOR;) {
        u32 page = (address >> 23) << 12;
        if (mapped_page != page) {
            SetRompage_MODE(page, SYSTEM_MODE_OS);
            mapped_page = page;
        }
        uintptr_t base = FlashBase_S98 + (address & 0x7fffff);
        u16 marker = *(vu16 *)(base + 0xbe) & 0xff;
        u16 logo = *(vu16 *)(base + 6);
        u32 step = 0x20000;
        if ((marker == 0 || marker == 0xce || marker == 0xcf || logo == 0x51ae) &&
            *(vu16 *)(base + 0xb2) == 0x96) {
            u32 i;
            for (i = count; i < MAX_NOR; ++i) {
                FM_NOR_FS *record = &pNorFS[i];
                if (record->rompage != (address >> 17) ||
                    record->filesize < 0x20000 || (record->filesize & 0x1ffff) ||
                    record->filesize > NOR_end_address - address ||
                    !record->filename[0] ||
                    /* Kinds 0..3 retain the original short-title convention.
                       Later cores store the full title, build and game code. */
                    my_memcmp((void *)(base + 0xa0), record->gamename,
                              record->reserved1 > 3 ? sizeof record->gamename : 9)) continue;
                /* A libc string routine may be in the bank that is unmapped. */
                const volatile char *name = record->filename;
                u32 length = 0;
                while (length < sizeof record->filename && name[length]) ++length;
                if (length == sizeof record->filename) continue;
                step = record->filesize;
                gl_norOffset += step;
                if (i != count) {
                    FM_NOR_FS tmp;
                    dmaCopy(&pNorFS[count], &tmp, sizeof tmp);
                    dmaCopy(record, &pNorFS[count], sizeof tmp);
                    dmaCopy(&tmp, record, sizeof tmp);
                }
                ++count;
                break;
            }
            if (i == MAX_NOR) unmatched_game_header = 1;
        }
        address += step;
    }
    SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
    REG_IME = previous_ime;
    return count;
}
