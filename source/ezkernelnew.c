/* Unofficial AIR A05 (2026-11-23): cross-system review; see REVIEW_A05.md. */
/* Unofficial AIR A04 (2026-11-23): ROM flow, addon and emulator follow-up; see REVIEW_A04.md. */
/* Unofficial AIR A03 (2026-11-23): full-kernel follow-up repairs; see REVIEW_A03.md. */
/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* Modified in the unofficial AIR A01 review (2026-11-22):
   harden save and browser handling and correct static RAM placement. See AUDIT_A01.md. */
#include <gba_video.h>
#include <gba_interrupt.h>
#include <gba_systemcalls.h>
#include <gba_input.h>
#include <stdio.h>
#include <stdlib.h>
#include <gba_base.h>
#include <gba_dma.h>
#include <string.h>
#include <stdarg.h>
#include <gba_timers.h>

#include "ez_define.h"
#include "file_utils.h"
#include "collections.h"
#include "air_profile.h"
#include "save_history.h"
#include "ff.h"
#include "draw.h"
#include "air_theme.h"
#include "ezkernel.h"
#include "Ezcard_OP.h"
#include "save_mode_index.h"
#include "RTC.h"
#include "NORflash_OP.h"
#include "air_theme.h"
#include "lang.h"
#include "GBApatch.h"
#include "showcht.h"
#include "helpwindow.h"
#include "air_tools.h"


#include "pocketnes_air.h"
#include "satoru_air.h"
#include "air_emu_rom.h"



FM_FILE_FS pFilename_buffer[MAX_files]EWRAM_BSS;
FM_NOR_FS pNorFS[MAX_NOR]EWRAM_BSS;
FM_Folder_FS pFolder[MAX_folder]EWRAM_BSS;


u32 FAT_table_buffer[FAT_table_size/4]EWRAM_BSS;
u8 pReadCache[MAX_pReadCache_size] EWRAM_BSS __attribute__((aligned(4)));

u8 NOR_FAT_buffer[NOR_FAT_SIZE]EWRAM_BSS;

TCHAR currentpath[MAX_path_len];//
TCHAR currentpath_temp[MAX_path_len];


u16 p_folder_select_show_offset[100]EWRAM_BSS;
u8 p_folder_select_file_select[100]EWRAM_BSS;
u32 folder_select;

u32 game_total_SD;
u32 game_total_NOR;
u32 folder_total;

u32 gl_currentpage;
u32 gl_norOffset;
u16 gl_select_lang;
u16 gl_engine_sel;


u16 gl_show_Thumbnail;
u16 gl_ingame_RTC_open_status;


u8 __attribute__((aligned(4)))GAMECODE[4];

FATFS EZcardFs;
FILINFO fileinfo;
DIR dir;
FIL gfile;

u16 gl_reset_on;
//u16 gl_rts_on;
//u16 gl_sleep_on;
u16 gl_cheat_on;


u16 gl_auto_save_sel;
u16 gl_ModeB_init;



u8 __attribute__((aligned(4)))Tempbuff[16];
//----------------------------------------

u16 SAV_info_buffer[0x100] EWRAM_BSS;

/* Skip records that cannot be represented, without overflowing the fixed lists. */
static u32 ReadSDDirectory(const TCHAR *path)
{
    u32 res;
    folder_total = 0;
    game_total_SD = 0;
    /* Other tabs use /SAVER and /CHEAT; synchronize the displayed SD directory. */
    res = f_chdir(path);
    if (res != FR_OK) return res;
    res = f_opendir(&dir, path);
    if (res != FR_OK) return res;
    while ((res = f_readdir(&dir, &fileinfo)) == FR_OK && fileinfo.fname[0]) {
        size_t length = AirBoundedLength(fileinfo.fname, AIR_FILENAME_CAPACITY);
        if (length == AIR_FILENAME_CAPACITY) continue;
        if ((fileinfo.fattrib & AM_DIR) && !(fileinfo.fattrib & (AM_HID | AM_SYS))) {
            if (folder_total >= MAX_folder) continue;
            memcpy(pFolder[folder_total++].filename, fileinfo.fname, length + 1);
        } else if (!(fileinfo.fattrib & (AM_DIR | AM_HID | AM_SYS))) {
            if (game_total_SD >= MAX_files) continue;
            memcpy(pFilename_buffer[game_total_SD].filename, fileinfo.fname, length + 1);
            pFilename_buffer[game_total_SD++].filesize = fileinfo.fsize;
        }
    }
    {
        u32 close_result = f_closedir(&dir);
        if (res == FR_OK) res = close_result;
        /* A05: a partial/error scan is not a successful directory snapshot. */
        if (res != FR_OK) { folder_total = 0; game_total_SD = 0; }
        return res;
    }
}

static TCHAR *SelectedThumbnailFilename(PAGE_NUM page, u32 selected)
{
    if (page == SD_list && AirIsFileSelection(selected, folder_total, game_total_SD))
        return pFilename_buffer[selected - folder_total].filename;
    if (page == NOR_list && selected < game_total_NOR)
        return pNorFS[selected].filename;
    return NULL;
}

//******************************************************************************
void delay(u32 R0)
{
  int volatile i;

  for ( i = R0; i; --i );
  return;
}
//---------------------------------------------------------------------------------
void wait_btn()
{
	while(1)
	{
		VBlankIntrWait();
		scanKeys();
		u16 keys = keysUp();
		if (keys & KEY_B) {
			break;
		}
	}
	//while(*(vu16*)0x04000130 == 0x3FF );
	//while(*(vu16*)0x04000130 != 0x3FF );
}
//---------------------------------------------------------------------------------

//---------------------------------------------------------------------------------
static void FormatBrowserSize(u32 bytes, char *text)
{
    u32 value = bytes;
    char unit = 'B';
    if (bytes >= 0x100000) {
        value = bytes >> 20;
        unit = 'M';
    } else if (bytes >= 1024) {
        value = bytes >> 10;
        unit = 'K';
    }
    sprintf(text, "%lu%c", (unsigned long)value, unit);
}


/* Both full and partial draws use the same record, bounds and column rules. */
static void DrawBrowserRow(u32 absolute, u32 line, u32 selected, u32 narrow, PAGE_NUM page)
{
    const u32 y = 20 + line * 14;
    const u32 width = narrow ? 120 : 240;
    const u16 *background = page == SD_list ? gImage_SD : gImage_NOR;
    char size[12];
    char *name;
    u16 *icon;
    if (page == NOR_list) {
        if (game_total_NOR > MAX_NOR || absolute >= game_total_NOR) return;
        name = pNorFS[absolute].filename;
        icon = gImage_icon_nor;
        FormatBrowserSize(pNorFS[absolute].filesize, size);
    } else if (absolute < folder_total) {
        name = pFolder[absolute].filename;
        icon = gImage_icon_folder;
        strcpy(size, "DIR");
    } else {
        u32 index = absolute - folder_total;
        if (index >= game_total_SD) return;
        name = pFilename_buffer[index].filename;
        if (AirHasExtension(name, "gba")) icon = gImage_icon_gba;
        else if (AirHasExtension(name, "gbc") || AirHasExtension(name, "gb")) icon = gImage_icon_GB;
        else if (AirHasExtension(name, "nes")) icon = gImage_icon_FC;
        else icon = gImage_icon_other;
        if (!narrow) FormatBrowserSize(pFilename_buffer[index].filesize, size);
    }
    if (selected) {
        Clear(0, y, width, 13, gl_color_selectBG_sd, 1);
        Clear(0, y, 2, 13, gl_color_selected, 1);
    } else {
        ClearWithBG((u16*)background, 0, y, width, 13, 1);
    }
    DrawPic(icon, 2, y, 16, 14, 1, gl_color_text, 1);
    DrawHZText12(name, narrow ? 16 : 31, 19, y, gl_color_text, 1);
    if (!narrow) DrawHZText12(size, 0, 239 - 6 * strlen(size), y, gl_color_text, 1);
}

void Show_ICON_filename_SD(u32 show_offset, u32 file_select, u32 haveThumbnail)
{
    if (folder_total > MAX_folder || game_total_SD > MAX_files) return;
    u32 total = folder_total + game_total_SD;
    if (show_offset >= total) return;
    for (u32 row = 0; row < 10 && row < total - show_offset; row++)
        DrawBrowserRow(show_offset + row, row, row == file_select, haveThumbnail && row >= 4, SD_list);
}

void Show_ICON_filename_NOR(u32 show_offset, u32 file_select)
{
    if (game_total_NOR > MAX_NOR || show_offset >= game_total_NOR) return;
    for (u32 row = 0; row < 10 && row < game_total_NOR - show_offset; row++)
        DrawBrowserRow(show_offset + row, row, row == file_select, 0, NOR_list);
}

static void RefreshBrowserRows(u32 offset, u32 row, u32 direction, u32 thumb, PAGE_NUM page)
{
    u32 total = page == NOR_list ? game_total_NOR : folder_total + game_total_SD;
    if (game_total_NOR > MAX_NOR && page == NOR_list) return;
    if ((folder_total > MAX_folder || game_total_SD > MAX_files) && page == SD_list) return;
    if (row >= 10 || offset >= total || row >= total - offset) return;
    if (direction == 2 && row == 0) return;
    if (direction == 3 && (row == 9 || row + 1 >= total - offset)) return;
    if (direction != 2 && direction != 3) return;
    u32 old_row = direction == 2 ? row - 1 : row + 1;
    DrawBrowserRow(offset + old_row, old_row, 0, thumb && old_row >= 4, page);
    DrawBrowserRow(offset + row, row, 1, thumb && row >= 4, page);
}

void Refresh_filename(u32 show_offset,u32 file_select,u32 updown,u32 haveThumbnail)
{
    RefreshBrowserRows(show_offset, file_select, updown, haveThumbnail, SD_list);
}

void Refresh_filename_NOR(u32 show_offset,u32 file_select,u32 updown)
{
    RefreshBrowserRows(show_offset, file_select, updown, 0, NOR_list);
}
void Show_game_num(u32 count,u32 page_num)
{
	char msg[20];
	if(page_num == SD_list){
		if(game_total_SD+folder_total==0)
			count = 0;
		sprintf(msg,"[%03lu/%03lu]",count,game_total_SD+folder_total);
		DrawHZText12(msg,0,185,3, gl_color_text,1);
	}
}
//---------------------------------------------------------------------------------
void Show_free_space(void)
{
    AirNorSpace space;
    char msg[16];
    AirReadNorSpace(&space, NULL);
    if (AirNorNeedsRecovery()) snprintf(msg, sizeof msg, "Check NOR");
    else snprintf(msg, sizeof msg, "%luM free", (unsigned long)(space.free_pages / 8));
    DrawHZText12(msg, 0, 175, 3, gl_color_text, 1);
}
//---------------------------------------------------------------------------------

/* The browser stores CP936 names. Keep both bytes together as a long title
   crosses either end of its column, including the wrap back to the start. */
static unsigned NameUnitBytes(const char *name, unsigned pos, unsigned length)
{
    if (pos + 1 >= length) return 1;
    unsigned lead = (u8)name[pos], tail = (u8)name[pos+1];
    return (lead >= 0x81 && lead <= 0xfe && tail >= 0x40 &&
            tail <= 0xfe && tail != 0x7f) ? 2 : 1;
}

static void Filename_loop(u32 shift, u32 offset, u32 row, u32 haveThumbnail, PAGE_NUM page)
{
    if (shift < 21 || (shift - 21) % 8 || row >= 10) return;
    u32 total = page == NOR_list ? game_total_NOR : folder_total + game_total_SD;
    if (offset >= total || row >= total - offset) return;
    u32 index = offset + row;
    char *name;
    if (page == NOR_list) {
        if (game_total_NOR > MAX_NOR) return;
        name = pNorFS[index].filename;
    } else {
        if (folder_total > MAX_folder || game_total_SD > MAX_files) return;
        name = index < folder_total ? pFolder[index].filename :
                                      pFilename_buffer[index - folder_total].filename;
    }
    unsigned width = page == SD_list && haveThumbnail && row >= 4 ? 16 : 31;
    unsigned length = AirBoundedLength(name, AIR_FILENAME_CAPACITY);
    if (length <= width || length == AIR_FILENAME_CAPACITY) return;
    /* Traverse the title plus three space characters between repetitions. */
    unsigned wanted = (1 + (shift - 21) / 8) % (length + 3);
    unsigned pos = 0;
    while (pos < wanted) pos += NameUnitBytes(name, pos, length);
    char visible[32];
    unsigned count = 0;
    while (count < width) {
        if (pos >= length + 3) pos = 0;
        unsigned step = NameUnitBytes(name, pos, length);
        if (count + step > width) break;
        if (pos < length) memcpy(visible + count, name + pos, step);
        else visible[count] = ' ';
        pos += step;
        count += step;
    }
    visible[count] = 0;
    Clear(19, 20 + row * 14, width * 6, 13, gl_color_selectBG_sd, 1);
    DrawHZText12(visible, width, 19, 20 + row * 14, gl_color_text, 1);
}
void Show_MENU_btn(void)
{
    Clear(60, 117, 120, 14, gl_color_MENU_btn, 1);
    DrawHZText12(gl_menu_btn, 20, 63, 118, gl_color_text, 1);
}

