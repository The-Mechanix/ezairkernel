/* Compose a complete clock before replacing any visible pixels in mode 3. */
#include <gba_base.h>
#include <gba_dma.h>
#include <gba_video.h>
#include <gba_systemcalls.h>
#include "ez_define.h"
#include "draw.h"

enum { clock_rows = 13 };

/* Restore even a full page around a live clock without exposing its blank artwork. */
void RestoreClockBackdrop(u16 *background, unsigned top, unsigned x, unsigned y, unsigned width)
{
    if (top > y || y > 160 - clock_rows || !width || width > 240 || x > 240 - width) return;
    ClearWithBG(background, 0, top, 240, y - top, 1);
    ClearWithBG(background, 0, y, x, clock_rows, 1);
    ClearWithBG(background, x + width, y, 240 - x - width, clock_rows, 1);
    ClearWithBG(background, 0, y + clock_rows, 240, 160 - y - clock_rows, 1);
}

void DrawClockText(const u16 *background, unsigned x, unsigned y, unsigned width,
                   const char *text, unsigned focus_start, unsigned focus_width)
{
    if (!width || width > AIR_SETTINGS_CLOCK_WIDTH || x > 240 - width || y > 160 - clock_rows ||
        focus_start > width || focus_width > width - focus_start) return;
    u16 pixels[clock_rows * width];
    unsigned origin = 240 * y + x;
    for (unsigned row = 0; row < clock_rows; ++row) {
        u16 *line = pixels + row * width;
        dmaCopy(background + origin + row * 240, line, width * sizeof *line);
        for (unsigned i = 0; i < focus_width; ++i)
            line[focus_start + i] = gl_color_btn_clean;
    }
    DrawTextSurface(pixels, width, width, clock_rows, text, 0, gl_color_text);

    /* Allow at least 16 scanlines before active display. Even the larger
       settings band is only 1,794 halfwords in 13 immediate DMA transfers. */
    unsigned scanline = REG_VCOUNT;
    if (scanline < 160 || scanline > 211) VBlankIntrWait();
    for (unsigned row = 0; row < clock_rows; ++row)
        dmaCopy(pixels + row * width, VideoBuffer + origin + row * 240, width * sizeof *pixels);
}
