#ifndef AIR_SAVE_HISTORY_H
#define AIR_SAVE_HISTORY_H

#define AIR_HISTORY_SLOTS 3
#define AIR_SAVE_CANCEL 0xff

typedef enum { SAVE_FROM_CACHE, SAVE_BLANK, SAVE_RESTORE, SAVE_IMPORT } AirSaveOperation;

typedef struct {
    unsigned bytes;
    unsigned short date, time;
    unsigned char slot;
} AirSaveVersion;

/* Storage operations expect /SAVER as cwd. Slot 0 holds the newest revision. */
int AirSaveReady(void);
int AirHistoryList(char *save_name, AirSaveVersion versions[AIR_HISTORY_SLOTS]);
int AirHistoryRestore(char *save_name, unsigned slot);
void AirSaveHistory(const char *rom_filename, int is_emu, const char *directory, unsigned nor_index);

#endif
