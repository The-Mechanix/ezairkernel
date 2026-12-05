/* AIR A06. Called only with a validated, 128 KiB-aligned installed game block. */
#include <gba_interrupt.h>
#include "Ezcard_OP.h"
#include "ez_define.h"
#include "collection_image.h"

extern u32 gl_currentpage;

/* IWRAM can fetch a full ARM instruction per cycle. Rotate/add pairs
   and the extra registers avoid spilling hash state on each word. */
#if defined(__ARM_ARCH_4T__)
__attribute__((target("arm"), optimize("O2")))
#endif
void IWRAM_CODE AirHashNORBlock(uint32_t address, AirImageFingerprint *state)
{
    /* Game code and the OS share a banked window. Bound interrupt latency to
       4 KiB and always return to the OS bank before restoring interrupts. */
    uint32_t order = state->order;
    uint32_t mix = state->mix;
    u16 bank = (address >> 23) << 12;
    const volatile uint32_t *source =
        (const volatile uint32_t *)(FlashBase_S98 + (address & 0x7fffff));
    for (unsigned burst = 0; burst < 32; ++burst) {
        u16 ime = REG_IME;
        REG_IME = 0;
        SetRompage_MODE(bank, SYSTEM_MODE_OS);
        #pragma GCC unroll 2
        for (unsigned i = 0; i < 1024; ++i) {
            uint32_t word = *source++;
            order = (order ^ word) * 16777619u;
            mix = ((mix << 7) | (mix >> 25)) + word + order;
        }
        SetRompage_MODE(gl_currentpage, SYSTEM_MODE_OS);
        REG_IME = ime;
    }
    state->order = order;
    state->mix = mix;
}