void Show_MENU(u32 menu_select, PAGE_NUM page, u32 havecht, u32 Save_num, u32 emulator, u32 firstgame)
{
    static char *const save_type[] = {"< AUTO >", "< SRAM >", "<EEPROM8K>", "<EEPROM512>", "<FLASH64>", "<FLASH128>"};
    u32 count = page == NOR_list ? (firstgame ? 5 : 3) : 3 + !!havecht;
    if (page == SD_list && emulator) count = 1;
    for (u32 line = 0; line < count; line++) {
        u32 y = 30 + line * 14;
        char cheat_label[30];
        char *label = page == NOR_list ? gl_nor_op[line] : gl_rom_menu[line];
        u16 color = gl_color_text;
        if (page == SD_list && line == 3) {
            snprintf(cheat_label, sizeof cheat_label, "%s(%lu)", label, (unsigned long)gl_cheat_count);
            label = cheat_label;
            if (gl_cheat_count) color = gl_color_cheat_count;
        }
        Clear(59, y, 122, 13, line == menu_select ? AIR_UI_FOCUS : AIR_UI_BG, 1);
        if (line == menu_select) {
            Clear(59, y, 2, 13, AIR_UI_ACCENT, 1);
            color = AIR_UI_TEXT;
        }
        DrawHZText12(label, 20, 62, y, color, 1);
        if (page == SD_list && line == 2)
            DrawHZText12(save_type[Save_num <= 5 ? Save_num : 0], 11, 115, y, color, 1);
    }
    if (page == NOR_list && emulator) {
        char *engine = "Earlier install .esv";
        if (emulator == AIR_POCKETNES)
            engine = "PocketNES .nsv";
        else if (emulator == AIR_SATORU || emulator == AIR_SATORU_RAW)
            engine = "Satoru .ssv";
        DrawHZText12(engine, 20, 62, 102, AIR_UI_MUTED, 1);
    }
    if (page == SD_list && emulator) {
        DrawHZText12(emulator == 3 ? "PocketNES" : "Satoru", 18, 62, 55, AIR_UI_TEXT, 1);
        DrawHZText12("L + R  In game", 19, 62, 73, AIR_UI_MUTED, 1);
    }
    if (page == SD_list)
        DrawHZText12(gl_select_lang == 0xE1E1 ? "SELECT  Game setup" : "SELECT  游戏设置", 19, 62, 97, AIR_UI_MUTED, 1);
}
/* Compact map of the game area: each cell is one 128 KiB allocation page.
   The reserved 8 MiB OS region is excluded from all capacities. */
void Show_NOR_fat_use(void)
{
    u8 map[(NOR_FAT_SIZE + 7) / 8];
    AirNorSpace space;
    char line[44];
    Check_NOR_flash();
    AirReadNorSpace(&space, map);
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    Clear(0, 0, 4, 18, AIR_UI_ACCENT, 1);
    DrawHZText12(AirNorNeedsRecovery() ? "NOR storage - index mismatch" : "NOR storage",
                 0, 8, 3, AIR_UI_TEXT, 1);
    snprintf(line, sizeof line, AirNorNeedsRecovery() ? "Map free %lu KiB   Slots %lu/%u" : "Free %lu KiB   Slots %lu/%u free",
             (unsigned long)(space.free_pages * 128), (unsigned long)space.slots, MAX_NOR);
    DrawHZText12(line, 0, 8, 23, AIR_UI_TEXT, 1);
    snprintf(line, sizeof line, "Largest gap %lu KiB", (unsigned long)(space.largest_gap * 128));
    DrawHZText12(line, 0, 8, 38, AIR_UI_TEXT, 1);
    DrawHZText12("Mode B game", 0, 8, 55, AIR_UI_MUTED, 1);
    DrawHZText12(space.mode_b_index < MAX_NOR ? pNorFS[space.mode_b_index].filename : "No indexed game at first address",
                 37, 8, 68, AIR_UI_TEXT, 1);
    /* 64 columns by 15 rows. Coalesce adjacent occupied pages into bars. */
    Clear(24, 87, 192, 45, AIR_UI_PANEL, 1);
    for (u32 row = 0; row < 15; ++row) {
        u32 col = 0;
        while (col < 64) {
            u32 i = row * 64 + col;
            if (!(map[i >> 3] & (1u << (i & 7)))) { ++col; continue; }
            u32 first = col++;
            while (col < 64 && (map[(row * 64 + col) >> 3] & (1u << (col & 7)))) ++col;
            Clear(24 + first * 3, 87 + row * 3, (col - first) * 3, 2, AIR_UI_ACCENT, 1);
        }
    }
    if (AirNorNeedsRecovery()) {
        DrawHZText12("Writes locked. SELECT format   B Back", 0, 8, 143, AIR_UI_ACCENT, 1);
        for (;;) {
            VBlankIntrWait();
            scanKeys();
            u16 keys = keysDown();
            if (keys & KEY_B) return;
            if (keys & KEY_SELECT) {
                Clear(0, 92, 240, 68, AIR_UI_BG, 1);
                DrawHZText12("Erase ALL NOR games?", 0, 8, 93, AIR_UI_ACCENT, 1);
                DrawHZText12("A Erase   B Cancel", 0, 8, 124, AIR_UI_TEXT, 1);
                if (FormatNor()) Check_NOR_flash();
                return;
            }
        }
    }
    DrawHZText12("Red = used   128 KiB/cell     B Back", 0, 8, 143, AIR_UI_MUTED, 1);
    wait_btn();
}
//---------------------------------------------------------------------------------
void init_FAT_table(void)
{
	//memset(FAT_table_buffer,0,0x200);
	FAT_table_buffer[0] = 0x00000000;
	CpuFastSet( FAT_table_buffer, FAT_table_buffer, FILL | (FAT_table_size/4));
	FAT_table_buffer[2] = 0xFFFFFFFF;
}
//---------------------------------------------------------------------------------
/* ROMs are programmed through FatFs; the former unchecked direct-SD FAT
   builder was unused by the NOR loader and has been removed. */
//---------------------------------------------------------------------------------
/* Pending-save metadata stores the size in 512-byte sectors. */
static int Valid_save_size(FSIZE_t size)
{
	return size >= 0x200 && size <= MAX_pReadCache_size && (size & 0x1ff) == 0;
}

/* A02: reserve .air-new/.air-old siblings for recoverable save replacement.
   FAT rename is not power-loss atomic: preserve the last closed save until
   its replacement has been completely written and closed. */
static u8 Save_io_fault; /* A failed close or unverified marker locks save operations until reboot. */

static int Valid_save_name(const TCHAR *filename)
{
	size_t length = AirBoundedLength(filename, AIR_FILENAME_CAPACITY);
	size_t i;
	if(!length || length == AIR_FILENAME_CAPACITY) return 0;
    for(i = 0; i < length; ++i) {
        /* CP936 permits 0x5c as a trail byte. FatFs decodes that pair as a
           character, while a standalone 0x5c is a directory separator. */
        unsigned c = (u8)filename[i];
        if(c >= 0x81 && c <= 0xfe) {
            unsigned trail = (u8)filename[++i];
            if(trail < 0x40 || trail == 0x7f || trail > 0xfe) return 0;
        } else if(c == '/' || c == '\\' || c == ':' || c < 0x20) return 0;
    }
	if(!AirHasExtension(filename, "sav") && !AirHasExtension(filename, "esv") &&
       !AirHasExtension(filename, "ssv") && !AirHasExtension(filename, "nsv")) return 0;
    return 1;
}

static int Save_sidecar_paths(const TCHAR *filename, TCHAR *fresh, TCHAR *older)
{
    if(!Valid_save_name(filename)) return 0;
    size_t length = strlen(filename);
	memcpy(fresh, filename, length);
	memcpy(older, filename, length);
	memcpy(fresh + length, ".air-new", 9);
	memcpy(older + length, ".air-old", 9);
	return 1;
}

/* Snapshot paths are derived only after Save_sidecar_paths validates the
   canonical basename. Renaming a closed file retains its bytes and timestamp. */
static void Save_history_path(const TCHAR *filename, unsigned slot, TCHAR *path)
{
    size_t length = strlen(filename);
    memcpy(path, filename, length);
    memcpy(path + length, ".air-h1", 8);
    path[length + 6] += slot;
}

static int Archive_previous_save(const TCHAR *filename, const TCHAR *older, int damaged)
{
    TCHAR source[AIR_FILENAME_CAPACITY + 8], destination[AIR_FILENAME_CAPACITY + 8];
    FILINFO info;
    unsigned slot;
    /* A confirmed restore can rescue a truncated current save. Its original
       bytes have a separate reserved filename and are never overwritten. */
    if(damaged) {
        strcpy(destination, filename);
        strcat(destination, ".air-bad");
        int removed;
        return f_air_drop_alias(destination, older, &removed) == FR_OK &&
               (removed || f_rename(older, destination) == FR_OK);
    }
    /* Finish any cross-linked history renames before pruning. In descending
       order, keep the destination of each rotation and remove just its alias. */
    int removed;
    for(slot = AIR_HISTORY_SLOTS - 1; slot > 0; --slot) {
        Save_history_path(filename, slot, destination);
        Save_history_path(filename, slot - 1, source);
        if(f_air_drop_alias(destination, source, &removed) != FR_OK) return 0;
    }
    Save_history_path(filename, 0, destination);
    if(f_air_drop_alias(destination, older, &removed) != FR_OK) return 0;
    if(removed) return 1;
    /* Find the first gap. If a rename was interrupted after moving H2 to
       H3, retry by filling H2, leaving the older H3 intact. */
    for(slot = 0; slot < AIR_HISTORY_SLOTS; ++slot) {
        Save_history_path(filename, slot, destination);
        FRESULT result = f_stat(destination, &info);
        if(result == FR_NO_FILE) break;
        if(result != FR_OK || (info.fattrib & AM_DIR) || !Valid_save_size(info.fsize))
            return 0;
    }
    if(slot == AIR_HISTORY_SLOTS) {
        if(f_unlink(destination) != FR_OK) return 0;
        --slot;
    }
    while(slot) {
        Save_history_path(filename, --slot, source);
        if(f_rename(source, destination) != FR_OK) return 0;
        strcpy(destination, source);
    }
    return f_rename(older, destination) == FR_OK;
}

static int Recover_savefile(TCHAR *filename)
{
	TCHAR fresh[AIR_FILENAME_CAPACITY + 8], older[AIR_FILENAME_CAPACITY + 8];
	FILINFO info;
	FRESULT result;
	if(Save_io_fault || !Save_sidecar_paths(filename, fresh, older)) return 0;
    /* A completed fresh->canonical rename may still have left a second
       directory entry if a sector write failed. Do this before an identical
       pending save can return early, leaving the survivor exposed to unlink. */
    int removed;
    result = f_stat(fresh, &info);
    if(result == FR_OK) {
        if((info.fattrib & AM_DIR) || f_air_drop_alias(filename, fresh, &removed) != FR_OK) return 0;
    } else if(result != FR_NO_FILE) return 0;
    result = f_stat(older, &info);
	if(result == FR_NO_FILE) return 1;
	if(result != FR_OK || (info.fattrib & AM_DIR)) return 0;
    int damaged = !Valid_save_size(info.fsize);
	result = f_stat(filename, &info);
	if(result == FR_NO_FILE) return f_rename(older, filename) == FR_OK;
	if(result != FR_OK || (info.fattrib & AM_DIR)) return 0;
    if(f_air_drop_alias(filename, older, &removed) != FR_OK) return 0;
    if(removed) return 1;
    return Valid_save_size(info.fsize) && Archive_previous_save(filename, older, damaged);
}

/* A game can be launched and quit without saving. Avoid wearing the SD or
   evicting a useful revision when the pending SRAM equals the on-card save. */
static int Save_matches_cache(const TCHAR *filename, u32 size, int blank)
{
    FIL file;
    u8 sector[512] __attribute__((aligned(4)));
    /* Reuse only unused cache space. A blank transfer repeats 2 KiB.
       A live 128 KiB save needs the entire cache, so compare it one
       sector at a time without overwriting the second SRAM bank. */
    UINT chunk = blank ? 2048 : size <= 0x10000 ? 8192 : sizeof sector;
    u8 *block = chunk == sizeof sector ? sector : pReadCache + 0x10000;
    int match = 1;
    if(f_open(&file, filename, FA_READ) != FR_OK) return -1;
    if(f_size(&file) != size) match = -1;
    for(u32 offset = 0; match == 1 && offset < size; offset += chunk) {
        UINT got, n = size - offset < chunk ? size - offset : chunk;
        if(f_read(&file, block, n, &got) != FR_OK || got != n) {
            match = -1;
            break;
        }
        if(memcmp(block, pReadCache + (blank ? 0 : offset), n)) {
            match = 0;
            break;
        }
    }
    if(f_close(&file) != FR_OK) {
        Save_io_fault = 1;
        return -1;
    }
    return match;
}

