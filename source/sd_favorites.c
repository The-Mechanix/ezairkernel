/* Path bookmarks for SD games. Normal installation always goes through the
   browser and freshly scans the selected directory. Each slot is independent. */
#include <gba_base.h>
#include <gba_input.h>
#include <gba_systemcalls.h>
#include <stdio.h>
#include <string.h>
#include "ezkernel.h"
#include "Ezcard_OP.h"
#include "air_theme.h"
#include "air_tools.h"
#include "air_profile.h"
#include "draw.h"
#include "file_utils.h"
#include "sd_favorites.h"

#define SD_FAVORITES 24
#define FAVORITE_DIR "/AIRFAV"
typedef struct {
    char directory[MAX_path_len];
    char name[AIR_FILENAME_CAPACITY];
    u32 checksum;
} SdFavorite;

typedef struct __attribute__((may_alias)) {
    SdFavorite entries[SD_FAVORITES];
    u8 slots[SD_FAVORITES];
    unsigned count;
    unsigned free_slot;
} SdFavorites;

extern u32 Check_file_type(TCHAR *name);

/* Outside the scratch ranges used by drawing. No allocation survives a page. */
static SdFavorites *const favorites = (SdFavorites *)(pReadCache + 0x4000);

static void slot_path(char *path, unsigned slot)
{
    sprintf(path, FAVORITE_DIR "/%02u.FAV", slot);
}

static int write_close_failed;

static int remove_slot(unsigned slot)
{
    char path[24], stage[28];
    slot_path(path, slot);
    snprintf(stage, sizeof stage, "%s.tmp", path);
    /* A power cut during the initial rename may have left two entries
       for one cluster. Drop that alias before freeing the cluster. */
    int removed;
    return !write_close_failed && f_air_drop_alias(path, stage, &removed) == FR_OK &&
        f_unlink(path) == FR_OK;
}

static int read_list(void)
{
    FIL file;
    char path[24];
    if (write_close_failed) return 0;
    favorites->count = 0;
    favorites->free_slot = SD_FAVORITES;
    for (unsigned slot = 0; slot < SD_FAVORITES; ++slot) {
        slot_path(path, slot);
        FRESULT result = f_open(&file, path, FA_READ);
        if (result == FR_NO_FILE || result == FR_NO_PATH) {
            if (favorites->free_slot == SD_FAVORITES) favorites->free_slot = slot;
            if (result == FR_NO_PATH) break;
            continue;
        }
        if (result != FR_OK) return 0;
        SdFavorite *entry = &favorites->entries[favorites->count];
        UINT count = 0;
        int valid = f_size(&file) == sizeof *entry;
        if (valid) result = f_read(&file, entry, sizeof *entry, &count);
        if (f_close(&file) != FR_OK || result != FR_OK || (valid && count != sizeof *entry))
            return 0;
        /* Keep occupied/damaged slots available to remove in the picker. */
        if (!valid || entry->checksum != crc32((u8 *)entry, offsetof(SdFavorite, checksum)) ||
            !AirValidGamePath(entry->directory, entry->name) || Check_file_type(entry->name) == 0xff)
            entry->name[0] = 0;
        favorites->slots[favorites->count++] = slot;
    }
    return 1;
}

int AirSdFavoriteToggle(const char *directory, const char *name)
{
    char path[24];
    if (!AirValidGamePath(directory, name) || Check_file_type((char *)name) == 0xff || !read_list()) return -1;
    for (unsigned i = 0; i < favorites->count; ++i) {
        SdFavorite *entry = &favorites->entries[i];
        if (entry->name[0] && AirFatNameEqual(entry->name, name) && AirFatNameEqual(entry->directory, directory)) {
            return remove_slot(favorites->slots[i]) ? 0 : -1;
        }
    }
    if (favorites->free_slot == SD_FAVORITES) return -2;
    FRESULT result = f_mkdir(FAVORITE_DIR);
    if (result != FR_OK && result != FR_EXIST) return -1;
    SdFavorite *entry = &favorites->entries[0];
    memset(entry, 0, sizeof *entry);
    strcpy(entry->name, name);
    strcpy(entry->directory, directory);
    entry->checksum = crc32((u8 *)entry, offsetof(SdFavorite, checksum));
    slot_path(path, favorites->free_slot);
    /* A failed first write must not consume a bookmark slot. Publish
       only after checking the bytes that actually came back from SD. */
    char stage[28];
    snprintf(stage, sizeof stage, "%s.tmp", path);
    FIL file;
    if (f_open(&file, stage, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return -1;
    UINT count = 0;
    result = f_write(&file, entry, sizeof *entry, &count);
    if (f_close(&file) != FR_OK) { write_close_failed = 1; return -1; }
    if (result != FR_OK || count != sizeof *entry ||
        f_open(&file, stage, FA_READ) != FR_OK) return -1;
    SdFavorite *check = &favorites->entries[1];
    int ok = f_size(&file) == sizeof *check &&
        f_read(&file, check, sizeof *check, &count) == FR_OK && count == sizeof *check &&
        memcmp(check, entry, sizeof *check) == 0;
    if (f_close(&file) != FR_OK || !ok) return -1;
    return f_rename(stage, path) == FR_OK ? 1 : -1;
}

static void draw_favorites(unsigned selected, int confirm_remove)
{
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    DrawHZText12("SD FAVORITES", 0, 6, 3, AIR_UI_ACCENT, 1);
    unsigned start = selected > 5 ? selected - 5 : 0;
    for (unsigned i = start; i < favorites->count && i < start + 6; ++i) {
        int y = 22 + (i - start) * 15;
        if (i == selected) Clear(2, y, 236, 14, AIR_UI_FOCUS, 1);
        char *name = favorites->entries[i].name;
        DrawHZText12(*name ? name : "[Unreadable bookmark]", 37, 7, y, AIR_UI_TEXT, 1);
    }
    SdFavorite *entry = &favorites->entries[selected];
    if (entry->name[0]) DrawHZText12(entry->directory, 37, 6, 118, AIR_UI_MUTED, 1);
    DrawHZText12(confirm_remove ? "A Remove bookmark   B Cancel" : "A Locate  SELECT Remove  B Back",
                 0, 6, 143, AIR_UI_TEXT, 1);
}

int AirSdFavoritePick(char *directory, char *filename)
{
    unsigned selected = 0;
    int confirm_remove = 0;
    if (!read_list()) { AirToolsMessage("SD favorites could not be read"); return 0; }
    if (!favorites->count) { AirToolsMessage("No SD favorites yet"); return 0; }
    draw_favorites(selected, 0);
    for (;;) {
        VBlankIntrWait();
        scanKeys();
        unsigned down = keysDown(), repeat = keysDownRepeat();
        if (confirm_remove) {
            if ((down & (KEY_A | KEY_B)) == KEY_A) {
                AirToolsMessage(remove_slot(favorites->slots[selected]) ? "Favorite removed" : "Could not remove favorite");
                return 0;
            }
            if (!(down & KEY_B)) continue;
            confirm_remove = 0;
        } else if (down & KEY_B) return 0;
        else if (down & KEY_SELECT) confirm_remove = 1;
        else if ((repeat & KEY_UP) && selected) --selected;
        else if ((repeat & KEY_DOWN) && selected + 1 < favorites->count) ++selected;
        else if (down & KEY_A) {
            SdFavorite *entry = &favorites->entries[selected];
            if (!entry->name[0]) continue;
            strcpy(directory, entry->directory);
            strcpy(filename, entry->name);
            return 1;
        } else continue;
        draw_favorites(selected, confirm_remove);
    }
}
