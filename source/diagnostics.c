/* Read-only checks for the Air controller path, mounted volume and bundled
   compatibility image. None of these reads consume game SRAM or write NOR. */
#include <gba_base.h>
#include <gba_input.h>
#include <gba_systemcalls.h>
#include <stdio.h>
#include <string.h>
#include "ezkernel.h"
#include "Ezcard_OP.h"
#include "NORflash_OP.h"
#include "diskio.h"
#include "air_tools.h"
#include "air_theme.h"
#include "draw.h"

extern FATFS EZcardFs;
static int last_error = -1;

/* Use the same explanation in the popup and the diagnostic history.
   The longest entry fits the 24-character popup. */
const char *AirErrorText(unsigned error)
{
    static const char *const errors[] = {
        "Folder error", "Game file error", "Save folder or settings", "Save write failed",
        "Save read failed", "Save creation failed", "Game data error", "NOR verify failed",
        "NOR index mismatch", "Invalid game image", "Unsupported cartridge",
        "Cheat uses protected RAM", "Invalid cheat selection", "No safe space. Use Clean",
        [0x11]="Bad emulator save", [0x12]="SRAM readback failed",
        [0x13]="Save for other game", [0x15]="Installed. Avoid Mode B",
        [0x16]="Settings write failed"
    };
    return error < sizeof errors / sizeof errors[0] && errors[error] ? errors[error] : "Other error";
}

void AirRememberError(unsigned error)
{
    last_error = error;
}

/* Use the disk interface twice to avoid confirming a FatFs cache hit. */
static const char *read_volume_boot_sector(void)
{
    if (!EZcardFs.fs_type) return "No mounted volume";
    u8 *first = pReadCache + 1024;
    u8 *second = first + 512;
    if (disk_read(0, first, EZcardFs.volbase, 1) != RES_OK ||
        disk_read(0, second, EZcardFs.volbase, 1) != RES_OK) return "Sector read error";
    if (memcmp(first, second, 512)) return "Two reads differ";
    if (first[510] != 0x55 || first[511] != 0xaa) return "Boot signature missing";
    return "Boot sector reads match";
}

void AirDiagnostics(void)
{
    static const char *const types[] = {"None", "FAT12", "FAT16", "FAT32", "exFAT"};
    const char *disk_status_text = "Press A to test";
    const char *image_status = "Unchecked";
    u16 fpga = Read_FPGA_ver();
    char line[40];
    for (;;) {
        Clear(0, 0, 240, 160, AIR_UI_BG, 1);
        DrawHZText12("AIR DIAGNOSTICS", 0, 5, 3, AIR_UI_ACCENT, 1);
        snprintf(line, sizeof line, "Kernel A08.6 / 1.06    FPGA FW %u", fpga & 255);
        DrawHZText12(line, 38, 5, 22, AIR_UI_TEXT, 1);
        snprintf(line, sizeof line, "FPGA register 0x%04X", (unsigned)fpga);
        DrawHZText12(line, 38, 5, 36, AIR_UI_MUTED, 1);
        snprintf(line, sizeof line, "SD %s   %u sectors/cluster",
                 EZcardFs.fs_type < 5 ? types[EZcardFs.fs_type] : "Unknown", (unsigned)EZcardFs.csize);
        DrawHZText12(line, 38, 5, 51, AIR_UI_TEXT, 1);
        DrawHZText12((char *)disk_status_text, 38, 5, 65, AIR_UI_MUTED, 1);
        snprintf(line, sizeof line, "Bundled FPGA image  %s", image_status);
        DrawHZText12(line, 38, 5, 80, AIR_UI_TEXT, 1);
        u32 mismatch = AirLastNorMismatchAddress();
        if (mismatch) snprintf(line, sizeof line, "Last verify failure at 0x%08lX", (unsigned long)mismatch);
        else strcpy(line, "NOR readback failures this boot: 0");
        DrawHZText12(line, 38, 5, 95, AIR_UI_TEXT, 1);
        snprintf(line, sizeof line, "Last error  %s",
                 last_error < 0 ? "None" : AirErrorText((unsigned)last_error));
        DrawHZText12(line, 38, 5, 110, AIR_UI_MUTED, 1);
        DrawHZText12("A Run read checks   B Back", 0, 5, 144, AIR_UI_TEXT, 1);
        unsigned down;
        do {
            VBlankIntrWait();
            scanKeys();
            down = keysDown();
        } while (!(down & (KEY_A | KEY_B)));
        if (down & KEY_B) return;
        fpga = Read_FPGA_ver();
        disk_status_text = read_volume_boot_sector();
        image_status = crc32(LX16_newomega_top_bin_address, LX16_newomega_top_bin_size) ==
                       LX16_FW_crc32 ? "CRC passes" : "CRC FAIL";
    }
}
