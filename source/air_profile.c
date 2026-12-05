/* EZ-FLASH Air A08. Store per-game preferences separately from saves. */
#include <gba_base.h>
#include <gba_input.h>
#include <gba_systemcalls.h>
#include <stdio.h>
#include <string.h>

#include "air_profile.h"
#include "air_theme.h"
#include "ezkernel.h"
#include "NORflash_OP.h"
#include "draw.h"
#include "file_utils.h"

extern u32 game_total_NOR;
#define SOURCE_CAP (MAX_path_len + AIR_FILENAME_CAPACITY)
#define PROFILE_DIR SAVER_FOLDER "/AIRPREF"
#define OWNER_DIR   SAVER_FOLDER "/AIROWN"

/* Both record types keep the A06 width. Video slots (.2 and .3) are
   independent of native/legacy preferences (.0 and .1). */
typedef union {
    AirProfile native;
    AirEmuProfile video;
} StoredSettings;

typedef struct {
    uint32_t magic, generation;
    StoredSettings settings;
    char source[SOURCE_CAP];
    uint32_t checksum;
} DiskProfile;

#define PREF_MAGIC 0x31504641u
#define VIDEO_MAGIC 0x31564541u
#define OWNER_MAGIC 0x31574f41u
enum RecordState { MISSING, VALID, DAMAGED, IO_ERROR };
static uint8_t write_close_failed;
static const StoredSettings defaults = {.native = {0, AIR_PROFILE_LEGACY, 0, 0}};

/* Use the FatFs character conversion for comparing save basenames. In CP936
   the second byte of a double-byte character can itself look like ASCII. */
static unsigned folded(const unsigned char **p)
{
    unsigned c = *(*p)++;
    if (c >= 0x81 && c <= 0xfe && **p)
        c = (c << 8) | *(*p)++;
    return c < 128 ? (c >= 'a' && c <= 'z' ? c - 32 : c)
                   : ff_wtoupper(ff_oem2uni(c, FF_CODE_PAGE));
}

int AirFatNameEqual(const char *a, const char *b)
{
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    while (*x && *y)
        if (folded(&x) != folded(&y)) return 0;
    return *x == *y;
}

static int safe_component(const char *name, size_t length)
{
    if (!length || name[length - 1] == ' ' || name[length - 1] == '.') return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned c = (unsigned char)name[i];
        if (c >= 0x81 && c <= 0xfe) {
            if (++i == length) return 0;
            unsigned trail = (unsigned char)name[i];
            if (trail < 0x40 || trail == 0x7f || trail > 0xfe ||
                !ff_oem2uni((c << 8) | trail, FF_CODE_PAGE)) return 0;
        } else if (c >= 0x80 || c < 32 || strchr("/\\:\"*?<>|", c)) return 0;
    }
    return 1;
}

static int safe_leaf(const char *name)
{
    size_t n = AirBoundedLength(name, AIR_FILENAME_CAPACITY);
    return n < AIR_FILENAME_CAPACITY && safe_component(name, n);
}

int AirValidGamePath(const char *directory, const char *name)
{
    size_t n = AirBoundedLength(directory, MAX_path_len);
    if (!n || n >= MAX_path_len || directory[0] != '/' || !safe_leaf(name)) return 0;
    if (n == 1) return 1;
    size_t start = 1;
    for (size_t i = 1; i <= n; ++i) {
        if (i == n || directory[i] == '/') {
            if (!safe_component(directory + start, i - start)) return 0;
            start = i + 1;
        }
    }
    return 1;
}

static int game_path(char *out, const char *directory, const char *filename)
{
    return AirValidGamePath(directory, filename) &&
           AirJoinPath(out, SOURCE_CAP, directory, filename);
}

/* Keep both the record checks and the editor tied to these option lists. */
typedef struct {
    const char *label;
    unsigned count;
    const char *choices[7];
} SettingRow;