static u32 Write_save_transaction(TCHAR *filename, u32 savesize, AirSaveOperation operation)
{
	TCHAR fresh[AIR_FILENAME_CAPACITY + 8], older[AIR_FILENAME_CAPACITY + 8];
	FILINFO info;
	FIL file;
	FRESULT result, close_result;
	UINT written;
	u32 offset;
	int exists, damaged = 0;
    const int blank = operation == SAVE_BLANK;
	if(!Save_sidecar_paths(filename, fresh, older) || !Recover_savefile(filename)) return 0;
	result = f_stat(filename, &info);
	if(result != FR_OK && result != FR_NO_FILE) return 0;
	exists = result == FR_OK;
	if(exists) {
        if(blank || operation == SAVE_IMPORT || (info.fattrib & AM_DIR)) return 0;
        damaged = !Valid_save_size(info.fsize);
        if(damaged) {
            TCHAR bad[AIR_FILENAME_CAPACITY + 8];
            if(operation != SAVE_RESTORE) return 0;
            strcpy(bad, filename);
            strcat(bad, ".air-bad");
            if(f_stat(bad, &info) != FR_NO_FILE) return 0;
        } else if(info.fsize == savesize) {
            int same = Save_matches_cache(filename, savesize, 0);
            if(same != 0) return same > 0;
        }
    }

	/* Only these reserved siblings belong to this transaction protocol. */
	result = f_stat(fresh, &info);
	if(result == FR_OK)
	{
		if((info.fattrib & AM_DIR) || f_unlink(fresh) != FR_OK) return 0;
	}
	else if(result != FR_NO_FILE) return 0;
	result = f_open(&file, fresh, FA_WRITE | FA_CREATE_NEW);
	if(result != FR_OK) return 0;
	if(blank) memset(pReadCache, 0xFF, 0x800);
	for(offset = 0; offset < savesize; offset += written)
	{
		/* Buffer one byte before the first direct sector write. On exFAT a
           failed direct first write could otherwise close a zero-length file
           with a newly allocated first cluster that FatFs cannot unlink. */
        UINT position = offset & 0x7ff;
        UINT chunk = offset ? 0x800 - position : 1;
        if(chunk > savesize - offset) chunk = savesize - offset;
        written = 0;
        result = f_write(&file, pReadCache + (blank ? position : offset), chunk, &written);
		if(result != FR_OK || written != chunk) break;
	}
	close_result = f_close(&file);
	if(close_result != FR_OK) Save_io_fault = 1;
	if(result != FR_OK || offset != savesize || close_result != FR_OK)
	{
		/* A failed close retains a valid FIL: never unlink that open file. */
		if(close_result == FR_OK) f_unlink(fresh);
		return 0;
	}
    /* Verify the closed replacement before moving either the live save or
       its history. A reported write/close success can hide a lost sector. */
    if(Save_matches_cache(fresh, savesize, blank) != 1) return 0;
	if(exists && f_rename(filename, older) != FR_OK) return 0;
    if(f_rename(fresh, filename) != FR_OK)
	{
		/* Retain the backup even if rollback itself fails. Startup/load also
		   recovers this state before treating the save as missing. */
		if(exists && f_stat(filename, &info) == FR_NO_FILE) f_rename(older, filename);
		return 0;
	}
	return !exists || Archive_previous_save(filename, older, damaged);
}

/* Shared staging path for SRAM loads and SD-only restores. Failed reads
   and failed closes must never publish a partially read save. */
static u8 Read_save_to_cache(const TCHAR *path, u32 *out_size)
{
    FIL file;
    UINT got = 0;
    if(Save_io_fault) return 4;
    FRESULT result = f_open(&file, path, FA_READ);
    /* Only a missing leaf returned by open permits creating a new save. */
    if(result != FR_OK) return result == FR_NO_FILE ? AIR_SAVE_ABSENT : 4;
    FSIZE_t size = f_size(&file);
    int valid = Valid_save_size(size) &&
                f_read(&file, pReadCache, (UINT)size, &got) == FR_OK && got == size;
    if(f_close(&file) != FR_OK) {
        Save_io_fault = 1;
        return 4;
    }
    if(!valid) return 4;
    *out_size = (u32)size;
    return 0;
}

/* The packed emulator formats share a record layout. The tail is live
   cartridge RAM and must never be mistaken for another packed record. */
static u8 Emulator_save_error(unsigned kind, u32 size, u32 rom_id)
{
    const u8 *data = pReadCache;
    u32 id;
    memcpy(&id, data, sizeof id);
    if(kind == AIR_SATORU_RAW) {
        /* MBC30 owns all 64 KiB. Refuse a packed import instead of
           letting the raw cartridge overwrite another emulator's records. */
        return size == 0x10000 && !(id >= 0x57a731d7 && id <= 0x57a731d9) ? 0 : 0x11;
    }
    if(id == 0 || id == 0xffffffff) {
        /* Fresh saves may be erased or zero-filled. A missing header in
           a nonblank file is never permission to reinitialize that file. */
        for(unsigned i = 4; i < size; ++i)
            if(data[i] != data[0]) return 0x11;
        return 0;
    }
    int nes = kind == 3 || kind == AIR_POCKETNES;
    u32 first_id = nes ? 0x57a731d7 : 0x57a731d8;
    if(id != first_id && id != first_id + 1) return 0x11;
    /* A 32 KiB image may have live RAM at 0x6000, or may be truncated.
       Padding it would silently replace that data with an empty tail. */
    if(size < 0x10000) return 0x11;
    unsigned offset = 4, limit = 0xe000;
    /* Satoru reserves owner zero. PocketNES marks a live zero checksum
       in its configuration. Earlier .esv installs have no ID in NOR. */
    int single = kind == AIR_SATORU || kind == AIR_POCKETNES;
    if(kind == AIR_SATORU && !rom_id) rom_id = 0x07524941u;
    int has_config = 0;
    while(offset + 8 <= limit) {
        const u8 *record = data + offset;
        unsigned length = record[0] | (record[1] << 8);
        unsigned type = record[2] | (record[3] << 8);
        if(!length) {
            u32 end;
            memcpy(&end, record + 4, sizeof end);
            return !type && (end == 0xffffffff || end == 0) ? 0 : 0x11;
        }
        if(length < 48 || (length & 3) || offset + length > limit ||
           type > (nes ? 3u : 2u)) return 0x11;
        if(single) {
            u32 owner;
            memcpy(&owner, record + 12, sizeof owner);
            if(type == 2) {
                if(owner || record[19]) return 0x11;  /* CFG + terminator */
                memcpy(&owner, record + 8, sizeof owner);
                if(!nes && record[7] && !owner) return 0x11;
                if((owner || (nes && record[6] == 0x5a)) && owner != rom_id)
                    return 0x13;
            } else if(owner != rom_id) return 0x13;
        }
        if(type == 2) {
            if(has_config || memcmp(record + 16, "CFG", 3) ||
               (length != 48 && kind != AIR_SATORU)) return 0x11;
            has_config = 1;
            if(!nes && record[7]) {
                /* Satoru can reserve the upper 32 KiB for live saves. */
                if(kind != AIR_SATORU) return 0x11;
                limit = 0x8000;
            }
        } else if(length == 48) return 0x11;
        offset += length;
    }
    return 0x11;
}

/* ReadSram performs byte accesses as required by the cartridge SRAM bus. */
static int Verify_save_bank(const u8 *expected, u32 size)
{
    u8 block[512] __attribute__((aligned(4)));
    for(u32 offset = 0; offset < size; offset += sizeof block) {
        ReadSram(SRAMSaver + offset, block, sizeof block);
        if(memcmp(block, expected + offset, sizeof block)) return 0;
    }
    return 1;
}

static u8 IWRAM_CODE Load_savefile_sized(TCHAR *filename, u32 minimum_size,
                                         u32 *loaded_size, unsigned kind, u32 rom_id)
{
    if(minimum_size && !Valid_save_size(minimum_size)) return 4;
    if(!Recover_savefile(filename)) return 4;
    u32 filesize;
    u8 read_error = Read_save_to_cache(filename, &filesize);
    if(read_error) return read_error;
    if(kind) {
        u8 error = Emulator_save_error(kind, filesize, rom_id);
        if(error) return error;
    }

    /* A smaller native save is padded to its chip size. For an emulator
       only a verified blank can be short. Preserve its fill pattern. */
    u32 loadsize = filesize > minimum_size ? filesize : minimum_size;
    if(loadsize > filesize)
        memset(pReadCache + filesize, kind ? pReadCache[0] : 0xff, loadsize - filesize);
    u32 first_bank = loadsize > 0x10000 ? 0x10000 : loadsize;
    /* Stage, close and validate ownership before touching the save bus. */
    Bank_Switching(0);
    SetRampage(0x0);
    WriteSram(SRAMSaver, pReadCache, first_bank);
    int verified = 1;
    if(loadsize > first_bank) {
        SetRampage(0x10);
        WriteSram(SRAMSaver, pReadCache + first_bank, loadsize - first_bank);
        verified = Verify_save_bank(pReadCache + first_bank, loadsize - first_bank);
    }
    SetRampage(0x0);
    if(!verified || !Verify_save_bank(pReadCache, first_bank)) return 0x12;
    if(loaded_size) *loaded_size = loadsize;
    return 0;
}

/* The original AIR kernel writes the entire 512-byte pending-save record.
   A partially cleared record can otherwise appear empty from its tag alone. */
int AirSaveReady(void)
{
    if(Save_io_fault) return 0;
    u16 empty = Read_sav_info(0);
    if(empty != 0 && empty != 0xffff) return 0;
    for(unsigned i = 1; i < 0x100; ++i)
        if(Read_sav_info(i) != empty) return 0;
    return 1;
}

static int Commit_save_marker(void)
{
    Save_sav_info(SAV_info_buffer, 0x200);
    for(unsigned i = 0; i < 0x100; ++i) {
        if(Read_sav_info(i) != SAV_info_buffer[i]) {
            Save_io_fault = 1;
            return 0;
        }
    }
    return 1;
}

int AirHistoryList(char *save_name, AirSaveVersion versions[AIR_HISTORY_SLOTS])
{
    TCHAR path[AIR_FILENAME_CAPACITY + 8];
    FILINFO info;
    int count = 0;
    if(Save_io_fault || !Valid_save_name(save_name)) return -1;
    for(unsigned slot = 0; slot < AIR_HISTORY_SLOTS; ++slot) {
        Save_history_path(save_name, slot, path);
        FRESULT result = f_stat(path, &info);
        if(result == FR_NO_FILE) continue;
        if(result != FR_OK || (info.fattrib & AM_DIR) || !Valid_save_size(info.fsize)) return -1;
        versions[count++] = (AirSaveVersion){(u32)info.fsize, info.fdate, info.ftime, slot};
    }
    return count;
}

int AirHistoryRestore(char *save_name, unsigned slot)
{
    TCHAR path[AIR_FILENAME_CAPACITY + 8];
    if(!AirSaveReady() || slot >= AIR_HISTORY_SLOTS || !Valid_save_name(save_name))
        return 0;
    Save_history_path(save_name, slot, path);
    u32 size;
    return !Read_save_to_cache(path, &size) && Write_save_transaction(save_name, size, SAVE_RESTORE);
}

u32 IWRAM_CODE Loadsavefile(TCHAR *filename)
{
    return Load_savefile_sized(filename, 0, NULL, 0, 0) == 0;
}
//---------------------------------------------------------------------------------
static int IWRAM_CODE Read_save_sram(u32 savesize)
{
	u32 first_bank;
	if(!Valid_save_size(savesize)) return 0;
	/* Restore the SRAM selector before any SD operation can fail. */
	first_bank = savesize > 0x10000 ? 0x10000 : savesize;
	SetRampage(0x0);
	ReadSram(SRAMSaver, pReadCache, first_bank);
	if(savesize > first_bank)
	{
		SetRampage(0x10);
		ReadSram(SRAMSaver, pReadCache + first_bank, savesize - first_bank);
	}
	SetRampage(0x0);
	return 1;
}

/* Always preserve pending SRAM, including a damaged container, so it
   can be recovered. Launch and manual backups validate against NOR. */
