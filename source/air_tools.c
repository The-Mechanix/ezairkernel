#include <gba_base.h>
#include <gba_input.h>
#include <gba_systemcalls.h>
#include "ezkernel.h"
#include "draw.h"
#include "air_theme.h"
#include "air_tools.h"
#include "game_search.h"
#include "collections.h"
#include "save_history.h"
#include "air_profile.h"
#include "sd_favorites.h"
#include "file_utils.h"

extern FM_FILE_FS pFilename_buffer[MAX_files];
extern u32 folder_total, game_total_SD, game_total_NOR;
extern TCHAR currentpath[MAX_path_len];
extern u32 Check_file_type(TCHAR *name);
extern void Show_NOR_fat_use(void);

typedef enum { SEARCH, FAVORITES, RECENT, TOGGLE, HISTORY, PROFILE, SPACE, DIAGNOSTICS } Tool;
static const char *const labels[] = {"Search and filters", "Favorites", "Recently played", "Toggle favorite",
                                     "Save history and restore", "Per-game settings", "NOR space", "Diagnostics"};

void AirToolsMessage(const char *text)
{
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    DrawHZText12((char *)text, 38, 5, 62, AIR_UI_TEXT, 1);
    DrawHZText12("B Back", 0, 5, 143, AIR_UI_MUTED, 1);
    wait_btn();
}

static void draw_tools(const Tool *items, unsigned count, unsigned cursor, int installed)
{
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    DrawHZText12(installed ? "INSTALLED GAMES" : "SD CARD", 0, 6, 4, AIR_UI_ACCENT, 1);
    for (unsigned i = 0; i < count; ++i) {
        unsigned y = 22 + i * 15;
        if (i == cursor) Clear(3, y, 234, 14, AIR_UI_FOCUS, 1);
        DrawHZText12((char *)labels[items[i]], 37, 8, y, AIR_UI_TEXT, 1);
    }
    DrawHZText12("A Select    B Back", 0, 6, 145, AIR_UI_MUTED, 1);
}

int AirToolsOpen(int installed, unsigned row, char *directory, char *filename)
{
    Tool items[8];
    unsigned count = 0, cursor = 0;
    char *name = NULL;
    if (installed && game_total_NOR <= MAX_NOR && row < game_total_NOR)
        name = pNorFS[row].filename;
    if (!installed && game_total_SD <= MAX_files && folder_total <= MAX_folder && AirIsFileSelection(row, folder_total, game_total_SD))
        name = pFilename_buffer[row - folder_total].filename;
    unsigned kind = name ? Check_file_type(name) : 0xff;
    items[count++] = SEARCH;
    items[count++] = FAVORITES;
    if (installed) items[count++] = RECENT;
    if (kind != 0xff) {
        items[count++] = TOGGLE;
        items[count++] = HISTORY;
        if (!installed) items[count++] = PROFILE;
    }
    if (installed) items[count++] = SPACE;
    items[count++] = DIAGNOSTICS;
    draw_tools(items, count, cursor, installed);
    for (;;) {
        VBlankIntrWait();
        scanKeys();
        unsigned down = keysDown(), repeat = keysDownRepeat();
        if (down & KEY_B) return -1;
        if (down & KEY_A) break;
        if ((repeat & KEY_UP) && cursor) --cursor;
        else if ((repeat & KEY_DOWN) && cursor + 1 < count) ++cursor;
        else continue;
        draw_tools(items, count, cursor, installed);
    }
    switch (items[cursor]) {
    case SEARCH: return AirSearchGames(installed);
    case FAVORITES:
        if (installed) return AirCollectionsPick(0);
        return AirSdFavoritePick(directory, filename) ? AIR_TOOLS_BOOKMARK : -1;
    case RECENT: return AirCollectionsPick(1);
    case TOGGLE: {
        int result = installed ? AirFavoriteToggle(row) : AirSdFavoriteToggle(currentpath, name);
        AirToolsMessage(result == 1 ? "Favorite added" : result == 0 ? "Favorite removed" :
                        result == -2 ? "Favorite list is full" : "Could not change favorite");
        break;
    }
    case HISTORY:
        AirSaveHistory(name, installed ? pNorFS[row].reserved1 : AirInstallKind(kind),
                       installed ? NULL : currentpath, row);
        break;
    case PROFILE: AirEditProfile(currentpath, name); break;
    case SPACE: Show_NOR_fat_use(); break;
    case DIAGNOSTICS: AirDiagnostics(); break;
    }
    return -1;
}