static const SettingRow gba_rows[] = {
    {"Install action", 2, {"Clean", "Addon"}},
    {"Save type", 7, {"Auto", "SRAM", "EEPROM 8K", "EEPROM 512", "Flash 64K", "Flash 128K", "Legacy / Auto"}},
    {"Reset addon", 3, {"Global", "Off", "On"}},
    {"Cheats addon", 3, {"Global", "Off", "On"}}
};
static const SettingRow gb_rows[] = {
    {"Screen", 5, {"Auto", "Native 160x144", "Fit 10:9", "Wide 4:3", "Stretch"}},
    {"GBC colours", 3, {"Auto", "Vivid", "GBC LCD"}},
    {"GB palette", 5, {"Auto", "Greyscale", "Pea green", "Amber", "Blue"}},
    {"Gamma", 6, {"Auto", "0", "1", "2", "3", "4"}}
};
static const SettingRow nes_rows[] = {
    {"Screen", 5, {"Auto", "Fit", "Crop", "Follow", "Fit background"}},
    {"Line blending", 3, {"Auto", "Steady", "Blend"}},
    {"Palette", 3, {"Default", "NTSC", "Greyscale"}},
    {"Gamma", 6, {"Auto", "1", "2", "3", "4", "5"}}
};

_Static_assert(sizeof(StoredSettings) == 4, "Preference records require four bytes");

static int valid_settings(const void *settings, const SettingRow *rows)
{
    const uint8_t *values = settings;
    for (unsigned i = 0; i < 4; i++)
        if (values[i] >= rows[i].count) return 0;
    return 1;
}

static uint32_t hash_bytes(const void *bytes, size_t length)
{
    const unsigned char *p = bytes;
    uint32_t value = 2166136261u;
    while (length--) value = (value ^ *p++) * 16777619u;
    return value;
}

static int missing(FRESULT result)
{
    return result == FR_NO_FILE || result == FR_NO_PATH;
}