u32 IWRAM_CODE Save_savefile(TCHAR *filename,u32 savesize)
{
    return Read_save_sram(savesize) &&
           Write_save_transaction(filename, savesize, SAVE_FROM_CACHE);
}
//---------------------------------------------------------------------------------
u32 SavefileWrite(TCHAR *filename,u32 savesize)
{
	if(!Valid_save_size(savesize)) return 0;
	return Write_save_transaction(filename, savesize, SAVE_BLANK);
}
//---------------------------------------------------------------
u8 Check_saveMODE(u8 gamecode[])
{
    u32 low = 0, high = AIR_SAVE_MODE_INDEX_COUNT;
    u32 key;
    if (!gamecode) return 0x10;
    /* Byte loads support unaligned headers; no DMA/cache mutation is needed. */
    key = ((u32)gamecode[0] << 24) | ((u32)gamecode[1] << 16) |
          ((u32)gamecode[2] << 8) | (u32)gamecode[3];
    while (low < high) {
        u32 middle = low + (high - low) / 2;
        u32 candidate = air_save_mode_keys[middle];
        if (candidate == key) return air_save_mode_values[middle];
        if (candidate < key) low = middle + 1;
        else high = middle;
    }
    return 0x10;
}
//---------------------------------------------------------------
u8 Get_saveMODE(u8 Save_num,u32 gamefilesize)
{
	u8 saveMODE;
	if(Save_num==0)//auto
	{
		saveMODE = Check_saveMODE(GAMECODE);
	}
	else //Manual selection
	{
		switch(Save_num)
		{
			case 0x1:saveMODE=0x11;break;//SRAM
			case 0x2:
				if(gamefilesize> 0x1200000){//some eeprom modify rom 
					saveMODE=0x23;//32M //EEPROM8K
				}
				else{ 
					saveMODE=0x22;//EEPROM8K
				}
				break;
			case 0x3:saveMODE=0x21;break;//EEPROM512
			case 0x4:saveMODE=0x32;break;//FLASH64
			case 0x5:saveMODE=0x31;break;//FLASH128
			case 0xf:saveMODE=0x10;break;	
			default:saveMODE=0x00;break;					
		}
	}
	return saveMODE;
}
//---------------------------------------------------------------------------------
void CheckLanguage(void)
{
	//read setting
	gl_select_lang =  Read_SET_info(address_language);
	if( (gl_select_lang != 0xE1E1) && (gl_select_lang != 0xE2E2))
	{
		gl_select_lang = 0xE1E1;
	}
	
	if(gl_select_lang == 0xE1E1)//english
	{
		LoadEnglish();
	}
	else//中文
	{
		LoadChinese();
	}
}
//---------------------------------------------------------------------------------
void CheckSwitch(void)
{
	gl_reset_on = Read_SET_info(address_v_reset);

	gl_cheat_on = Read_SET_info(address_v_cheat);
	if( (gl_reset_on != 0x0) && (gl_reset_on != 0x1))
	{
		gl_reset_on = 0x0;
	}

	if( (gl_cheat_on != 0x0) && (gl_cheat_on != 0x1))
	{
		gl_cheat_on = 0x0;
	}		
	
	gl_show_Thumbnail = Read_SET_info(address_show_Thumbnail);
	if( (gl_show_Thumbnail != 0x0) && (gl_show_Thumbnail != 0x1))
	{
		gl_show_Thumbnail = 0x0;
	}
	
	
	gl_auto_save_sel = Read_SET_info(address_auto_save_sel);
	if( (gl_auto_save_sel != 0x0) && (gl_auto_save_sel != 0x1))
	{
		gl_auto_save_sel = 0x0;
	}	
	
	gl_ModeB_init = Read_SET_info(address_ModeB_INIT);
	if( (gl_ModeB_init != 0x0) && (gl_ModeB_init != 0x1) )
	{
		gl_ModeB_init = 0x1;
	}
		
}
//---------------------------------------------------------------------------------
void ShowTime(u32 page_num, u32 poll)
{
    static unsigned countdown, last_page = ~0u, last_time;
    if (page_num != SD_list && page_num != NOR_list) return;
    int same_page = page_num == last_page;
    if (poll && same_page && countdown) { --countdown; return; }
    countdown = 7;
    u8 raw[3];
    rtc_enable();
    rtc_gettime(raw);
    rtc_disenable();
    delay(5);

    unsigned hour = UNBCD(raw[0] & 0x3f);
    unsigned minute = UNBCD(raw[1] & 0x7f);
    unsigned second = UNBCD(raw[2] & 0x7f);
    if (hour > 23) hour = 0;
    if (minute > 59) minute = 0;
    if (second > 59) second = 0;
    unsigned time = (hour << 16) | (minute << 8) | second;
    /* A backdrop redraw invalidates the visible text even in the same second. */
    if (poll && same_page && time == last_time) return;
    char text[9];
    snprintf(text, sizeof text, "%02u:%02u:%02u", hour, minute, second);
    const u16 *background = (const u16 *)(page_num == SD_list ? gImage_SD : gImage_NOR);
    DrawClockText(background, AIR_LIST_CLOCK_X, AIR_LIST_CLOCK_Y, AIR_LIST_CLOCK_WIDTH, text, 0, 0);
    last_time = time;
    last_page = page_num;
}

static void DrawListBackdrop(u32 page)
{
    u16 *background = page == SD_list ? gImage_SD : gImage_NOR;
    ShowTime(page, 0);
    RestoreClockBackdrop(background, 0, AIR_LIST_CLOCK_X, AIR_LIST_CLOCK_Y, AIR_LIST_CLOCK_WIDTH);
}

//---------------------------------------------------------------------------------
//---------------------------------------------------------------
u32 IWRAM_CODE LoadEMU2NOR(TCHAR *filename, u32 NORaddress, u32 is_EMU, const AirEmuProfile *settings)
{
    UINT ret;
    FSIZE_t disk_size;
    u32 filesize, fileneedsize, rom_start_address, Write2Addr;
    u32 remaining, blocknum, readsize, offset;
    FM_NOR_FS tmpNorFS;
    u16 mode_b_header[96];
    char msg[20];
    size_t name_length;
    (void)NORaddress;

    if(Read_S98NOR_ID() != NOR_ID) return 1;
    if(is_EMU < 1 || is_EMU > 3) return 3;
    name_length = AirBoundedLength(filename, sizeof tmpNorFS.filename);
    if(name_length == 0 || name_length == sizeof tmpNorFS.filename) return 3;
    if (!settings) return 3;
    const int nes = is_EMU == 3;
    const u8 *core = nes ? pocketnes_air_gba : satoru_air_gba;
    u32 core_size = nes ? pocketnes_air_gba_size : satoru_air_gba_size;
    /* NES PRG uses 256-byte pages after a 48-byte wrapper and 16-byte
       header. A trainer adds 512 bytes, preserving alignment. */
    rom_start_address = nes ? ((core_size + 64 + 255) & ~255u) - 16 : core_size;
    if ((core_size & 3) || (nes && rom_start_address >= MAX_pReadCache_size)) return 3;
    /* Read and validate the first two SD sectors before any NOR erase.
       Reuse them in the image, even if the emulator occupies >1 block. */
    u8 header[AIR_EMU_HEADER_BYTES] __attribute__((aligned(4)));
    uint32_t skip = 0;
    if ((rom_start_address % MAX_pReadCache_size) + 0x4010u > MAX_pReadCache_size)
        return 3;
    if (f_open(&gfile, filename, FA_READ) != FR_OK) return 3;
    disk_size = f_size(&gfile);
    if (disk_size == 0 || disk_size > 0x02000000u - rom_start_address)
        goto io_failure;
    if (disk_size < sizeof header)
        return f_close(&gfile) == FR_OK ? AIR_EMU_INVALID : 3;
    if (f_read(&gfile, header, sizeof header, &ret) != FR_OK || ret != sizeof header)
        goto io_failure;
    int invalid = AirCheckEmuRom(header, (u32)disk_size, is_EMU, &skip);
    if (invalid) return f_close(&gfile) == FR_OK ? invalid : 3;
    filesize = (u32)disk_size - skip;
    fileneedsize = (rom_start_address + filesize + 0x3ffff) & ~0x3ffff;
    if(fileneedsize > NOR_end_address - First_game_address) goto io_failure;

    Check_NOR_flash();
    if (AirNorNeedsRecovery()) return f_close(&gfile) == FR_OK ? 5 : 3;
    Write2Addr = AirFindGameSpace(fileneedsize);
    if(Write2Addr == 0) return f_close(&gfile) == FR_OK ? 2 : 3;
    if(Write2Addr < First_game_address || Write2Addr >= NOR_end_address ||
       (Write2Addr & 0x1ffff) || fileneedsize > NOR_end_address - Write2Addr)
        goto io_failure;

    memset(&tmpNorFS, 0, sizeof tmpNorFS);
    tmpNorFS.rompage = Write2Addr >> 17;
    tmpNorFS.filesize = fileneedsize;
    tmpNorFS.savemode = 0xee;
    tmpNorFS.reserved1 = AirInstallKind(is_EMU);
    if (tmpNorFS.reserved1 == AIR_SATORU && AirGBUsesRawSave(header + skip))
        tmpNorFS.reserved1 = AIR_SATORU_RAW;
    /* The scan above also establishes the save-name owners. Validate
       the actual ROM and capacity before claiming any save name. */
    if (!AirConfirmInstallSave(currentpath, filename, tmpNorFS.reserved1))
        return f_close(&gfile) == FR_OK ? AIR_INSTALL_CANCELED : 3;
    memcpy(tmpNorFS.filename, filename, name_length + 1);
    memcpy(tmpNorFS.gamename, core + 0xa0, sizeof tmpNorFS.gamename);

    Clear(0,0,240,160,gl_color_cheat_black,1);
    DrawHZText12(filename,36,12,74,gl_color_text,1);
    DrawHZText12(gl_writing,0,78,160-15,gl_color_text,1);
    remaining = filesize;
    for(blocknum = 0; blocknum < fileneedsize; blocknum += MAX_pReadCache_size) {
        sprintf(msg, "%luMb", (unsigned long)(blocknum / 0x20000));
        Clear(78+54,160-15,110,15,gl_color_cheat_black,1);
        DrawHZText12(msg,0,78+54,160-15,gl_color_text,1);
        offset = 0;
        if (blocknum < core_size) {
            offset = core_size - blocknum;
            if (offset > MAX_pReadCache_size) offset = MAX_pReadCache_size;
            DMA3COPY(core + blocknum, pReadCache, DMA32 | (offset >> 2));
            __asm__ volatile ("" ::: "memory");
        }
        if (blocknum == 0) {
            const u8 options[] = {settings->scale, settings->effect, settings->palette, settings->gamma};
            if (nes) {
                memset(pReadCache + offset, 0, rom_start_address - offset);
                offset = rom_start_address;
                *(u32 *)(pReadCache + offset - 0x30) = 0x45564153;
                *(u32 *)(pReadCache + offset - 0x10) = filesize;
                memcpy(pReadCache + offset - 4, options, sizeof options);
            } else {
                memcpy(pReadCache + SATORU_AIR_VIDEO_OFFSET, options, sizeof options);
                *(u32 *)(pReadCache + SATORU_AIR_GAME_BYTES_OFFSET) = filesize;
            }
        }
        if (offset < MAX_pReadCache_size && blocknum + offset == rom_start_address) {
            memcpy(pReadCache + offset, header + skip, sizeof header - skip);
            offset += sizeof header - skip;
            remaining -= sizeof header - skip;
        }
        readsize = MAX_pReadCache_size - offset;
        if (readsize > remaining) readsize = remaining;
        if (readsize && (f_read(&gfile, pReadCache + offset, readsize, &ret) != FR_OK || ret != readsize))
            goto io_failure;
        remaining -= readsize;
        offset += readsize;
        if (offset < MAX_pReadCache_size)
            memset(pReadCache + offset, 0xff, MAX_pReadCache_size - offset);
        if (blocknum <= rom_start_address && rom_start_address - blocknum < MAX_pReadCache_size) {
            /* Reuse this block for the core's save-owner check. These
               previously unused fields belong only to A07 emulator records. */
            u32 id = AirEmuSaveID(pReadCache + (rom_start_address - blocknum), tmpNorFS.reserved1);
            tmpNorFS.is_64MBrom = (u16)id;
            tmpNorFS.reserved2 = (u16)(id >> 16);
        }
        if (Write2Addr == First_game_address && blocknum == 0) {
            memcpy(mode_b_header, pReadCache, sizeof mode_b_header);
            memset(pReadCache, 0xff, sizeof mode_b_header);
        }
        if (!AirProgramGameBlock(Write2Addr + blocknum))
            return f_close(&gfile) == FR_OK ? 4 : 3;
    }
    u32 close_result = f_close(&gfile);
    if(remaining || close_result != FR_OK) return 3;
    if (Write2Addr == First_game_address && !AirCommitModeBHeader(mode_b_header)) return 4;
    /* Every staged byte was read back and the source file closed. */
    return AirPublishNorGame(&tmpNorFS) ? 0 : 5;
io_failure:
    f_close(&gfile);
    return 3;
}
//---------------------------------------------------------------------------------
extern u16 SET_info_buffer[0x100] EWRAM_BSS;
static int Update_setting(u16 address, u16 value)
{
    if (address >= sizeof SET_info_buffer / sizeof SET_info_buffer[0]) return 0;
    if (Read_SET_info(address) == value) return 1;
    for (u32 i = 0; i < sizeof SET_info_buffer / sizeof SET_info_buffer[0]; i++)
        SET_info_buffer[i] = Read_SET_info(i);
    SET_info_buffer[address] = value;
    return Save_SET_info(SET_info_buffer, sizeof SET_info_buffer);
}
//---------------------------------------------------------------------------------
//Sort folder
/* Stable directory sort. The only callers run directly after ReadSDDirectory,
   before thumbnail/game reads, so the existing cache is available as scratch.
   Each merge pass copies at most 512 * 104 bytes; no extra RAM is allocated. */
