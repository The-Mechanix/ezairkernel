/* Unofficial AIR A06: search the browser snapshot without touching its order,
   working directory, SD, game metadata, or the shared 128 KiB staging cache. */
#include <gba_base.h>
#include <gba_input.h>
#include <gba_systemcalls.h>
#include <stdio.h>
#include <string.h>
#include "air_theme.h"
#include "draw.h"
#include "ezkernel.h"
#include "game_search.h"

extern FM_FILE_FS pFilename_buffer[MAX_files];
extern u32 game_total_SD, game_total_NOR, folder_total;
extern u32 Check_file_type(TCHAR *filename);

enum { PAGE_ROWS = 6, QUERY_SIZE = 25, KEY_COLUMNS = 10, KEY_ROWS = 4 };
/* Entry n + 1 corresponds to loader type n as returned by Check_file_type. */
static const char *const filters[] = {"All games", "GBA", "GBC", "GB", "NES"};
#define FILTER_COUNT ((int)(sizeof filters / sizeof filters[0]))

typedef struct {
    char query[QUERY_SIZE];
    u8 matches[(MAX_files + 7) / 8];
    int count;
    int selected;
    int filter;
} Search;

static char *game_name(int installed, int index)
{
    return installed ? pNorFS[index].filename : pFilename_buffer[index].filename;
}

/* The on-screen keyboard is ASCII. CP936 trail bytes can themselves look like
   ASCII letters, so advance by whole characters when choosing a match start. */
static int contains_query(const char *filename, const char *query)
{
    const unsigned char *p = (const unsigned char *)filename;
    if (!*query) return 1;
    while (*p) {
        if (*p >= 0x81 && *p <= 0xfe && p[1] >= 0x40 &&
            p[1] <= 0xfe && p[1] != 0x7f) {
            p += 2;
            continue;
        }
        unsigned i = 0;
        while (query[i]) {
            unsigned ch = p[i];
            if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
            if (ch != (unsigned char)query[i]) break;
            ++i;
        }
        if (!query[i]) return 1;
        ++p;
    }
    return 0;
}

static void collect(Search *search, int installed, int total)
{
    memset(search->matches, 0, sizeof search->matches);
    search->count = 0;
    search->selected = 0;
    for (int i = 0; i < total; ++i) {
        char *name = game_name(installed, i);
        u32 type = Check_file_type(name);
        if (type > 3 || (search->filter && (int)type + 1 != search->filter))
            continue;
        if (contains_query(name, search->query)) {
            search->matches[i / 8] |= 1u << (i % 8);
            ++search->count;
        }
    }
}

static void label(const char *s, u16 x, u16 y, u16 color)
{
    DrawHZText12((char *)s, 0, x, y, color, 1);
}

static void draw_header(const char *title, const char *query)
{
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    Clear(0, 0, 240, 17, AIR_UI_PANEL, 1);
    Clear(0, 0, 3, 17, AIR_UI_ACCENT, 1);
    label(title, 7, 2, AIR_UI_TEXT);
    label("Find", 6, 21, AIR_UI_MUTED);
    label(*query ? query : "(any name)", 39, 21, AIR_UI_TEXT);
}

/* Return the original record behind the highlighted visible row. The bitmap
   needs 64 bytes even when all 512 displayed SD files match. */
static int draw_results(const Search *search, int installed, int total)
{
    char count[14];
    int first = search->selected / PAGE_ROWS * PAGE_ROWS;
    int matched = 0;
    int selected_index = -1;
    draw_header(installed ? "SEARCH / INSTALLED" : "SEARCH / THIS SD FOLDER", search->query);
    snprintf(count, sizeof count, "%d/%d", search->count ? search->selected + 1 : 0,
             search->count);
    label(count, 188, 2, AIR_UI_TEXT);
    label("L/R  System", 6, 36, AIR_UI_MUTED);
    label(filters[search->filter], 84, 36, AIR_UI_TEXT);
    for (int i = 0; i < total; ++i) {
        if (!(search->matches[i / 8] & (1u << (i % 8)))) continue;
        int row = matched++ - first;
        if (row < 0) continue;
        u16 y = 52 + 15 * row;
        if (matched - 1 == search->selected) {
            Clear(3, y, 234, 14, AIR_UI_FOCUS, 1);
            selected_index = i;
        }
        DrawHZText12(game_name(installed, i), 37, 8, y + 1, AIR_UI_TEXT, 1);
        if (row + 1 == PAGE_ROWS) break;
    }
    if (!search->count) label("No matching games", 8, 57, AIR_UI_MUTED);
    label("A Locate   B Back   SELECT Type", 6, 146, AIR_UI_TEXT);
    return selected_index;
}

