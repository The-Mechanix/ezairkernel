#ifndef AIR_EMU_ROM_H
#define AIR_EMU_ROM_H

#include <stdint.h>
#include <string.h>
#include "file_utils.h"

/* LoadEMU2NOR reads two sectors before erasing anything. These bytes become
   the beginning of the installed ROM, so checks need no second SD read. */
#define AIR_EMU_HEADER_BYTES 1024u
#define AIR_EMU_INVALID 6
#define AIR_EMU_UNSUPPORTED 7

/* Match the emulators' own 128-word save identifier. Game data begins
   after any GB copier prefix. PocketNES includes any trainer in the sum.
   This is a format compatibility check, not a hash of the whole ROM. */
static inline uint32_t AirEmuSaveID(const uint8_t *game, unsigned kind)
{
    const uint8_t *p = game + (kind == AIR_POCKETNES ? 16 : 0);
    uint32_t sum = 0;
    for (unsigned i = 0; i < 128; ++i, p += 128) {
        sum += p[0] | (uint32_t)p[1] << 8 |
            (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    }
    return sum;
}

static inline int AirCheckNesRom(const uint8_t *h, uint32_t bytes)
{
    /* mappertbl from PocketNES cart.s. An unknown ID otherwise silently
       selects mapper 0. The core uses byte-sized PRG and CHR page counts. */
    static const uint8_t mappers[] = {
        0,1,2,3,4,5,7,9,10,11,15,16,17,18,19,21,22,23,24,25,26,30,
        32,33,34,40,42,64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,
        79,80,85,86,87,88,92,93,94,97,99,105,118,119,140,151,152,158,
        163,178,180,184,187,206,218,228,232,245,249,252,254
    };
    if (memcmp(h, "NES\032", 4)) return AIR_EMU_INVALID;
    if (!memcmp(h + 12, "AP33", 4)) return AIR_EMU_UNSUPPORTED;

    unsigned flags = h[7];
    int nes2 = (flags & 0x0c) == 8;
    if (nes2) {
        /* PocketNES uses only the low byte of the mapper and ROM sizes. */
        if ((h[8] & 15) || h[9]) return AIR_EMU_UNSUPPORTED;
    } else if (flags & 0x0e) {
        /* PocketNES ignores junk such as DiskDude! in old iNES headers. */
        flags = 0;
    }
    uint32_t need = 16u + ((h[6] & 4) ? 512u : 0u) +
        (uint32_t)h[4] * 16384u + (uint32_t)h[5] * 8192u;
    if (!h[4] || bytes < need) return AIR_EMU_INVALID;
    /* The core rounds CHR pages upward to a power of two. 256 wraps to 0. */
    if (h[5] > 128) return AIR_EMU_UNSUPPORTED;
    unsigned mapper = (h[6] >> 4) | (flags & 0xf0);
    return memchr(mappers, mapper, sizeof mappers) ? 0 : AIR_EMU_UNSUPPORTED;
}

static inline int AirGBLogo(const uint8_t *h)
{
    /* The first four logo bytes identify standard and copier-prefixed ROMs. */
    return memcmp(h + 0x104, "\xce\xed\x66\x66", 4) == 0;
}

static inline int AirGBSachen(const uint8_t *h)
{
    return !AirGBLogo(h) &&
        ((h[0x104] == 0xce && h[0x144] == 0xed && h[0x114] == 0x66) ||
         (h[0x184] == 0xce && h[0x1c4] == 0xed && h[0x194] == 0x66) ||
         !memcmp(h + 0x104, "\x7c\xe7\xc0\x00", 4));
}

static inline int AirGBUsesRawSave(const uint8_t *h)
{
    /* Japanese Pokémon Crystal uses all 64 KiB of SRAM for MBC30. */
    return (h[0x147] == 0x10 || h[0x147] == 0x13) && h[0x149] == 5;
}

static inline int AirGBHeaderChecksum(const uint8_t *h)
{
    uint8_t sum = 0;
    for (unsigned i = 0x134; i < 0x14d; ++i) sum -= h[i] + 1;
    return sum == h[0x14d];
}

static inline int AirCheckGbRom(const uint8_t *h, uint32_t bytes)
{
    uint8_t type = h[0x147], size = h[0x148], ram = h[0x149];
    if (bytes > 0x800000 || !memcmp(h, "TRIM", 4)) return AIR_EMU_UNSUPPORTED;
    int rocket = (type == 0x97 || type == 0x99) &&
        !memcmp(h + 0x104, "\x11\x23\xf1\x1e\x01\x22\xf0\x00", 8);
    if (!AirGBLogo(h)) {
        /* Satoru understands these nonstandard logos. A valid checksum
           also permits logo-free homebrew in its single-ROM build. */
        if (AirGBSachen(h)) {
            /* Don't let a scrambled header select MBC30's raw save mode. */
            if (AirGBUsesRawSave(h)) return AIR_EMU_UNSUPPORTED;
            return bytes >= 32768 && bytes <= 0x100000 && !(bytes & 16383)
                ? 0 : AIR_EMU_INVALID;
        }
        int low_logo = type <= 3 && !memcmp(h + 0x84, "\xce\xed\x66\x66", 4) &&
            !memcmp(h + 0xb4, h + 0x134, 4);
        if (!rocket && !low_logo && !AirGBHeaderChecksum(h)) return AIR_EMU_INVALID;
    }
    int standard = type <= 3 || type == 5 || type == 6 || type == 8 || type == 9 ||
        (type >= 0x0b && type <= 0x0d) || (type >= 0x0f && type <= 0x13) ||
        (type >= 0x15 && type <= 0x17) || (type >= 0x19 && type <= 0x1e) ||
        type == 0x20 || type == 0x22 || type >= 0xfc;
    if (!standard && !rocket) {
        /* Unlicensed carts with an unreadable type: Satoru uses MBC5,
           the actual image size and no cart RAM. */
        return bytes >= 32768 && bytes <= 0x400000 && !(bytes & 16383)
            ? 0 : AIR_EMU_INVALID;
    }
    if (size > 8 || (size == 8 && (type < 0x19 || type > 0x1e)))
        return AIR_EMU_UNSUPPORTED;
    if (bytes < (32768u << size) &&
        !(type == 0 && size == 0 && bytes == 16384)) return AIR_EMU_INVALID;

    /* Never mistake 64/128 KiB RAM for an aliased smaller save. MBC2,
       Satoru's MBC7 and TAMA5 override the header's RAM-size field. */
    if (ram > 3 && type != 5 && type != 6 &&
        type != 0x22 && type != 0xfd && !AirGBUsesRawSave(h))
        return AIR_EMU_UNSUPPORTED;
    return 0;
}

static inline int AirCheckEmuRom(const uint8_t *header, uint32_t bytes,
                                 unsigned type, uint32_t *skip)
{
    *skip = 0;
    if (bytes < AIR_EMU_HEADER_BYTES || type < 1 || type > 3) return AIR_EMU_INVALID;
    if (type == 3) return AirCheckNesRom(header, bytes);
    if (!AirGBLogo(header) && AirGBLogo(header + 512)) *skip = 512;
    return AirCheckGbRom(header + *skip, bytes - *skip);
}

#endif