static void AirSortDirectoryRecords(void *records, u32 count, u32 record_size, u32 capacity)
{
    u8 *source = records, *target = pReadCache, *swap;
    u32 width, first, index, shifted = 0;
    if (!records || count < 2 || count > capacity || !record_size ||
        record_size > MAX_pReadCache_size / count) return;

    /* Keep ordered directories cheap; repair small disorder with at most
       32 total record shifts. Validate the budget before staging a record,
       so merge fallback always sees complete committed records. */
    for (index = 1; index < count; index++) {
        u32 low, high, distance;
        if (strcmp((char*)source + (index - 1) * record_size,
                   (char*)source + index * record_size) <= 0) continue;
        low = 0; high = index;
        while (low < high) {
            u32 middle = low + (high - low) / 2;
            if (strcmp((char*)source + middle * record_size,
                       (char*)source + index * record_size) <= 0)
                low = middle + 1;
            else high = middle;
        }
        distance = index - low;
        if (distance > 32 - shifted) break;
        memcpy(pReadCache, source + index * record_size, record_size);
        memmove(source + (low + 1) * record_size, source + low * record_size,
                distance * record_size);
        memcpy(source + low * record_size, pReadCache, record_size);
        shifted += distance;
    }
    if (index == count) return;

    for (width = 1; width < count; width *= 2) {
        for (first = 0; first < count; first += width * 2) {
            u32 middle = first + width < count ? first + width : count;
            u32 end = first + width * 2 < count ? first + width * 2 : count;
            u32 left = first, right = middle, out;
            if (middle == end ||
                strcmp((char*)source + (middle - 1) * record_size,
                       (char*)source + middle * record_size) <= 0) {
                memcpy(target + first * record_size, source + first * record_size,
                       (end - first) * record_size);
                continue;
            }
            for (out = first; out < end; out++) {
                u32 take;
                if (left < middle && (right == end ||
                    strcmp((char*)source + left * record_size,
                           (char*)source + right * record_size) <= 0))
                    take = left++;
                else
                    take = right++;
                memcpy(target + out * record_size, source + take * record_size, record_size);
            }
        }
        swap = source; source = target; target = swap;
    }
    if (source != (u8*)records) memcpy(records, source, count * record_size);
}

void Sort_folder(u32 count)
{
    AirSortDirectoryRecords(pFolder, count, sizeof pFolder[0], MAX_folder);
}
//---------------------------------------------------------------------------------
//Sort file 
void Sort_file(u32 count)
{
    AirSortDirectoryRecords(pFilename_buffer, count, sizeof pFilename_buffer[0], MAX_files);
}	
//---------------------------------------------------------------------------------
u32 Load_Thumbnail(TCHAR *pfilename_pic)
{
    UINT bytes;
    FRESULT result, close_result;
    TCHAR picpath[30], gamepath[MAX_path_len + AIR_FILENAME_CAPACITY];
    if(AirBoundedLength(currentpath, sizeof currentpath) == sizeof currentpath ||
       !AirJoinPath(gamepath, sizeof gamepath, currentpath, pfilename_pic)) return 0;
    if(f_open(&gfile, gamepath, FA_READ) != FR_OK) return 0;
    result = f_lseek(&gfile, 0xac);
    if(result == FR_OK) result = f_read(&gfile, GAMECODE, sizeof GAMECODE, &bytes);
    close_result = f_close(&gfile);
    if(result != FR_OK || close_result != FR_OK || bytes != sizeof GAMECODE) return 0;
    /* Game codes are pathname components, not arbitrary ROM-header bytes. */
    for(u32 n = 0; n < sizeof GAMECODE; n++)
        if(!((GAMECODE[n] >= 'A' && GAMECODE[n] <= 'Z') ||
             (GAMECODE[n] >= '0' && GAMECODE[n] <= '9'))) return 0;
    sprintf(picpath, "/IMGS/%c/%c/%c%c%c%c.bmp", GAMECODE[0], GAMECODE[1],
            GAMECODE[0], GAMECODE[1], GAMECODE[2], GAMECODE[3]);
    if(f_open(&gfile, picpath, FA_READ) != FR_OK) return 0;
    /* Legacy thumbnails contain a 54-byte header and 120 x 80 halfwords.
       Some packs omit the two trailing pad bytes. */
    const UINT needed = 54 + 120 * 80 * 2;
    result = f_read(&gfile, pReadCache + 0x10000, needed, &bytes);
    close_result = f_close(&gfile);
    return result == FR_OK && close_result == FR_OK && bytes == needed;
}
//---------------------------------------------------------------------------------
/* Show the complete filename before a destructive choice. Wrap between
   CP936 characters so a long common prefix cannot hide the extension. */
static void FileDialog(TCHAR *name, const char *title, const char *hint)
{
    unsigned length = AirBoundedLength(name, AIR_FILENAME_CAPACITY);
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    Clear(0, 0, 240, 20, AIR_UI_PANEL, 1);
    DrawHZText12((char *)title, 37, 8, 4, AIR_UI_ACCENT, 1);
    unsigned start = 0, y = 42;
    while (start < length) {
        unsigned end = start;
        while (end < length) {
            unsigned step = NameUnitBytes(name, end, length);
            if (end + step - start > 37) break;
            end += step;
        }
        DrawHZText12(name + start, end - start, 8, y, AIR_UI_TEXT, 1);
        start = end;
        y += 16;
    }
    if (hint) DrawHZText12((char *)hint, 37, 8, 142, AIR_UI_TEXT, 1);
}

static int ConfirmDelete(TCHAR *name, u32 slot)
{
    if (!*name || AirBoundedLength(name, AIR_FILENAME_CAPACITY) == AIR_FILENAME_CAPACITY) return 0;
    char title[40];
    if (slot) snprintf(title, sizeof title, "NOR #%u   %s?", (unsigned)slot, gl_nor_op[1]);
    else snprintf(title, sizeof title, "SD   %s?", gl_LSTART_help);
    FileDialog(name, title, gl_menu_btn);
    for (;;) {
        VBlankIntrWait();
        scanKeys();
        u16 pressed = keysDown();
        if (pressed & KEY_B) return 0;
        if (pressed & KEY_A) return 1;
    }
}

void SD_list_L_START(u32 show_offset,u32 file_select,u32 folder_total)
{
    u32 selected = show_offset + file_select;
    TCHAR deletepath[MAX_path_len + AIR_FILENAME_CAPACITY];
    if(selected < show_offset || !AirIsFileSelection(selected, folder_total, game_total_SD)) return;
    TCHAR *filename = pFilename_buffer[selected - folder_total].filename;
    if(AirBoundedLength(currentpath, sizeof currentpath) == sizeof currentpath ||
       !AirJoinPath(deletepath, sizeof deletepath, currentpath, filename)) {
        Show_error_num(0);
        return;
    }
    if (ConfirmDelete(filename, 0) && f_unlink(deletepath) != FR_OK)
        Show_error_num(1);
}
//---------------------------------------------------------------------------------
u32 Check_file_type(TCHAR *pfilename)
{
	//u32 is_EMU;
	if(AirHasExtension(pfilename, "gba"))
	{
		return 0;
	}	
	else if(AirHasExtension(pfilename, "gbc"))
	{
    return 1;
	}
	else if(AirHasExtension(pfilename, "gb"))
	{
    return 2;
	}
	else if(AirHasExtension(pfilename, "nes"))
	{
    return 3;
	}
	else 
	{
		return 0xff;
	}	
}
//---------------------------------------------------------------------------------
void Show_error_num(u8 error_num)
{
    AirRememberError(error_num);
    const char *text = AirErrorText(error_num);
    if (gl_select_lang != 0xE1E1 && error_num <= 6) {
        const char *localized[] = { gl_error_0, gl_error_1, gl_error_2, gl_error_3,
                                    gl_error_4, gl_error_5, gl_error_6 };
        if (localized[error_num]) text = localized[error_num];
    }
    Clear(90, 1, 148, 15, AIR_UI_FOCUS, 1);
    DrawHZText12((char *)text, 24, 92, 2, AIR_UI_TEXT, 1);
    wait_btn();
}
//---------------------------------------------------------------------------------
u32 Get_savefilesize(BYTE saveMODE)
{
	u32 savefilesize;
	switch(saveMODE)
	{
		case 0x00:savefilesize=0x0;break;//no save
		case 0x11:savefilesize=0x8000;break;//SRAM_TYPE 32k
		case 0x21:savefilesize=0x200;break;//EEPROM_TYPE 512
		case 0x22:savefilesize=0x2000;break;//EEPROM_TYPE 8k	
		case 0x23:savefilesize=0x2000;break;//EEPROM_TYPE v125 v126 must use 8k
		case 0x32:savefilesize=0x10000;break;//FLASH_TYPE 64k
		case 0x33:savefilesize=0x10000;break;//FLASH512_TYPE 64k	
		case 0x31:savefilesize=0x20000;break;//FLASH1M_TYPE 128k
		case 0xee:savefilesize=0x10000;break;//EMU 64k	
		default:	savefilesize=0x10000;break;//UNKNOW,FF  for homebrew SRAM_TYPE	//2018-4-23 some emu homebrew need 64kByte	
	}
	return 	savefilesize;
}
//---------------------------------------------------------------------------------
/* Only fixed, recognized hardware save modes impose a minimum. Preserve the
   vendor's existing-file sizing for unknown/homebrew mode0x10 and no-save0. */
static u32 Required_savefilesize(BYTE saveMODE)
{
    switch(saveMODE) {
        case 0x11: case 0x21: case 0x22: case 0x23:
        case 0x31: case 0x32: case 0x33: case 0xee:
            return Get_savefilesize(saveMODE);
        default: return 0;
    }
}

/* Compact only the in-memory copy. Old save states and cheats can depend
   on a particular build. Preserve packed battery data, config and the
   owner's live 8 KiB exactly. The ESV itself is never changed. */
static int Stage_legacy_battery(unsigned kind, u32 size, u32 rom_id)
{
    if(kind != AIR_SATORU && kind != AIR_POCKETNES) return 0;
    int nes = kind == AIR_POCKETNES;
    /* A zero GB owner cannot distinguish live progress from stale RAM. */
    if(!nes && !rom_id) return 0;
    if(size < 0x10000 || Emulator_save_error(nes ? 3 : 2, size, 0)) return 0;
    /* D8 is also a temporary PocketNES size-probe marker. Require a
       finished NES header to avoid importing a Game Boy save as NES. */
    if(pReadCache[0] != (nes ? 0xd7 : 0xd8)) return 0;
    unsigned dest = 4, at = 4;
    int battery = 0;
    while(at + 8 <= 0xe000) {
        u8 *record = pReadCache + at;
        unsigned length = record[0] | (record[1] << 8);
        if(!length) break;
        if(record[2] == 1) {
            u32 saved_id, ram_size;
            memcpy(&saved_id, record + 12, 4);
            memcpy(&ram_size, record + 4, 4);
            if(battery || saved_id != rom_id) return 0;
            if(ram_size != 8192 && (nes || (ram_size != 512 && ram_size != 32768)))
                return 0;
            battery = 1;
        } else if(record[2] == 2) {
            u32 owner;
            memcpy(&owner, record + 8, 4);
            if(owner && owner != rom_id) return 0;
        } else {
            at += length;
            continue;
        }
        if(at != dest) memmove(pReadCache + dest, record, length);
        dest += length;
        at += length;
    }
    if(!battery) return 0;
    memset(pReadCache + dest, 0, 0xe000 - dest);
    memset(pReadCache + dest + 4, 0xff, 4);
    return !Emulator_save_error(kind, size, rom_id);
}

static u8 Create_game_save(TCHAR *name, u32 size, unsigned kind, u32 rom_id)
{
    if(kind >= AIR_SATORU) {
        TCHAR legacy[AIR_FILENAME_CAPACITY];
        FILINFO info;
        if(!AirReplaceExtension(legacy, sizeof legacy, name, "esv")) return 4;
        FRESULT result = f_stat(legacy, &info);
        if(result == FR_OK) {
            if(info.fattrib & AM_DIR) return 4;
            int compatible = 0;
            if(Valid_save_size(info.fsize)) {
                u32 bytes;
                if(Read_save_to_cache(legacy, &bytes) || bytes != info.fsize) return 4;
                compatible = Stage_legacy_battery(kind, bytes, rom_id);
            }
            /* An emulator ROM checksum samples only 128 words. Related
               games may match, so always ask the player to confirm. */
            Clear(0,0,240,160,AIR_UI_BG,1);
            DrawHZText12("Earlier emulator save",36,8,8,AIR_UI_ACCENT,1);
            DrawHZText12(legacy,36,8,29,AIR_UI_TEXT,1);
            DrawHZText12(compatible ? "Is this the same game?" :
                        "No matching in-game save to copy.",36,8,52,AIR_UI_TEXT,1);
            DrawHZText12("Old file and states stay in .esv",36,8,71,AIR_UI_MUTED,1);
            if(compatible) DrawHZText12("A  Copy in-game save",36,8,98,AIR_UI_ACCENT,1);
            DrawHZText12("START  New save",36,8,119,AIR_UI_TEXT,1);
            DrawHZText12("B  Cancel",36,8,138,AIR_UI_TEXT,1);
            for(;;) {
                VBlankIntrWait();
                scanKeys();
                u16 keys = keysDown();
                if(keys & KEY_B) return AIR_SAVE_CANCEL;
                if(compatible && (keys & KEY_A)) {
                    Clear(0,0,240,160,AIR_UI_BG,1);
                    ShowbootProgress(gl_make_sav);
                    return Write_save_transaction(name, size, SAVE_IMPORT) ? 0 : 5;
                }
                if(keys & KEY_START) break;
            }
            Clear(0,0,240,160,AIR_UI_BG,1);
        } else if(result != FR_NO_FILE) return 4;
    }
    ShowbootProgress(gl_make_sav);
    return SavefileWrite(name, size) ? 0 : 5;
}

