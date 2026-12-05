/* Unofficial AIR A05 (2026-11-23): cross-system review; see REVIEW_A05.md. */
/* Unofficial AIR A04 (2026-11-23): ROM flow, addon and emulator follow-up; see REVIEW_A04.md. */
/* Unofficial AIR A03 (2026-11-23): full-kernel follow-up repairs; see REVIEW_A03.md. */
/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
#include <gba_systemcalls.h>
#include <stdio.h>
#include <stdlib.h>
#include <gba_base.h>
#include <gba_input.h>

#include "ez_define.h"
#include "lang.h"
#include "ezkernel.h"
#include "RTC.h"
#include "draw.h"
#include "air_theme.h"
#include "Ezcard_OP.h"



extern u16 gl_select_lang;
u16 Rev;
//---------------------------------------------------------------------------------
void Show_ver(void)
{
	char msg[20];
	char *ver="K:1.06";
	u16 FPGAver = Read_FPGA_ver();
	sprintf(msg,"FW:%d %s",FPGAver&0xFF,ver);
	DrawHZText12(msg,0,160,3, gl_color_text,1);	
	Rev = FPGAver & 0xF000;
}
//---------------------------------------------------------------------------------

void Show_help_window(void)
{
    const int english = gl_select_lang == 0xE1E1;
    const char *const keys[] = {"START", "SELECT", "L + A", "L + START", "L + R + START", "L + R + SELECT"};
    char *const actions[] = {
        english ? "Library tools" : "游戏工具", gl_SELECT_help, gl_L_A_help, gl_LSTART_help,
        gl_LRSTART_help, gl_LRSELECT_help
    };
    Show_ver();
    for (u32 row = 0; row < 6; row++) {
        u32 y = 21 + row * 13;
        DrawHZText12((char *)keys[row], 14, 4, y, AIR_UI_ACCENT, 1);
        DrawHZText12(actions[row], 20, 94, y, gl_color_text, 1);
    }
    DrawPic(english ? gImage_English_manual : gImage_Chinese_manual, 170, 90, 70, 70, 0, 0, 1);
    DrawHZText12(english ? "Mode B" : "模式 B", 24, 4, 104, AIR_UI_ACCENT, 1);
    DrawHZText12(english ? "Back up in Mode A first." : "切换前先在模式 A 备份存档。", 26, 4, 117, gl_color_text, 1);
    while (1) {
        VBlankIntrWait();
        scanKeys();
        if (keysUp() & (KEY_L | KEY_B)) return;
    }
}
