#include <gba_base.h>


extern int current_y;
void Clear(u16 x, u16 y, u16 w, u16 h, u16 c, u8 isDrawDirect);
void ClearWithBG(u16* pbg,u16 x, u16 y, u16 w, u16 h, u8 isDrawDirect);
void DrawPic(u16 *GFX, u16 x, u16 y, u16 w, u16 h, u8 isTrans, u16 tcolor, u8 isDrawDirect);
void DrawHZText12(char *str, u16 len, u16 x, u16 y, u16 c, u8 isDrawDirect);
void DrawTextSurface(u16 *surface, unsigned stride, unsigned columns, unsigned rows,
                     const char *str, u16 len, u16 color);
void RestoreClockBackdrop(u16 *background, unsigned top, unsigned x, unsigned y, unsigned width);
void DrawClockText(const u16 *background, unsigned x, unsigned y, unsigned width,
                   const char *text, unsigned focus_start, unsigned focus_width);
void DEBUG_printf(const char *format, ...);
void ShowbootProgress(char *str);
extern void wait_btn(void);