u8 Process_savefile(u32 is_EMU,TCHAR *pfilename,u32 gamefilesize,BYTE saveMODE,u32 rom_id)
{
	u32 res;
	u32 savefilesize=0;	
	TCHAR savfilename[100];
	
	if(!AirSaveReady()) return 4;
    res=f_chdir(SAVER_FOLDER);	
	if(res != FR_OK){
		return 2;
	}
	
	if(!AirReplaceExtension(savfilename, sizeof savfilename, pfilename, AirSaveSuffix(is_EMU)))
		return 4;
    u8 chip = is_EMU ? 0xee : saveMODE;
    u32 minimum = Required_savefilesize(chip);
    u8 error = Load_savefile_sized(savfilename, minimum, &savefilesize, is_EMU, rom_id);
    if(error == AIR_SAVE_ABSENT) {
        savefilesize = Get_savefilesize(chip);
        if(savefilesize) {
            error = Create_game_save(savfilename, savefilesize, is_EMU, rom_id);
            if(error) return error;
            error = Load_savefile_sized(savfilename, minimum, &savefilesize, is_EMU, rom_id);
            if(error) return error == AIR_SAVE_ABSENT ? 4 : error;
        }
    } else if(error) return error;
    if(savefilesize) {
		memset(SAV_info_buffer, 0x00, sizeof(SAV_info_buffer));
		SAV_info_buffer[0] = 0x11;
		SAV_info_buffer[1] = savefilesize >> 9;
		strcpy((char*)&SAV_info_buffer[2], savfilename);
		if(!Commit_save_marker()) return 4;
	}

	if(is_EMU) saveMODE = 0x10;
	
	
	
	FAT_table_buffer[0x1F0/4] = gamefilesize;//size
	FAT_table_buffer[0x1F4/4] = DMA_COPY_MODE;  //rom copy to psram
	FAT_table_buffer[0x1F8/4] = (&EZcardFs)->csize;//0x40;  //secort of cluster
	FAT_table_buffer[0x1FC/4] = (saveMODE<<24) | savefilesize;  //save mode and save file size
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[0],FAT_table_buffer[1]);
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[2],FAT_table_buffer[3]);
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[4],FAT_table_buffer[5]);
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[0x200/4],FAT_table_buffer[0x204/4]);		
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[0x208/4],FAT_table_buffer[0x20C/4]);
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[0x1F0/4],FAT_table_buffer[0x1F4/4]);
	//DEBUG_printf(" %08X %08X ", FAT_table_buffer[0x1F8/4],FAT_table_buffer[0x1FC/4]);					
	//wait_btn();
	return 0;
}
//---------------------------------------------------------------------------------
/* A or B on its own never discards a pending save. Require a separate,
   fresh START press with no other buttons held on the warning screen. */
static int ConfirmDiscard(TCHAR *name)
{
    int english = gl_select_lang == 0xE1E1;
    int warning = 0;
    for (;;) {
        if (warning) {
            FileDialog(name, english ? "Discard latest progress?" : "放弃最新进度?",
                       english ? "START Discard   A Save   B Back" : "START 放弃   A 保存   B 返回");
        } else {
            FileDialog(name, gl_save_sav, english ? "A Save to SD   B Other options"
                                                  : "A 保存到 SD   B 其他选项");
        }
        for (;;) {
            VBlankIntrWait();
            scanKeys();
            u16 pressed = keysDown();
            if (pressed & KEY_A) return 0;
            if (pressed & KEY_B) { warning = !warning; break; }
            if (warning && (pressed & KEY_START) && keysHeld() == KEY_START) return 1;
        }
    }
}

