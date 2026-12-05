/* AIR A06. Installed-game bookmarks live on SD. No FPGA or NOR writes. */
#include <gba_input.h>
#include <gba_systemcalls.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "ezkernel.h"
#include "Ezcard_OP.h"
#include "collections.h"
#include "collection_image.h"
#include "draw.h"
#include "air_theme.h"

extern u32 game_total_NOR;

enum { Favorite = 1, Recent = 2, RecentLimit = 10, VisibleRows = 8 };
typedef struct {
    char filename[100];
    char gamename[16];
    uint32_t size;
    AirImageFingerprint hash;
    uint16_t page;
    uint16_t patch;
    uint8_t emulator;
    uint8_t flags;
    uint8_t reserved[2];
} Bookmark;
typedef struct __attribute__((may_alias)) {
    uint32_t magic, generation, checksum, count;
    Bookmark rows[MAX_NOR];
} Book;
typedef char VerifyBookmarkSize[sizeof(Bookmark) == 136 ? 1 : -1];

static const uint32_t magic = 0x314B4241; /* ABK1, little endian */
static const char *const paths[] = {"/SAVER/AIRBOOK0.DAT", "/SAVER/AIRBOOK1.DAT"};

/* The first sector of the shared scratch stays available. Two temporary
   snapshots occupy the following ~18 KiB during browsing and after the save
   loader has finished copying the game save into cartridge SRAM. */
static Book *buffers(void)
{
    return (Book *)(((uintptr_t)(pReadCache + 512) + 3) & ~(uintptr_t)3);
}
static unsigned file_size(const Book *book)
{
    return 16 + book->count * sizeof(Bookmark);
}
static uint32_t checksum(Book *book)
{
    uint32_t saved = book->checksum;
    book->checksum = 0;
    uint32_t value = crc32((unsigned char *)book, file_size(book));
    book->checksum = saved;
    return value;
}
static int valid_extent(unsigned page, uint32_t size)
{
    uint32_t addr = (uint32_t)page << 17;
    return page >= First_game_address >> 17 && page < NOR_end_address >> 17 &&
        size >= 0x20000 && !(size & 0x1ffff) && size <= NOR_end_address - addr;
}
static int valid_record(const FM_NOR_FS *r)
{
    return r->filename[0] && memchr(r->filename, 0, sizeof r->filename) &&
           valid_extent(r->rompage, r->filesize);
}
static int valid_book(Book *book, unsigned bytes)
{
    if (book->magic != magic || book->count > MAX_NOR ||
        bytes != file_size(book) || book->checksum != checksum(book)) return 0;
    unsigned recent = 0;
    for (unsigned i = 0; i < book->count; ++i) {
        const Bookmark *b = &book->rows[i];
        if (!(b->flags & (Favorite | Recent)) || b->flags & ~(Favorite | Recent) ||
            !b->filename[0] || !memchr(b->filename, 0, sizeof b->filename) ||
            !valid_extent(b->page, b->size)) return 0;
        for (unsigned j = 0; j < i; ++j)
            if (book->rows[j].page == b->page) return 0;
        if ((b->flags & Recent) && ++recent > RecentLimit) return 0;
    }
    return 1;
}

/* This FatFs may retain a FIL after a failed close. Leave these files alone
   until a reboot. The collection is optional and game launch may continue. */
static uint8_t close_failed;
static int closed(FIL *file)
{
    if (f_close(file) == FR_OK) return 1;
    close_failed = 1;
    return 0;
}
enum { SlotError = -2, SlotDamaged = -1, SlotMissing = 0, SlotValid = 1 };
static int read_snapshot(const char *path, Book *dst)
{
    FIL file;
    FRESULT status = f_open(&file, path, FA_READ);
    if (status == FR_NO_FILE || status == FR_NO_PATH) return SlotMissing;
    if (status != FR_OK) return SlotError;
    int result = SlotDamaged;
    if (f_size(&file) >= 16 && f_size(&file) <= sizeof *dst) {
        UINT want = (UINT)f_size(&file), got = 0;
        if (f_read(&file, dst, want, &got) != FR_OK || got != want)
            result = SlotError;
        else if (valid_book(dst, want)) result = SlotValid;
    }
    return closed(&file) ? result : SlotError;
}

