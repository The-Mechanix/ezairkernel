/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* A02: clip all drawing and font accesses to their buffers. */
/* Modified in the unofficial AIR A01 review (2026-11-22):
   match the tracked HZK12.h filename on case-sensitive systems. See AUDIT_A01.md. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <gba_base.h>
#include <gba_dma.h>
#include <string.h>

#include "ez_define.h"
#include "HZK12.h"
#include "asc126.h"
#include "ezkernel.h"
#include "draw.h"

int current_y = 1;
extern u8 pReadCache [MAX_pReadCache_size]EWRAM_BSS;
//******************************************************************************

void IWRAM_CODE Clear(u16 x, u16 y, u16 w, u16 h, u16 c, u8 isDrawDirect)
{
    if (x >= 240 || y >= 160 || !w || !h) return;
    u32 width = w > 240 - x ? 240 - x : w;
    u32 rows = h > 160 - y ? 160 - y : h;
    u16 *dst = (isDrawDirect ? VideoBuffer : Vcache) + 240 * y + x;
    /* DMA reads this aligned, materialized halfword repeatedly. This leaves a
       staged ROM, save or thumbnail in pReadCache intact when drawing to VRAM. */
    volatile u16 fill = c;
    if (width == 240) {
        width *= rows;
        rows = 1;
    }
    for (u32 i = 0; i < rows; i++) {
        DMA3COPY(&fill, dst + 240 * i, DMA_SRC_FIXED | DMA16 | width);
        while (REG_DMA3CNT & (1u << 31)) {}
    }
}
//******************************************************************************
void IWRAM_CODE ClearWithBG(u16* pbg,u16 x, u16 y, u16 w, u16 h, u8 isDrawDirect)
{
	if (x >= 240 || y >= 160 || !w || !h) return;
	u16 *p;
	u16 yi,ww,hh;
    
	if(isDrawDirect)
		p = VideoBuffer;
	else
		p = Vcache;

    hh = (y+h>160)?160:(y+h);
    ww  = (x+w>240)?(240-x):w;

	if (ww == 240) {
        dmaCopy(pbg + y * 240, p + y * 240, (hh - y) * 240 * 2);
        return;
    }
    for(yi=y; yi < hh; yi++)
		dmaCopy(pbg+yi*240+x,p+yi*240+x,ww*2);       
}
//******************************************************************************
void IWRAM_CODE DrawPic(u16 *GFX, u16 x, u16 y, u16 w, u16 h, u8 isTrans, u16 tcolor, u8 isDrawDirect)
{
	if (x >= 240 || y >= 160 || !w || !h) return;
	u16 *p,c;
	u16 xi,yi,ww,hh;

	if(isDrawDirect)
		p = VideoBuffer;
	else
		p = Vcache;
		
  hh = (y+h>160)?160:(y+h);
  ww  = (x+w>240)?(240-x):w;	
	
	if(isTrans)
	{
		for(yi=y; yi < hh; yi++)
			for(xi=x;xi<x+ww;xi++)
			{
				c = GFX[(yi-y)*w+(xi-x)];
				if(c!=tcolor)
					p[yi*240+xi] = c;
			}
	}
    else if (ww == 240 && w == 240)
    {
        dmaCopy(GFX, p + y * 240, (hh - y) * 240 * 2);
    }
	else
	{
		for(yi=y; yi < hh; yi++)
			dmaCopy(GFX+(yi-y)*w,p+yi*240+x,ww*2); 
	}
}
//---------------------------------------------------------------------------------
void DrawTextSurface(u16 *surface, unsigned stride, unsigned columns, unsigned rows,
                     const char *str, u16 len, u16 color)
{
    unsigned x = 0;
    u32 hi = 0, limit;
    if (!str) return;
    limit = len ? len : strlen(str);
    while (hi < limit && str[hi] && x < columns)
    {
        u8 c1 = (u8)str[hi++];
        const u8 *glyph;
        u32 width = 8, advance = 6;
        if (c1 < 0x80)
        {
            glyph = ASC_DATA + c1 * 12;
        }
        else
        {
            /* A clipped CP936 lead byte is not a separate glyph. */
            if (len && hi == limit && c1 >= 0x81 && c1 <= 0xfe) break;
            u8 c2 = hi < limit ? (u8)str[hi] : 0;
            u32 location = 0;
            int valid = ((c1 >= 0xA1 && c1 <= 0xA9) || (c1 >= 0xB0 && c1 <= 0xF7)) &&
                        c2 >= 0xA1 && c2 <= 0xFE;
            if (valid)
            {
                location = ((u32)(c1 < 0xB0 ? c1 - 0xA1 : 9 + c1 - 0xB0) * 94 + c2 - 0xA1) * 24;
                valid = location + 24 <= sizeof acHZK12;
            }
            if (valid)
            {
                hi++;
                width = 16;
                advance = 12;
                glyph = acHZK12 + location;
            }
            else
            {
                glyph = ASC_DATA + '?' * 12;
            }
        }
        for (u32 row = 0; row < 12 && row < rows; row++)
            for (u32 col = 0; col < width && x + col < columns; col++)
                if (glyph[row * (width / 8) + col / 8] & (0x80 >> (col & 7)))
                    surface[row * stride + x + col] = color;
        x += advance;
    }
}

void DrawHZText12(char *str, u16 len, u16 x, u16 y, u16 c, u8 isDrawDirect)
{
    if (x >= 240 || y >= 160) return;
    u16 *screen = isDrawDirect ? VideoBuffer : Vcache;
    DrawTextSurface(screen + y * 240 + x, 240, 240 - x, 160 - y, str, len, c);
}
//---------------------------------------------------------------------------------
void DEBUG_printf(const char *format, ...)
{
    char str[128];
    va_list va;
    va_start(va, format);
    //vasprintf(str, format, va);
    vsnprintf(str, sizeof str, format, va);
    va_end(va);

		if(current_y==1)
			{
				
				Clear(0, 0, 240, 160, 0x0000, 1);
			}

    DrawHZText12(str,0,0,current_y, RGB(31,31,31),1);
    
    //free(str);

    current_y += 12;
    if(current_y>150) 
    {
    	wait_btn();
    	current_y=1;
    }
}
//---------------------------------------------------------------------------------
void ShowbootProgress(char *str)
{
	u32 str_len = strlen(str);
	if (str_len > 40) str_len = 40; 	
	Clear(60,160-15,120,15,gl_color_cheat_black,1);	
	DrawHZText12(str,0,(240-str_len*6)/2,160-15,gl_color_text,1);	
}