u32 Check_save_flag(void)
{
	u32 savefilesize;
	u32 loopread;
	FRESULT result;

	/* A05: only cleared or erased records mean no pending save. Unknown
	   nonempty tags may be damaged pending records: preserve SRAM and halt. */
	u16 save_tag = Read_sav_info(0);
	if(save_tag == 0 || save_tag == 0xffff) return AirSaveReady();
	if(save_tag != 0x11) return 0;
	savefilesize = (u32)Read_sav_info(1) << 9;
	if(!Valid_save_size(savefilesize)) return 0;

	memset(SAV_info_buffer, 0x00, sizeof SAV_info_buffer);
	for(loopread = 0; loopread < (0x200 - 4) / 2; loopread++)
		SAV_info_buffer[loopread] = Read_sav_info(loopread + 2);
	if(!Valid_save_name((TCHAR *)SAV_info_buffer))
		return 0;

    TCHAR *name = (TCHAR *)SAV_info_buffer;
    if (gl_auto_save_sel || !ConfirmDiscard(name))
    {
        FileDialog(name, gl_save_ing, NULL);
		result = f_mkdir(SAVER_FOLDER);
		if(result != FR_OK && result != FR_EXIST) return 0;
		if(f_chdir(SAVER_FOLDER) != FR_OK) return 0;
		if(!Save_savefile((TCHAR *)SAV_info_buffer, savefilesize)) return 0;
	}

	/* Clear only after a complete backup or a confirmed discard. */
	memset(SAV_info_buffer, 0x00, sizeof SAV_info_buffer);
	return Commit_save_marker();
}
//---------------------------------------------------------------------------------
//---------------------------------------------------------------------------------
//---------------------------------------------------------------------------------
//---------------------------------------------------------------------------------
//---------------------------------------------------------------------------------
// Program entry point
//---------------------------------------------------------------------------------
int main(void) {

	irqInit();
	irqEnable(IRQ_VBLANK);

	REG_IME = 1;

	u32 res;
	u32 game_folder_total=0;
	u32 file_select;
	u32 show_offset;
	u32 updata;
	PAGE_NUM page_num=SD_list;
	u32 shift;
    u32 key_L_used = 0;
    char bookmark_name[AIR_FILENAME_CAPACITY] = {0};
	
	u8 error_num;

	//TCHAR savfilename[100];		
	//BYTE saveMODE;
		
	gl_currentpage = 0x0000 ;//OS mode flash0

	SetMode (MODE_3 | BG2_ENABLE );
		
	SD_Disable();	
	

	//check FW
	Check_FW_update();
    Set_RTC_status(1);	
		
	DrawPic((u16*)gImage_splash, 0, 0, 240, 160, 0, 0, 1);	
	CheckLanguage();	
	CheckSwitch();

	res = f_mount(&EZcardFs, "", 1);
	if( res != FR_OK)
	{
		DrawHZText12(gl_init_error,0,2,20, gl_color_cheat_black,1);
		DrawHZText12(gl_power_off,0,2,33, gl_color_cheat_black,1);
		while(1);
	}
	else
	{
		DrawHZText12(gl_init_ok,0,2,20, gl_color_cheat_black,1);
		DrawHZText12(gl_Loading,0,2,33, gl_color_cheat_black,1);
	}
	VBlankIntrWait();	

	if(!Check_save_flag())
	{
		/* Another game would overwrite the SRAM that still needs backing up. */
		Clear(0, 0, 240, 160, gl_color_cheat_black, 1);
		DrawHZText12(gl_error_3,0,2,20,gl_color_text,1);
		DrawHZText12(gl_power_off,0,2,33,gl_color_text,1);
		while(1) VBlankIntrWait();
	}

    strcpy(currentpath, "/");
    folder_select = 1;
refind_file:
	

	if(page_num== SD_list)
    {
        /* Restore the path's real navigation depth after a tab or bookmark jump. */
        folder_select = 1;
        if(currentpath[1]) {
            for(const char *cp = currentpath; *cp; ++cp)
                if(*cp == '/' && folder_select + 1 < sizeof p_folder_select_file_select) ++folder_select;
        }
        res = ReadSDDirectory(currentpath);
        if (res != FR_OK) Show_error_num(0);
		
		game_folder_total = folder_total + game_total_SD;
		
		Sort_folder(folder_total);//folder
		Sort_file(game_total_SD);//file 
  }
  else if(page_num== NOR_list)
  {
  	
 	 	DrawListBackdrop(NOR_list);
  	DrawHZText12(gl_Loading,0,(240-strlen(gl_Loading)*6)/2,74, gl_color_text,1);
		DrawHZText12(gl_NOR_FAT_use2,0,(240-strlen(gl_NOR_FAT_use2)*6)/2,92, gl_color_text,1);
		Check_NOR_flash();

		//wait_btn();	
  }
  
  if(page_num == SD_list && folder_select && folder_select < sizeof p_folder_select_file_select){
		file_select = p_folder_select_file_select[folder_select];
		show_offset = p_folder_select_show_offset[folder_select];
  }
  else{	
		file_select = 0;
		show_offset = 0;
	}
	/* A directory may have shrunk since its selection was remembered. */
	{
		u32 visible_total = page_num == NOR_list ? game_total_NOR : game_folder_total;
		if (show_offset >= visible_total || file_select >= visible_total - show_offset) {
			show_offset = 0;
			file_select = 0;
		}
	}
    if(bookmark_name[0]) {
        u32 i = 0;
        while(i < game_total_SD && !AirFatNameEqual(pFilename_buffer[i].filename, bookmark_name)) ++i;
        bookmark_name[0] = 0;
        if(i < game_total_SD) {
            u32 selected = folder_total + i;
            show_offset = selected > 9 ? selected - 9 : 0;
            file_select = selected - show_offset;
        } else {
            AirToolsMessage("Game unavailable in this folder");
        }
    }
	
	u32 haveThumbnail;
	u32 is_GBA_old=0;
	u32 is_GBA;
	

//NOR_list:
//SD_list:
re_showfile:
    shift = 0;
    updata = 1;
    setRepeat(5,1);

		while(1)//2
		{
			VBlankIntrWait();
			VBlankIntrWait();			
			shift++;
			
			haveThumbnail = 0;
			is_GBA = 0;
			
			if(updata && gl_show_Thumbnail && page_num == SD_list)
			{
		  	//TCHAR picpath[30];
	
				TCHAR *pfilename_pic = SelectedThumbnailFilename(page_num, show_offset + file_select);
				if(pfilename_pic && AirHasExtension(pfilename_pic, "gba"))
				{
					is_GBA = 1;		
					haveThumbnail = Load_Thumbnail(pfilename_pic);	
				}
                /* Layout shrinks or expands with thumbnail visibility. */
                if(is_GBA_old != is_GBA) updata = 1;
				is_GBA_old = is_GBA;
			}
	    if(updata==1){//reshow all
	    	if(page_num==SD_list)
	    	{
                DrawListBackdrop(SD_list);
	    		Show_ICON_filename_SD(show_offset,file_select,gl_show_Thumbnail&&is_GBA);
	    		Show_game_num(file_select+show_offset+1,page_num);   		
	    	}
	    	else if(page_num==SET_win)//set windows
	    	{
					DrawPic((u16*)gImage_SET, 0, 0, 240, 160, 0, 0, 1);
					res =Setting_window();
					if(res==0){//return keysdown KEY_L
						//DrawPic((u16*)gImage_NOR, 0, 0, 240, 160, 0, 0, 1);
						//page_num = NOR_list;//NOR
						page_num = SD_list;
					}
					else{//return keysdown KEY_R
						page_num = HELP;//HELP
					}
					goto re_showfile;
	    	}
	    	else if(page_num==HELP)//HELP windows
	    	{
					DrawPic((u16*)gImage_HELP, 0, 0, 240, 160, 0, 0, 1);
					Show_help_window();
					//return L key
					page_num = SET_win;//
					goto re_showfile;
	    	}
	    	else
	    	{    		
	      	DrawListBackdrop(NOR_list);
					Show_ICON_filename_NOR(show_offset,file_select);	
					//		
					Show_free_space();    		
	    	}
	    	//
	  	}
	  	else if(updata >1){
	    	if(page_num==NOR_list)
	    	{
					Refresh_filename_NOR(show_offset,file_select,updata);
					//ClearWithBG(gImage_NOR,185, 0, 30, 18, 1);
	    	}
	    	else
	    	{
	    		Refresh_filename(show_offset,file_select,updata,gl_show_Thumbnail&&is_GBA);
	    		ClearWithBG((u16*)gImage_SD,185, 0, 30, 18, 1);
	    		Show_game_num(file_select+show_offset+1,page_num );
	    	}
	    	//
	  	}
	  	
	  	if( updata && gl_show_Thumbnail && is_GBA && (page_num==SD_list) )
			{
	  		if(haveThumbnail){				
	  			DrawPic((u16*)(pReadCache+0x10036), 120, 80, 120, 80, 0, 0, 1);//show game pic				
				}
				else{
					DrawPic((u16*)(gImage_NOTFOUND), 120, 80, 120, 80, 0, 0, 1);//show game pic	
				}
			}
			
            if (updata && page_num == SD_list && folder_select < sizeof p_folder_select_file_select) {
                p_folder_select_show_offset[folder_select] = show_offset;
                p_folder_select_file_select[folder_select] = file_select;
            }
            Filename_loop(shift, show_offset, file_select, gl_show_Thumbnail && is_GBA_old, page_num);
            if (updata != 1) ShowTime(page_num, 1);
	    updata=0;
			scanKeys();
			u16 keysdown  = keysDown();
			u16 keys_released = keysUp();
			u16 keysrepeat = keysDownRepeat();
            if(keysdown & KEY_L) key_L_used = 0;

			u32 list_game_total;
			if(page_num==NOR_list)
			{
				list_game_total = game_total_NOR;
			}
			else
			{
				list_game_total = game_folder_total;
			}

			if (keysrepeat  & KEY_DOWN) {
				if (file_select + show_offset+1 < (list_game_total )) {
	        if ( file_select > 8 ){
	          if ( file_select == 9 ) {
	            show_offset++;
	            updata=1;
	          }
	        }else{
	          file_select++;
	          updata=2;
	        }
					shift = 0;
				}
			}
			else if(keysrepeat & KEY_UP)
			{
				if (file_select ) {
					file_select--;
					updata=3;
				}else{
					if (show_offset){
						show_offset--;
						updata=1;
					}
				}
				shift = 0;
			}
			else if(keysrepeat & KEY_LEFT)
			{
		    if ( show_offset )
		    {
		      if ( show_offset > 9 )
		        show_offset -= 10;
		      else
		        show_offset = 0;

		      updata=1;
		    }
		    else{
		    	if(file_select){
		    		file_select=0;
		    		updata=1;
		   	 	}
		    }
		    shift = 0;
			}
			else if(keysrepeat & KEY_RIGHT)
			{
	      if ( show_offset + 10 < list_game_total )
	      {
	        if ( show_offset + 20 <= list_game_total )
	          show_offset += 10;
	        else
	          show_offset = list_game_total - 10;

					updata=1;
	      }
	      shift = 0;
			}
			else if(keys_released & KEY_L)
			{
                if(key_L_used) { key_L_used = 0; continue; }
				if(page_num==NOR_list){continue;}
				page_num --;
				
				shift = 0;
				goto refind_file;						
				
				
			}
            else if(keys_released & KEY_R)
            {
                page_num++;
                /* Settings/help do not change the SD snapshot. Retain its
                   cursor and directory depth while visiting these tabs. */
                if (page_num == SET_win) goto re_showfile;
                goto refind_file;
            }
			else if(keysdown & KEY_B)//return
			{
				if(page_num == SD_list)
				{
	   			//res = f_getcwd(currentpath, sizeof currentpath / sizeof *currentpath);
	   			if(strcmp(currentpath,"/") != 0) {
                        memcpy(currentpath_temp, currentpath, sizeof currentpath);
                        TCHAR *p = strrchr(currentpath_temp, '/');
                        if(!p) { Show_error_num(0); goto re_showfile; }
                        if(p == currentpath_temp) p[1] = 0;
                        else *p = 0;
                        if(f_chdir(currentpath_temp) != FR_OK) {
                            Show_error_num(0);
                            goto re_showfile;
                        }
                        memcpy(currentpath, currentpath_temp, sizeof currentpath);
                        if(folder_select < sizeof p_folder_select_file_select) {
                            p_folder_select_show_offset[folder_select] = 0;
                            p_folder_select_file_select[folder_select] = 0;
                        }
                        if(folder_select){
							folder_select--;
						}												
				    goto refind_file;
			    }
		  	}
			}
			else if(keysdown & KEY_SELECT)
			{
				if(page_num==SD_list){		
					shift = 0;
					if (Update_setting(address_show_Thumbnail, !gl_show_Thumbnail))
						gl_show_Thumbnail = !gl_show_Thumbnail;
					else Show_error_num(0x16);
					updata=1;
				}

			}	
			else if(keysdown & KEY_A)
			{
                if(keysHeld() & KEY_L) key_L_used = 1;
				if(page_num==SD_list){
					//res = f_getcwd(currentpath, sizeof currentpath / sizeof *currentpath);		
		      if( show_offset+file_select <  folder_total)
		      {	   				
						if (folder_select + 1 >= sizeof p_folder_select_file_select ||
						    !AirJoinPath(currentpath_temp, sizeof currentpath_temp, currentpath,
						                 pFolder[show_offset + file_select].filename)) {
							Show_error_num(0);
							goto re_showfile;
						}
						res=f_chdir(currentpath_temp);
						if(res != FR_OK){
							error_num = 0;
							Show_error_num(error_num);
							goto re_showfile;
						}	
											
						memcpy(currentpath, currentpath_temp, sizeof currentpath);

						folder_select++;

			      goto refind_file;
			    }
		      else{   //SD_list file
		      	res = SD_list_MENU(show_offset,file_select);
						if(res){
							if(res==2){
								page_num = NOR_list;
							}
							goto refind_file ;
						}
						else{
							goto re_showfile;
						} 
						//break;
					}
				}
				else{   //NOR gba file
					if(game_total_NOR){
						res = NOR_list_MENU(show_offset,file_select);
						if(res){
							goto refind_file ;
						}
						else{
							goto re_showfile;
						} 
						//break;
					}
				} 
					
			}		
            else if(keysdown & (KEY_START)) {
                if(keysHeld() & KEY_L) {
                    key_L_used = 1;
                    if(page_num == SD_list && show_offset + file_select >= folder_total) {
                        SD_list_L_START(show_offset, file_select, folder_total);
                        goto refind_file;
                    }
                } else {
                    int found = AirToolsOpen(page_num == NOR_list, show_offset + file_select,
                                             currentpath_temp, bookmark_name);
                    if(found == AIR_TOOLS_BOOKMARK) {
                        if(f_chdir(currentpath_temp) != FR_OK) {
                            bookmark_name[0] = 0;
                            AirToolsMessage("Favorite folder unavailable");
                        } else {
                            if(strcmp(currentpath, currentpath_temp)) {
                                strcpy(currentpath, currentpath_temp);
                                memset(p_folder_select_show_offset, 0, sizeof p_folder_select_show_offset);
                                memset(p_folder_select_file_select, 0, sizeof p_folder_select_file_select);
                                folder_select = 1;
                            }
                            goto refind_file;
                        }
                    }
                    if(page_num == NOR_list && (show_offset >= game_total_NOR ||
                       file_select >= game_total_NOR - show_offset)) {
                        file_select = 0;
                        show_offset = 0;
                    }
                    if(found >= 0 && (u32)found < list_game_total) {
                        show_offset = found > 9 ? (u32)found - 9 : 0;
                        file_select = (u32)found - show_offset;
                    }
                    if(page_num == SD_list && f_chdir(currentpath) != FR_OK) goto refind_file;
                    goto re_showfile;
                }
            }

		}	// event loop
}
//---------------------------------------------------------------
void Boot_NOR_game(u32 show_offset,	u32 file_select,u32 key_L)
{
	//TCHAR savfilename[100];	
	TCHAR *pfilename;
	u32 gamefilesize=0;
	BYTE SAVEMODE; 
	BYTE error_num;
	u32 res;
	u8 is_EMU;
    if(show_offset >= game_total_NOR || file_select >= game_total_NOR - show_offset ||
       game_total_NOR > MAX_NOR) return;
    FM_NOR_FS *record = &pNorFS[show_offset + file_select];
    u32 address = (u32)record->rompage << 17;
    if(record->rompage < (First_game_address >> 17) || record->rompage >= (NOR_end_address >> 17) ||
       record->filesize < 0x20000 || (record->filesize & 0x1ffff) ||
       record->filesize > NOR_end_address - address || !record->filename[0] ||
       !memchr(record->filename, 0, sizeof record->filename)) { Show_error_num(1); return; }
    if(!AirAllowNorSave(show_offset + file_select)) return;
	Clear(0, 0, 240, 160, gl_color_cheat_black, 1);
	DrawHZText12(gl_Loading,0,(240-strlen(gl_Loading)*6)/2,74, gl_color_text,1);

	init_FAT_table();		
	
	res = f_mkdir(SAVER_FOLDER);//"/SAVER"
	if((res != FR_OK) && (res != FR_EXIST)){
		error_num = 2;
		Show_error_num(error_num);
		return;
	}
		
	//boot nor game 
	pfilename = pNorFS[show_offset+file_select].filename;
	gamefilesize = pNorFS[show_offset+file_select].filesize;
	SAVEMODE = pNorFS[show_offset+file_select].savemode;	
	is_EMU = pNorFS[show_offset+file_select].reserved1;
	
	ShowbootProgress(gl_check_sav);				
	//memcpy(savfilename,pfilename,100);
	u32 rom_id = record->is_64MBrom | ((u32)record->reserved2 << 16);
    error_num = Process_savefile(is_EMU,pfilename,gamefilesize,SAVEMODE,rom_id);
    if(error_num == AIR_SAVE_CANCEL) return;
	if(error_num != 0){
		Show_error_num(error_num);
		return;
	}
	
    /* Keep an optional SD preference failure out of the prepared save handoff. */
    AirRecentRecord(show_offset + file_select);
	FAT_table_buffer[0x1F4/4] = SET_PARAMETER_MODE;
	Send_FATbuffer(FAT_table_buffer);
	//DEBUG_printf("rompage=%x ,L %x",pNorFS[show_offset+file_select].rompage,key_L);
	//wait_btn();
	SetRompageWithHardReset(pNorFS[show_offset+file_select].rompage,key_L);
	while(1);	
}
//---------------------------------------------------------------
u8 FRAM_save_op(u8 OP, u32 index)
{
	FRESULT res;
    FSIZE_t existing_size = 0;
	TCHAR savfilename[100];
	if ((OP != OP_LOAD && OP != OP_SAVE) || index >= game_total_NOR || game_total_NOR > MAX_NOR ||
        !AirSaveReady()) return 4;
    /* Mode B maps the first physical game even if the sorted index changed. */
    if (pNorFS[index].rompage != (First_game_address >> 17) ||
        pNorFS[index].filesize < 0x20000 || (pNorFS[index].filesize & 0x1ffff) ||
        pNorFS[index].filesize > NOR_end_address - First_game_address ||
        !pNorFS[index].filename[0] ||
        !memchr(pNorFS[index].filename, 0, sizeof pNorFS[index].filename)) return 4;
    unsigned kind = pNorFS[index].reserved1;
    u32 rom_id = pNorFS[index].is_64MBrom | ((u32)pNorFS[index].reserved2 << 16);
    TCHAR *pfilename = pNorFS[index].filename;
	BYTE SAVEMODE = pNorFS[index].savemode;

	res = f_mkdir(SAVER_FOLDER);
	if(res != FR_OK && res != FR_EXIST) return 2;
	if(f_chdir(SAVER_FOLDER) != FR_OK) return 2;
	if(!AirReplaceExtension(savfilename, sizeof savfilename, pfilename,
                            AirSaveSuffix(kind))) return 4;

    const char *message;
    if (OP == OP_LOAD) {
        u8 error = Load_savefile_sized(savfilename,
                        Required_savefilesize(kind ? 0xee : SAVEMODE), NULL, kind, rom_id);
        if (error && error != AIR_SAVE_ABSENT) return error;
        message = error ? gl_file_noexist : gl_save_loaded;
    } else {
        if(!Recover_savefile(savfilename)) return 3;
        res = f_open(&gfile, savfilename, FA_READ);
        if(res == FR_OK) {
            existing_size = f_size(&gfile);
            if(f_close(&gfile) != FR_OK) {
                Save_io_fault = 1;
                return 3;
            }
        } else if(res != FR_NO_FILE) return 3;
        if (res == FR_OK) {
            FileDialog(savfilename, gl_file_exist, gl_menu_btn);
            for (;;) {
                VBlankIntrWait();
                scanKeys();
                u16 pressed = keysDown();
                if (pressed & KEY_B) return 0;
                if (pressed & KEY_A) break;
            }
        }
		/* Match normal boot: retain a valid larger/imported save, and use
           a known chip's minimum instead of truncating it during manual save. */
        u32 savesize = Get_savefilesize(kind ? 0xee : SAVEMODE);
        if(res == FR_OK && Valid_save_size(existing_size)) {
            u32 minimum = Required_savefilesize(kind ? 0xee : SAVEMODE);
            savesize = existing_size > minimum ? (u32)existing_size : minimum;
        }
        if(!Read_save_sram(savesize)) return 3;
        if(kind == AIR_SATORU || kind == AIR_POCKETNES || kind == AIR_SATORU_RAW) {
            u8 error = Emulator_save_error(kind, savesize, rom_id);
            if(error) return error;
        }
        if(!Write_save_transaction(savfilename, savesize, SAVE_FROM_CACHE)) return 3;
        message = gl_save_saved;
    }
    FileDialog(savfilename, message, "[B]");
    wait_btn();
	return 0;
}
//---------------------------------------------------------------
u8 NOR_list_MENU(u32 show_offset,	u32 file_select)
{
	//u32 res;
	u32 MENU_max;
	u32 MENU_line=0;
	u32 re_menu=1;
	u16 keysdown;

	//TCHAR *pfilename;

	u8 error_num;

			
	//pfilename = pNorFS[show_offset+file_select].filename;
	if(show_offset >= game_total_NOR || file_select >= game_total_NOR - show_offset ||
       game_total_NOR > MAX_NOR) return 0;
    u32 index = show_offset + file_select;
    int mode_b_game = pNorFS[index].rompage == (First_game_address >> 17);
    if(mode_b_game){
		MENU_max = 4;	//first game	
	}
	else{
		MENU_max = 2;		
	}
	DrawPic((u16*)gImage_MENU, 56, 25, 128, 110, 0, 0, 1);//show menu pic		
	Show_MENU_btn();			
	while(1)//3
	{
		if(re_menu)
		{				
			Show_MENU(MENU_line,NOR_list, 0,0,pNorFS[index].reserved1,mode_b_game);								
		}
		VBlankIntrWait();
		
    re_menu=0;
		scanKeys();
		keysdown  = keysDown();
        if (keysdown & KEY_B) return 0;

		if (keysdown & KEY_DOWN) {
			if (MENU_line < MENU_max) {
       	MENU_line++;
        re_menu=1;
			}
			else if(MENU_line == MENU_max){
        MENU_line=0;
        re_menu=1;	
			}
		}
		else if(keysdown & KEY_UP)
		{
			if (MENU_line ) {
				MENU_line--;
				re_menu=1;
			}
			else if(MENU_line == 0){
				MENU_line=MENU_max;
				re_menu=1;
			}
		}
		else if(keysdown & KEY_A)
		{
    	if(MENU_line==0){//boot to NOR.page
				Boot_NOR_game(show_offset,file_select,(keysHeld() & KEY_L) != 0);
                return 0; /* Redraw the NOR list on cancel or error. */
			}
			else if(MENU_line==1){
                if (AirNorNeedsRecovery()) { Show_error_num(8); return 0; }
				if(game_total_NOR > MAX_NOR || show_offset+file_select >= game_total_NOR)
					return 0;
                FM_NOR_FS *record = &pNorFS[show_offset + file_select];
                u32 delete_address = (u32)record->rompage << 17;
                if(record->rompage < (First_game_address >> 17) ||
                   record->rompage >= (NOR_end_address >> 17) ||
                   record->filesize < 0x20000 || (record->filesize & 0x1ffff) ||
                   record->filesize > NOR_end_address - delete_address || !record->filename[0] ||
                   !memchr(record->filename, 0, sizeof record->filename)) {
                    Show_error_num(1);
                    return 0;
                }
                if (!ConfirmDelete(record->filename, index + 1)) return 0;
                u32 page = record->rompage - (First_game_address >> 17);
                u32 pages = record->filesize >> 17;
                if (Read_S98NOR_ID() != NOR_ID) { Show_error_num(1); return 0; }
                if (!AirEraseGameBlock(delete_address)) { Show_error_num(7); return 2; }
                memset(NOR_FAT_buffer + page, 0, pages);
                --game_total_NOR;
                memmove(record, record + 1, (game_total_NOR - index) * sizeof *record);
                memset(&pNorFS[game_total_NOR], 0, sizeof *record);
                if (!AirStoreNorRemoval()) { Show_error_num(8); return 2; }
                (void)AirCollectionsForgetPage(delete_address >> 17);
				return 1;	
			}
			else if(MENU_line==2){ //
                return FormatNor();
			}
			else if(MENU_line==3){ //load save data to FARM
				
				if(!AirAllowNorSave(index)) return 0;
                error_num = FRAM_save_op(OP_LOAD, index);
				if(error_num != 0){
					Show_error_num(error_num);
				}				
				return 0;
			}
			else{//save FRAM data
				if(!AirAllowNorSave(index)) return 0;
                error_num = FRAM_save_op(OP_SAVE, index);
				if(error_num != 0){
					Show_error_num(error_num);
				}				
				return 0;			
			}
		}
		/*else if(keysdown & (KEY_START) ) 
		{
			Screenshot();	
		}*/
		ShowTime(NOR_list,1);
	}	//3
	
	return 0;
}
//---------------------------------------------------------------
void Show_NOR_FULL(void)
{
    AirNorSpace space;
    char line[48];
    AirReadNorSpace(&space, NULL);
    Clear(0, 112, 240, 48, AIR_UI_BG, 1);
    DrawHZText12(space.slots ? "No contiguous space" : "All game index slots used",
                 0, 4, 114, AIR_UI_ACCENT, 1);
    snprintf(line, sizeof line, "Need %lu KiB   Largest %lu KiB",
             (unsigned long)(AirLastNorRequestedSize() >> 10), (unsigned long)space.largest_gap * 128);
    DrawHZText12(line, 0, 4, 129, AIR_UI_TEXT, 1);
    DrawHZText12("B Back", 0, 4, 144, AIR_UI_MUTED, 1);
    wait_btn();
}
//---------------------------------------------------------------
static void RestoreSDBackdrop(u32 offset, u32 row)
{
    /* The full-screen editors own the scratch area used by thumbnails.
       Redraw the list without rereading a thumbnail over staged cheats. */
    DrawListBackdrop(SD_list);
    Show_ICON_filename_SD(offset, row, 0);
    Show_game_num(offset + row + 1, SD_list);
}