/* A failed SD read cannot be treated as an absent/obsolete generation. */
static int load(Book **active, unsigned *next_slot)
{
    if (close_failed) return 0;
    Book *books = buffers();
    int a = read_snapshot(paths[0], &books[0]);
    if (a == SlotError) return 0;
    int b = read_snapshot(paths[1], &books[1]);
    if (b == SlotError) return 0;
    int slot;
    if (a == SlotValid && b == SlotValid) {
        if (books[0].generation == books[1].generation + 1u) slot = 0;
        else if (books[1].generation == books[0].generation + 1u) slot = 1;
        else return 0;
    } else if (a == SlotValid) slot = 0;
    else if (b == SlotValid) slot = 1;
    else if (a == SlotMissing && b == SlotMissing) {
        slot = 1;
        memset(&books[slot], 0, 16);
    } else return 0;
    *active = &books[slot];
    *next_slot = slot ^ 1;
    return 1;
}
static int commit(Book *book, unsigned slot)
{
    FRESULT status = f_mkdir(SAVER_FOLDER);
    if (status != FR_OK && status != FR_EXIST) return 0;
    /* A failed first write must leave an empty list usable on the next boot.
       Publish its canonical name only after a checked close and readback. */
    int first = book->magic == 0;
    const char *target = first ? SAVER_FOLDER "/AIRBOOK.NEW" : paths[slot];
    FIL file;
    if (f_open(&file, target, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return 0;
    book->magic = magic;
    ++book->generation;
    book->checksum = checksum(book);
    unsigned want = file_size(book);
    UINT written = 0;
    status = f_write(&file, book, want, &written);
    if (!closed(&file) || status != FR_OK || written != want) return 0;
    /* Keep the other slot untouched even if the new copy cannot be read. */
    Book *check = &buffers()[slot];
    if (read_snapshot(target, check) != SlotValid || memcmp(book, check, want)) return 0;
    return !first || f_rename(target, paths[slot]) == FR_OK;
}

static int matches(const Bookmark *b, const FM_NOR_FS *r)
{
    return valid_record(r) && b->page == r->rompage && b->size == r->filesize &&
        b->patch == r->have_patch && b->emulator == r->reserved1 &&
        !strcmp(b->filename, r->filename) &&
        !memcmp(b->gamename, r->gamename, sizeof b->gamename);
}
static int installed(const Bookmark *b)
{
    if (game_total_NOR > MAX_NOR) return -1;
    int index = -1;
    for (unsigned i = 0; i < game_total_NOR; ++i)
        if (pNorFS[i].rompage == b->page) {
            if (index >= 0 || !matches(b, &pNorFS[i])) return -1;
            index = i;
        }
    return index;
}

static AirImageFingerprint image_hash(const FM_NOR_FS *r)
{
    AirImageFingerprint hash = {2166136261u, 0x9e3779b9u};
    char progress[36];
    for (uint32_t offset = 0; offset < r->filesize; offset += 0x20000) {
        if (!(offset & 0xfffff)) {
            snprintf(progress, sizeof progress, "Checking NOR  %lu / %lu MiB",
                     (unsigned long)(offset >> 20), (unsigned long)((r->filesize + 0xfffff) >> 20));
            Clear(0, 126, 240, 17, AIR_UI_PANEL, 1);
            DrawHZText12(progress, 38, 6, 128, AIR_UI_TEXT, 1);
        }
        AirHashNORBlock(((uint32_t)r->rompage << 17) + offset, &hash);
    }
    return hash;
}
static void remove_row(Book *book, unsigned pos)
{
    --book->count;
    memmove(&book->rows[pos], &book->rows[pos + 1], (book->count - pos) * sizeof(Bookmark));
}
static int update(unsigned index, int recent)
{
    Book *book;
    unsigned slot;
    if (index >= game_total_NOR || game_total_NOR > MAX_NOR ||
        !valid_record(&pNorFS[index])) return -3;
    if (!load(&book, &slot)) return -1;
    const FM_NOR_FS *r = &pNorFS[index];
    for (unsigned i = 0; i < game_total_NOR; ++i)
        if (i != index && pNorFS[i].rompage == r->rompage) return -3;
    /* Compact once in MRU order, even after replacing many installations. */
    unsigned pos = MAX_NOR, kept = 0;
    for (unsigned i = 0; i < book->count; ++i) {
        if (installed(&book->rows[i]) < 0) continue;
        if (book->rows[i].page == r->rompage) pos = kept;
        if (kept != i) book->rows[kept] = book->rows[i];
        ++kept;
    }
    int pruned = kept != book->count;
    book->count = kept;
    int new_row = pos == MAX_NOR;
    if (new_row) {
        if (book->count == MAX_NOR) return -2;
        pos = book->count++;
        Bookmark *b = &book->rows[pos];
        memset(b, 0, sizeof *b);
        strcpy(b->filename, r->filename);
        memcpy(b->gamename, r->gamename, sizeof b->gamename);
        b->size = r->filesize;
        b->page = r->rompage;
        b->patch = r->have_patch;
        b->emulator = r->reserved1;
    }
    Bookmark *b = &book->rows[pos];
    /* An explicit fresh favorite can rebind a same-named external reinstall. */
    if (new_row || (!recent && !(b->flags & Favorite))) b->hash = image_hash(r);
    if (!recent) {
        b->flags ^= Favorite;
        int added = !!(b->flags & Favorite);
        if (!b->flags) remove_row(book, pos);
        return commit(book, slot) ? added : -1;
    }
    if (!pos && (b->flags & Recent)) {
        /* Don't resurrect stale entries when pages are reused. An unchanged
           repeated launch still takes no SD write and no image scan. */
        return !pruned || commit(book, slot) ? 0 : -1;
    }
    b->flags |= Recent;
    Bookmark first = *b;
    memmove(&book->rows[1], &book->rows[0], pos * sizeof *b);
    book->rows[0] = first;
    unsigned seen = 0;
    for (unsigned i = 0; i < book->count; ++i) {
        b = &book->rows[i];
        if ((b->flags & Recent) && ++seen > RecentLimit) {
            b->flags &= ~Recent;
            if (!b->flags) remove_row(book, i);
            break;
        }
    }
    return commit(book, slot) ? 0 : -1;
}
int AirFavoriteToggle(unsigned index) { return update(index, 0); }
int AirRecentRecord(unsigned index)   { return update(index, 1); }

static int forget(unsigned page, int all)
{
    Book *book;
    unsigned slot;
    if (!load(&book, &slot)) return 0;
    unsigned previous = book->count;
    for (unsigned i = book->count; i > 0; --i)
        if (all || book->rows[i - 1].page == page) remove_row(book, i - 1);
    return previous == book->count || commit(book, slot);
}
int AirCollectionsForgetPage(unsigned page) { return forget(page, 0); }
int AirCollectionsForgetAll(void) { return forget(0, 1); }

static void acknowledge(char *msg)
{
    Clear(0, 124, 240, 36, AIR_UI_PANEL, 1);
    DrawHZText12(msg, 38, 6, 127, AIR_UI_TEXT, 1);
    DrawHZText12("B  Back", 0, 6, 144, AIR_UI_MUTED, 1);
    do { VBlankIntrWait(); scanKeys(); } while (!(keysDown() & KEY_B));
}
int AirCollectionsPick(int recent)
{
    Book *book;
    unsigned slot;
    uint8_t rows[MAX_NOR];
    unsigned count = 0, selected = 0;
    int flag = recent ? Recent : Favorite;
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    if (!load(&book, &slot)) { acknowledge("Could not read game list"); return -1; }
    for (unsigned i = 0; i < book->count; ++i)
        if ((book->rows[i].flags & flag) && installed(&book->rows[i]) >= 0)
            rows[count++] = i;
    for (;;) {
        Clear(0, 0, 240, 160, AIR_UI_BG, 1);
        Clear(0, 0, 240, 20, AIR_UI_PANEL, 1);
        Clear(0, 0, 4, 20, AIR_UI_FOCUS, 1);
        DrawHZText12(recent ? "Recently played" : "Favorites", 0, 8, 4, AIR_UI_TEXT, 1);
        DrawHZText12("NOR", 0, 210, 4, AIR_UI_MUTED, 1);
        unsigned top = selected / VisibleRows * VisibleRows;
        for (unsigned i = top; i < count && i < top + VisibleRows; ++i) {
            unsigned y = 23 + 14 * (i - top);
            if (i == selected) Clear(0, y, 240, 14, AIR_UI_FOCUS, 1);
            DrawHZText12(book->rows[rows[i]].filename, 38, 6, y + 1, AIR_UI_TEXT, 1);
        }
        if (!count) DrawHZText12("No installed games in this list", 0, 6, 45, AIR_UI_MUTED, 1);
        DrawHZText12(count ? "A  Locate    SELECT  Remove    B  Back" : "B  Back", 0,
                     6, 145, AIR_UI_MUTED, 1);
        u16 keys;
        do {
            VBlankIntrWait();
            scanKeys();
            keys = keysDown();
            keys |= keysDownRepeat() & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
        } while (!keys);
        if (keys & KEY_B) return -1;
        if (!count) continue;
        if (keys & KEY_UP) { if (selected) --selected; }
        else if (keys & KEY_DOWN) { if (selected + 1 < count) ++selected; }
        else if (keys & KEY_LEFT) selected = selected < VisibleRows ? 0 : selected - VisibleRows;
        else if (keys & KEY_RIGHT) selected = selected + VisibleRows < count ?
            selected + VisibleRows : count - 1;
        else if (keys & KEY_A) {
            Bookmark *b = &book->rows[rows[selected]];
            int index = installed(b);
            if (index >= 0) {
                AirImageFingerprint hash = image_hash(&pNorFS[index]);
                if (hash.order == b->hash.order && hash.mix == b->hash.mix) return index;
            }
            acknowledge("Installed image changed. Re-add it.");
        } else if (keys & KEY_SELECT) {
            Bookmark *b = &book->rows[rows[selected]];
            b->flags &= ~flag;
            if (!b->flags) remove_row(book, rows[selected]);
            if (!commit(book, slot)) acknowledge("Could not save game list");
            return -1;
        }
    }
}