static int directory_exists(const char *path)
{
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

static enum RecordState read_record(const char *path, uint32_t magic, DiskProfile *out)
{
    FIL file;
    UINT got = 0;
    FRESULT result = f_open(&file, path, FA_READ);
    if (missing(result)) return MISSING;
    if (result != FR_OK) return IO_ERROR;
    int sized = f_size(&file) == sizeof *out;
    if (sized) result = f_read(&file, out, sizeof *out, &got);
    if (f_close(&file) != FR_OK || result != FR_OK || (sized && got != sizeof *out)) return IO_ERROR;
    if (!sized || out->magic != magic ||
        out->checksum != hash_bytes(out, offsetof(DiskProfile, checksum)) ||
        out->source[0] != '/' || !memchr(out->source, 0, sizeof out->source)) return DAMAGED;
    if (magic == VIDEO_MAGIC) {
        const char *name = strrchr(out->source, '/') + 1;
        if (!valid_settings(&out->settings.video, AirHasExtension(name, "nes") ? nes_rows : gb_rows)) return DAMAGED;
    } else if (!valid_settings(&out->settings.native, gba_rows)) return DAMAGED;
    return VALID;
}

static int write_record(DiskProfile *disk, const char *path, uint32_t magic, uint32_t generation,
                        const char *source, const StoredSettings *settings, int new_record)
{
    FIL file;
    UINT written = 0;
    memset(disk, 0, sizeof *disk);
    disk->magic = magic;
    disk->generation = generation;
    disk->settings = *settings;
    memcpy(disk->source, source, strlen(source) + 1);
    disk->checksum = hash_bytes(disk, offsetof(DiskProfile, checksum));
    /* The first write must be retryable. Give each target its own staging
       name so a torn rename cannot cross-link another game's record. */
    char stage[sizeof PROFILE_DIR + AIR_FILENAME_CAPACITY + 9];
    snprintf(stage, sizeof stage, "%s.air-new", path);
    const char *target = new_record ? stage : path;
    if (write_close_failed) return 0;
    if (!new_record) {
        int removed;
        if (f_air_drop_alias(path, stage, &removed) != FR_OK) return 0;
    }
    if (f_open(&file, target, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return 0;
    FRESULT result = f_write(&file, disk, sizeof *disk, &written);
    if (f_close(&file) != FR_OK) { write_close_failed = 1; return 0; }
    if (result != FR_OK || written != sizeof *disk) return 0;
    /* Reuse the caller's record buffer. A stale, valid previous generation
       also fails the check, even if the card reported a successful write. */
    if (read_record(target, magic, disk) != VALID || disk->generation != generation ||
        strcmp(disk->source, source) || memcmp(&disk->settings, settings, sizeof *settings))
        return 0;
    return !new_record || f_rename(stage, path) == FR_OK;
}

/* At the hash address, require the complete matching source path. On a hash
   collision neither source may borrow or replace another source's settings. */
static int profile_io(const char *directory, const char *filename,
                      StoredSettings *value, uint32_t magic, int writing)
{
    char source[SOURCE_CAP], path[40];
    DiskProfile disk;
    int newest = -1, damaged = 0;
    uint32_t generation = 0;
    const int slot = magic == VIDEO_MAGIC ? 2 : 0;
    StoredSettings previous = defaults;
    if (magic == VIDEO_MAGIC) previous.video = (AirEmuProfile){0};
    if (!game_path(source, directory, filename)) return 0;
    uint32_t key = 2166136261u;
    const unsigned char *cursor = (const unsigned char *)source;
    while (*cursor) key = (key ^ folded(&cursor)) * 16777619u;
    /* Normally there is one pair of slots. Probe another pair if the hash
       already belongs to a different full path. A collision cannot prevent
       that other game from having its own settings. */
    for (unsigned probe = 0; ; ++probe, ++key) {
        int occupied = 0;
        for (int i = 0; i < 2; ++i) {
            snprintf(path, sizeof path, PROFILE_DIR "/%08lX.%d", (unsigned long)key, slot + i);
            enum RecordState state = read_record(path, magic, &disk);
            if (state == IO_ERROR) return 0;
            if (state == DAMAGED) ++damaged;
            if (state != VALID) continue;
            if (!AirFatNameEqual(source, disk.source)) { occupied = 1; continue; }
            if (newest < 0 || (int32_t)(disk.generation - generation) > 0) {
                newest = i;
                generation = disk.generation;
                previous = disk.settings;
            }
        }
        if (!occupied) break;
        if (newest >= 0 || probe >= 63) return 0;
        damaged = 0;
    }
    if (newest < 0 && damaged) return 0;
    if (!writing) { *value = previous; return 1; }
    if (memcmp(value, &previous, sizeof previous) == 0) return 1;
    if (!directory_exists(SAVER_FOLDER) || !directory_exists(PROFILE_DIR)) return 0;
    snprintf(path, sizeof path, PROFILE_DIR "/%08lX.%d", (unsigned long)key, slot + (newest == 0));
    return write_record(&disk, path, magic, generation+1, source, value, newest < 0);
}

int AirReadProfile(const char *dir, const char *name, AirProfile *value)
{
    StoredSettings data;
    if (!value || !profile_io(dir, name, &data, PREF_MAGIC, 0)) return 0;
    *value = data.native;
    return 1;
}

int AirWriteProfile(const char *dir, const char *name, const AirProfile *value)
{
    if (!value || !valid_settings(value, gba_rows)) return 0;
    StoredSettings data = {.native = *value};
    return profile_io(dir, name, &data, PREF_MAGIC, 1);
}

int AirReadEmuProfile(const char *dir, const char *name, AirEmuProfile *value)
{
    StoredSettings data;
    if (!value || !profile_io(dir, name, &data, VIDEO_MAGIC, 0)) return 0;
    *value = data.video;
    return 1;
}

static int confirm(const char *heading, const char *save, const char *reason, int allow)
{
    Clear(0,0,240,160,AIR_UI_BG,1);
    DrawHZText12((char *)heading,37,8,8,AIR_UI_ACCENT,1);
    DrawHZText12((char *)save,37,8,38,AIR_UI_TEXT,1);
    DrawHZText12((char *)reason,37,8,64,AIR_UI_TEXT,1);
    if (allow) DrawHZText12("A  Use this save anyway",36,8,104,AIR_UI_TEXT,1);
    DrawHZText12("B  Cancel",36,8,130,AIR_UI_MUTED,1);
    for (;;) {
        VBlankIntrWait(); scanKeys();
        unsigned key = keysDown();
        if (key & KEY_B) return 0;
        if (allow && (key & KEY_A)) return 1;
    }
}

static int storage_error(void)
{
    return confirm("Cannot check SD records", "", "Check SD or restore a backup.", 0);
}

static int save_leaf(char *out, const char *filename, int emulated)
{
    return (unsigned)emulated <= AIR_POCKETNES && safe_leaf(filename) &&
           AirReplaceExtension(out, AIR_FILENAME_CAPACITY, filename, AirSaveSuffix(emulated));
}

static int nor_shares(const char *save, unsigned skip)
{
    char name[AIR_FILENAME_CAPACITY];
    if (game_total_NOR > MAX_NOR) return -1;
    for (unsigned i=0; i<game_total_NOR; ++i) {
        if (i == skip) continue;
        if (!save_leaf(name, pNorFS[i].filename, pNorFS[i].reserved1)) return -1;
        if (AirFatNameEqual(name, save)) return 1;
    }
    return 0;
}

/* Block an existing FAT short-name alias that points at a different long
   save name. Reading its owner record under a guessed name would be unsafe. */
static int resolve_save(const char *save)
{
    char path[sizeof SAVER_FOLDER + AIR_FILENAME_CAPACITY + 1];
    FILINFO info;
    snprintf(path, sizeof path, SAVER_FOLDER "/%s", save);
    FRESULT result = f_stat(path, &info);
    if (missing(result)) return 0;
    /* FatFs dir_find rejects an 8.3-only match on a long save name.
       This also protects pending backups before any menus run. */
    if (result == FR_INVALID_NAME) return 2;
    if (result != FR_OK || (info.fattrib & AM_DIR) || !safe_leaf(info.fname)) return -1;
    if (!AirFatNameEqual(info.fname, save)) return 2;
    return 1;
}

/* A share marker survives deletion from NOR. Even the last remaining installed
   game will then ask before using a save shared intentionally in the past. */
static int shared_marker(const char *save, int create)
{
    char path[sizeof OWNER_DIR + AIR_FILENAME_CAPACITY + 9];
    snprintf(path, sizeof path, OWNER_DIR "/%s.shared", save);
    if (create) return directory_exists(path) ? 1 : -1;
    FRESULT result = f_stat(path, NULL);
    return result == FR_OK ? 1 : (missing(result) ? 0 : -1);
}

/* A previous save may only exist as a recoverable or archived sibling.
   Check this only when adopting an unclaimed name with no current file. */
static int has_previous_save(const char *save)
{
    static const char *const suffixes[] = {".air-old", ".air-new", ".air-h1", ".air-h2", ".air-h3", ".air-bad"};
    char path[sizeof SAVER_FOLDER + AIR_FILENAME_CAPACITY + 9];
    for (unsigned i = 0; i < sizeof suffixes / sizeof suffixes[0]; ++i) {
        snprintf(path, sizeof path, SAVER_FOLDER "/%s%s", save, suffixes[i]);
        FRESULT result = f_stat(path, NULL);
        if (result == FR_OK) return 1;
        if (!missing(result)) return -1;
    }
    return 0;
}

int AirAllowInstallSave(const char *directory, const char *filename, int emulated)
{
    Check_NOR_flash();
    return AirConfirmInstallSave(directory, filename, emulated);
}

int AirConfirmInstallSave(const char *directory, const char *filename, int emulated)
{
    char source[SOURCE_CAP], save[AIR_FILENAME_CAPACITY];
    char path[sizeof OWNER_DIR + AIR_FILENAME_CAPACITY + 1];
    DiskProfile owner;
    if (!game_path(source, directory, filename) || !save_leaf(save, filename, emulated))
        return storage_error();
    if (AirNorNeedsRecovery()) return confirm("NOR index needs attention", save, "Check NOR space and diagnostics.", 0);
    int existing = resolve_save(save), duplicate = nor_shares(save, MAX_NOR);
    if (existing < 0 || duplicate < 0) return storage_error();
    if (existing == 2) return confirm("Save filename alias", save, "Rename the ROM to protect that save.", 0);
    snprintf(path, sizeof path, OWNER_DIR "/%s", save);
    enum RecordState state = read_record(path, OWNER_MAGIC, &owner);
    if (state == IO_ERROR || state == DAMAGED) return storage_error();
    if (state == MISSING && !existing) {
        existing = has_previous_save(save);
        if (existing < 0) return storage_error();
    }
    int marked = shared_marker(save, 0);
    if (marked < 0) return storage_error();
    int another = state == VALID && !AirFatNameEqual(owner.source, source);
    if (duplicate || another || marked || (state == MISSING && existing)) {
        const char *reason = duplicate ? "Another NOR entry uses this name." :
                             another ? "Another SD game uses this name." :
                             marked ? "Other game progress may be here." : "An existing save has no owner record.";
        if (!confirm("Shared save name", save, reason, 1)) return 0;
    }
    if (state == VALID && !another && !duplicate) return 1;
    if (!directory_exists(SAVER_FOLDER) || !directory_exists(OWNER_DIR)) return storage_error();
    if (state == MISSING && !write_record(&owner, path, OWNER_MAGIC, 1, source, &defaults, 1))
        return storage_error();
    if ((another || duplicate) && shared_marker(save, 1) < 0) return storage_error();
    return 1;
}

int AirAllowNorSave(unsigned index)
{
    char save[AIR_FILENAME_CAPACITY];
    if (index >= game_total_NOR || game_total_NOR > MAX_NOR ||
        !save_leaf(save, pNorFS[index].filename, pNorFS[index].reserved1))
        return storage_error();
    if (AirNorNeedsRecovery()) return confirm("NOR index needs attention", save, "Check NOR space and diagnostics.", 0);
    int existing = resolve_save(save), duplicate = nor_shares(save, index), marked = shared_marker(save, 0);
    if (existing < 0 || duplicate < 0 || marked < 0) return storage_error();
    if (existing == 2) return confirm("Save filename alias", save, "Rename the ROM to protect that save.", 0);
    if (duplicate || marked) return confirm("Shared save name", save,
        duplicate ? "Another NOR entry uses this name." : "Other game progress may be here.", 1);
    return 1;
}

static void draw_profile(const char *filename, const SettingRow *rows, const uint8_t *values,
                         unsigned selected)
{
    char *title = rows == gb_rows ? "GB / GBC    Satoru" :
                  rows == nes_rows ? "NES    PocketNES" : "Game settings";
    Clear(0,0,240,160,AIR_UI_BG,1);
    Clear(0,0,240,19,AIR_UI_PANEL,1);
    DrawHZText12(title,36,8,4,AIR_UI_TEXT,1);
    Clear(0,18,240,2,AIR_UI_ACCENT,1);
    DrawHZText12((char *)filename,37,8,23,AIR_UI_MUTED,1);
    for (unsigned i=0; i<4; i++) {
        unsigned y = 42 + i*18;
        if (i == selected) {
            Clear(4,y-1,232,15,AIR_UI_FOCUS,1);
            Clear(4,y-1,2,15,AIR_UI_ACCENT,1);
        }
        DrawHZText12((char *)rows[i].label,17,10,y,AIR_UI_TEXT,1);
        DrawHZText12((char *)rows[i].choices[values[i]],17,123,y,AIR_UI_TEXT,1);
    }
    DrawHZText12("Applies when writing the game to NOR",37,8,121,AIR_UI_MUTED,1);
    DrawHZText12("Left/Right  Set    A  Save    B  Back",37,8,142,AIR_UI_TEXT,1);
}

int AirEditProfile(const char *directory, const char *filename)
{
    const SettingRow *rows;
    if (AirHasExtension(filename, "gba")) rows = gba_rows;
    else if (AirHasExtension(filename, "gb") || AirHasExtension(filename, "gbc")) rows = gb_rows;
    else if (AirHasExtension(filename, "nes")) rows = nes_rows;
    else return 0;
    uint32_t magic = rows == gba_rows ? PREF_MAGIC : VIDEO_MAGIC;
    StoredSettings settings;
    if (!profile_io(directory, filename, &settings, magic, 0)) return storage_error();
    uint8_t *values = (uint8_t *)&settings;
    unsigned row = 0;
    for (;;) {
        draw_profile(filename, rows, values, row);
        unsigned key;
        do { VBlankIntrWait(); scanKeys(); key = keysDown(); } while (!key);
        if (key & KEY_B) return 0;
        if (key & KEY_A)
            return profile_io(directory, filename, &settings, magic, 1) ? 1 : storage_error();
        if (key & KEY_UP) row = (row+3)%4;
        else if (key & KEY_DOWN) row = (row+1)%4;
        else if (key & (KEY_LEFT | KEY_RIGHT)) {
            unsigned n = rows[row].count;
            values[row] = (values[row] + ((key & KEY_LEFT) ? n-1 : 1)) % n;
        }
    }
}
