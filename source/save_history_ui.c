/* Unofficial AIR A06. The restore screen operates on SD saves only. */
#include <gba_systemcalls.h>
#include <gba_input.h>
#include <stdio.h>

#include "ff.h"
#include "file_utils.h"
#include "save_history.h"
#include "ez_define.h"
#include "draw.h"
#include "air_theme.h"
#include "air_profile.h"

static void History_title(char *name)
{
    Clear(0, 0, 240, 160, AIR_UI_BG, 1);
    Clear(0, 0, 240, 20, AIR_UI_PANEL, 1);
    Clear(0, 19, 240, 2, AIR_UI_ACCENT, 1);
    DrawHZText12("SAVE HISTORY", 0, 8, 4, AIR_UI_TEXT, 1);
    DrawHZText12(name, 36, 8, 25, AIR_UI_TEXT, 1);
}

static void History_message(char *message)
{
    DrawHZText12(message, 0, 8, 77, AIR_UI_TEXT, 1);
    DrawHZText12("B  Back", 0, 8, 143, AIR_UI_MUTED, 1);
    wait_btn();
}

static void Version_label(char *line, size_t capacity, const AirSaveVersion *version,
                          unsigned rank)
{
    unsigned date = version->date, time = version->time;
    snprintf(line, capacity, "%u  %04u-%02u-%02u %02u:%02u  %lu B",
             rank + 1, 1980 + (date >> 9), (date >> 5) & 15, date & 31,
             time >> 11, (time >> 5) & 63, (unsigned long)version->bytes);
}

static void Browse_versions(char *name, AirSaveVersion *versions, unsigned count,
                            const char *rom, int emulated, const char *directory, unsigned nor_index)
{
    unsigned selected = 0;
    int confirm = 0, redraw = 1;
    char line[40];
    for(;;) {
        if(redraw) {
            History_title(name);
            if(confirm) {
                DrawHZText12("Restore this version to the SD save?", 0, 8, 49, AIR_UI_TEXT, 1);
                Version_label(line, sizeof line, &versions[selected], selected);
                DrawHZText12(line, 0, 8, 70, AIR_UI_ACCENT, 1);
                DrawHZText12("A copy of your current save is kept.", 0, 8, 93, AIR_UI_MUTED, 1);
                DrawHZText12("A  Restore         B  Cancel", 0, 8, 143, AIR_UI_TEXT, 1);
            } else {
                DrawHZText12("Previous saves, newest first", 0, 8, 44, AIR_UI_MUTED, 1);
                for(unsigned i = 0; i < count; ++i) {
                    unsigned y = 62 + i * 21;
                    if(i == selected) Clear(6, y - 2, 228, 17, AIR_UI_FOCUS, 1);
                    Version_label(line, sizeof line, &versions[i], i);
                    DrawHZText12(line, 0, 11, y, AIR_UI_TEXT, 1);
                }
                DrawHZText12("Up/Down    A  Select    B  Back", 0, 8, 143, AIR_UI_MUTED, 1);
            }
            redraw = 0;
        }
        VBlankIntrWait();
        scanKeys();
        u16 key = keysDown();
        if(key & KEY_B) {
            if(!confirm) return;
            confirm = 0;
        } else if(!confirm && (key & (KEY_UP | KEY_DOWN))) {
            if(key & KEY_UP) selected = selected ? selected - 1 : count - 1;
            else selected = (selected + 1) % count;
        } else if(key & KEY_A) {
            if(!confirm) confirm = 1;
            else {
                if(!(directory ? AirAllowInstallSave(directory, rom, emulated) : AirAllowNorSave(nor_index)))
                    return;
                History_title(name);
                /* The collision prompt may inspect its own SD directories. */
                if(f_chdir(SAVER_FOLDER) == FR_OK && AirHistoryRestore(name, versions[selected].slot)) {
                    DrawHZText12("Launch in Mode A to load this save.", 0, 8, 98, AIR_UI_MUTED, 1);
                    History_message("Restored the SD save.");
                } else History_message("Restore failed. Check the SD save.");
                return;
            }
        } else continue;
        redraw = 1;
    }
}

void AirSaveHistory(const char *rom_filename, int is_emu, const char *directory, unsigned nor_index)
{
    char name[AIR_FILENAME_CAPACITY];
    AirSaveVersion versions[AIR_HISTORY_SLOTS];
    if(!AirReplaceExtension(name, sizeof name, rom_filename, AirSaveSuffix(is_emu))) {
        History_title("Invalid filename");
        History_message("Cannot identify the save.");
        return;
    }
    History_title(name);
    FRESULT result = f_chdir(SAVER_FOLDER);
    int count = result == FR_OK ? AirHistoryList(name, versions) : -1;
    if(count > 0) Browse_versions(name, versions, (unsigned)count, rom_filename, is_emu, directory, nor_index);
    else History_message(count == 0 || result == FR_NO_PATH ? "No previous saves yet." : "Cannot read save history.");
}