u8 SD_list_MENU(u32 show_offset, u32 file_select)
{
    /* A03: a fresh game menu must not inherit another game's selections. */
    gl_cheat_count = 0;
	u32 res;
	u8 Save_num=0;//save tpye: auto
	u8 old_Save_num=0;
    AirProfile profile = {0, AIR_PROFILE_LEGACY, 0, 0};
    const u16 default_reset = gl_reset_on, default_cheats = gl_cheat_on;
    int configuring_addon = 0;
    u16 reset = 0, cheats = 0;		
	u32 havecht;	
	u32 MENU_line=0;
	u32 re_menu=1;
	u32 MENU_max;			
	u32 is_EMU;
	//u32 continue_MENU = 0;
	u16 keysdown;


	//u32 page_mode;
	//TCHAR savfilename[100];	
	TCHAR *pfilename;
	BYTE SAVEMODE;
	
	//press A, show boot MENU;	
    if(show_offset > folder_total + game_total_SD || file_select > folder_total + game_total_SD - show_offset ||
       !AirIsFileSelection(show_offset + file_select, folder_total, game_total_SD))
        return 0;
    pfilename = pFilename_buffer[show_offset + file_select - folder_total].filename;
	is_EMU=Check_file_type(pfilename);
	if(is_EMU == 0xff) //can not boot
	{
		return 0;
	}							
	else if(is_EMU)
	{
		havecht = 0;
		Save_num = 0xF;
		MENU_max = 0;
	}
	else{ //gba file
read_preferences:
        if (f_chdir(currentpath) != FR_OK) { Show_error_num(0); return 0; }
        if (!AirReadProfile(currentpath, pfilename, &profile)) { Show_error_num(2); return 0; }
        havecht = Check_cheat_file(pfilename);
        old_Save_num = profile.save == AIR_PROFILE_LEGACY ? Check_mde_file(pfilename) : profile.save;
        if (old_Save_num > 5) { Show_error_num(2); return 0; }
        Save_num = old_Save_num;
        reset = AirProfileFlag(profile.reset, default_reset);
        cheats = AirProfileFlag(profile.cheats, default_cheats);
        MENU_line = configuring_addon || (profile.addon && (reset || cheats));
        configuring_addon = 0;
        MENU_max = 2 + (cheats && havecht);
        re_menu = 1;
	}
		
re_show_menu:
	DrawPic((u16*)gImage_MENU, 56, 25, 128, 110, 0, 0, 1);//show menu pic		
	Show_MENU_btn();			
	while(1)//3
	{
		if(re_menu)
		{				
			Show_MENU(MENU_line,SD_list, (cheats && havecht),Save_num,is_EMU,(show_offset+file_select==0));								
		}
		VBlankIntrWait();
		
    re_menu=0;
		scanKeys();
		keysdown  = keysDown();
        if (keysdown & KEY_B) {
            gl_cheat_count = 0;
            f_chdir(currentpath);
            return 0;
        }

		if ((keysdown & KEY_SELECT) || ((keysdown & KEY_A) && MENU_line == 1 && !(reset || cheats))) {
            configuring_addon = !(keysdown & KEY_SELECT);
            int changed = AirEditProfile(currentpath, pfilename);
            RestoreSDBackdrop(show_offset, file_select);
            if (changed && !is_EMU) {
                gl_cheat_count = 0;
                goto read_preferences;
            }
            configuring_addon = 0;
            re_menu = 1;
            goto re_show_menu;
        }
        else if (keysdown & KEY_DOWN) {
			if (MENU_line < MENU_max) {
       	MENU_line++;
        re_menu=1;
			}
			else if(MENU_line == MENU_max){
        MENU_line=0;
        re_menu=1;	
			}
		}
		else if(keysdown & KEY_UP)
		{
			if (MENU_line ) {
				MENU_line--;
				re_menu=1;
			}
			else if(MENU_line == 0){
				MENU_line=MENU_max;
				re_menu=1;
			}
		}
		else if(keysdown & KEY_LEFT)
		{
			if(MENU_line==2){//save type
				if(Save_num){
					Save_num--;
					re_menu=1;
				}
			}
		}
		else if(keysdown & KEY_RIGHT)
		{
			if(MENU_line==2){//save type
				if(Save_num<5){
					Save_num++;	
					re_menu=1;
				}
			}
		}	
		else if(keysdown & KEY_A)
		{
			if(MENU_line==3){
				//open cht file
				Open_cht_file(pfilename,havecht);
                RestoreSDBackdrop(show_offset, file_select);	
				re_menu=1;
				MENU_line=1;
				goto re_show_menu;	
			}
			else if(MENU_line==2){//save type
				// do nothing
			}
			else{ //MENU_line==0   load to NOR
				break;
			}
			
		}
		ShowTime(SD_list,1);
	}	//3

	Clear(0, 0, 240, 160, gl_color_cheat_black, 1);
	DrawHZText12(gl_Loading,0,(240-strlen(gl_Loading)*6)/2,74, gl_color_text,1);

    init_FAT_table();
    if (f_chdir(currentpath) != FR_OK) { Show_error_num(1); return 0; }
    if (is_EMU) {
        /* LoadEMU2NOR opens the game once, checks the header and checks
           ownership against the same NOR scan used to find free space. */
        SAVEMODE = Get_saveMODE(0x0f, 0);
        FAT_table_buffer[0x1F4/4] = SET_PARAMETER_MODE;
        Send_FATbuffer(FAT_table_buffer);
        AirEmuProfile video;
        if (!AirReadEmuProfile(currentpath, pfilename, &video)) { Show_error_num(2); return 0; }
        res = LoadEMU2NOR(pfilename, gl_norOffset, is_EMU, &video);
        if (res == AIR_EMU_INVALID || res == AIR_EMU_UNSUPPORTED) {
            Show_error_num(res == AIR_EMU_INVALID ? 9 : 10);
            return 0;
        }
    } else {
        UINT ret;
        if (f_open(&gfile, pfilename, FA_READ) != FR_OK) { Show_error_num(1); return 0; }
        FSIZE_t disk_size = f_size(&gfile);
        res = f_lseek(&gfile, 0xac);
        if (res == FR_OK) res = f_read(&gfile, GAMECODE, sizeof GAMECODE, &ret);
        FRESULT close_result = f_close(&gfile);
        if (res != FR_OK || ret != sizeof GAMECODE || close_result != FR_OK ||
            disk_size > NOR_end_address - First_game_address || disk_size < 0xc0) {
            Show_error_num(1);
            return 0;
        }
        u32 gamefilesize = (u32)disk_size;
        SAVEMODE = Get_saveMODE(Save_num, gamefilesize);
        if (Save_num != old_Save_num) {
            profile.save = Save_num;
            if (!AirWriteProfile(currentpath, pfilename, &profile)) { Show_error_num(2); return 0; }
        }
        /* Do not install an IRQ hook when nothing will run inside it. */
        unsigned addon = MENU_line == 1 && (reset || (cheats && gl_cheat_count));
        if (addon) {
            u32 tail_offset = (gamefilesize - 1) & 0xfffe0000;
            UINT tail_size = gamefilesize - tail_offset;
            if (f_open(&gfile, pfilename, FA_READ) != FR_OK) { Show_error_num(1); return 0; }
            memset(pReadCache, 0xff, MAX_pReadCache_size);
            res = f_lseek(&gfile, tail_offset);
            if (res == FR_OK) res = f_read(&gfile, pReadCache, tail_size, &ret);
            close_result = f_close(&gfile);
            if (res != FR_OK || close_result != FR_OK || ret != tail_size) { Show_error_num(1); return 0; }
            SetTrimSize(pReadCache, gamefilesize, MAX_pReadCache_size, 1, SAVEMODE);
        }
        /* The existing addon builder consumes these flags synchronously. No
           per-game setting escapes this call, including failed programming. */
        gl_reset_on = reset;
        gl_cheat_on = cheats;
        res = Loadfile2NOR(pfilename, gl_norOffset, addon, SAVEMODE);
        gl_reset_on = default_reset;
        gl_cheat_on = default_cheats;
    }
    if (res == AIR_INSTALL_CANCELED) return 0;
    if (res == 0) {
        /* Only the physical first image supplies Mode B's boot save type.
           For an emulator, Get_saveMODE(0x0f) yields hardware SRAM mode
           0x10. The NOR metadata's 0xee is the SD save-size marker. */
        if (game_total_NOR < MAX_NOR &&
            pNorFS[game_total_NOR].rompage == (First_game_address >> 17) &&
            !Update_setting(address_saveMODE, SAVEMODE))
            Show_error_num(0x15); /* Game is installed. Warn, then rescan NOR. */
        return 2;
    }
    if (res == 13) Show_error_num(13);
    else if (res == 2) Show_NOR_FULL();
    else Show_error_num(res == 4 ? 7 : res == 5 ? 8 : 1);
    return 0;
}