static const char keyboard[KEY_ROWS][KEY_COLUMNS + 1] = {
    "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789 -_."
};

static void draw_key(int col, int row, int active)
{
    u16 bx = 3 + col * 23, by = 40 + row * 21;
    char glyph[2] = {keyboard[row][col], 0};
    Clear(bx, by, 22, 18, active ? AIR_UI_FOCUS : AIR_UI_PANEL, 1);
    label(*glyph == ' ' ? "SP" : glyph, bx + 6, by + 3, AIR_UI_TEXT);
}

static void draw_keyboard(const char *query, int x, int y)
{
    draw_header("TYPE A GAME NAME", query);
    for (int row = 0; row < KEY_ROWS; ++row)
        for (int col = 0; col < KEY_COLUMNS; ++col)
            draw_key(col, row, col == x && row == y);
    label("A Type    B Erase    SELECT Cancel", 6, 130, AIR_UI_MUTED);
    label("START View results", 6, 145, AIR_UI_TEXT);
}

static void release_keys(void)
{
    do {
        VBlankIntrWait();
        scanKeys();
        (void)keysDown();
        (void)keysDownRepeat();
        (void)keysUp();
    } while (keysHeld());
}

static int edit_query(char query[QUERY_SIZE])
{
    char draft[QUERY_SIZE];
    int x = 0, y = 0;
    size_t length = strlen(query);
    memcpy(draft, query, length + 1);
    draw_keyboard(draft, x, y);
    for (;;) {
        VBlankIntrWait();
        scanKeys();
        u16 pressed = keysDown(), nav = keysDownRepeat();
        (void)keysUp();
        int old_x = x, old_y = y;
        size_t old_length = length;
        if (pressed & KEY_SELECT) return 0;
        if (pressed & KEY_START) {
            if (!strcmp(query, draft)) return 0;
            memcpy(query, draft, length + 1);
            return 1;
        }
        if (pressed & KEY_B) {
            if (length) draft[--length] = 0;
        } else if (pressed & KEY_A) {
            if (length + 1 < sizeof draft) {
                draft[length++] = keyboard[y][x];
                draft[length] = 0;
            }
        } else if (nav & KEY_LEFT) x = (x + KEY_COLUMNS - 1) % KEY_COLUMNS;
        else if (nav & KEY_RIGHT) x = (x + 1) % KEY_COLUMNS;
        else if (nav & KEY_UP) y = (y + KEY_ROWS - 1) % KEY_ROWS;
        else if (nav & KEY_DOWN) y = (y + 1) % KEY_ROWS;
        if (old_length != length) {
            Clear(39, 21, 201, 12, AIR_UI_BG, 1);
            label(*draft ? draft : "(any name)", 39, 21, AIR_UI_TEXT);
        } else if (x != old_x || y != old_y) {
            draw_key(old_x, old_y, 0);
            draw_key(x, y, 1);
        }
    }
}

int AirSearchGames(int installed)
{
    Search search = {0};
    int index = -1, dirty = 1, result = -1;
    if (installed ? game_total_NOR > MAX_NOR :
        (game_total_SD > MAX_files || folder_total > MAX_folder)) return -1;
    int total = installed ? game_total_NOR : game_total_SD;
    release_keys();
    collect(&search, installed, total);
    for (;;) {
        if (dirty) index = draw_results(&search, installed, total);
        VBlankIntrWait();
        scanKeys();
        u16 pressed = keysDown(), nav = keysDownRepeat();
        (void)keysUp();
        dirty = 1;
        if (pressed & KEY_B) break;
        if ((pressed & KEY_A) && index >= 0) {
            result = index + (installed ? 0 : (int)folder_total);
            break;
        }
        if (pressed & KEY_SELECT) {
            if (edit_query(search.query)) collect(&search, installed, total);
        } else if (pressed & (KEY_L | KEY_R)) {
            int step = pressed & KEY_L ? FILTER_COUNT - 1 : 1;
            search.filter = (search.filter + step) % FILTER_COUNT;
            collect(&search, installed, total);
        } else if (search.count && (nav & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))) {
            int previous = search.selected;
            if (nav & KEY_UP) --search.selected;
            else if (nav & KEY_DOWN) ++search.selected;
            else if (nav & KEY_LEFT) search.selected -= PAGE_ROWS;
            else search.selected += PAGE_ROWS;
            if (search.selected < 0) search.selected = 0;
            if (search.selected >= search.count) search.selected = search.count - 1;
            dirty = previous != search.selected;
        } else dirty = 0;
    }
    release_keys();
    return result;
}
