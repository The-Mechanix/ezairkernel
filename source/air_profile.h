#ifndef AIR_PROFILE_H
#define AIR_PROFILE_H

#include <stdint.h>

/* Menu defaults. A value of 6 imports the existing vendor .mde save choice.
   Reset and cheats use 0=global setting, 1=off, 2=on. */
typedef struct {
    uint8_t addon, save, reset, cheats;
} AirProfile;

/* The cores read these four display defaults from their NOR image. */
typedef struct {
    uint8_t scale, effect, palette, gamma;
} AirEmuProfile;

int AirReadEmuProfile(const char *dir, const char *name, AirEmuProfile *value);

#define AIR_PROFILE_LEGACY 6u
#define AIR_INSTALL_CANCELED 8u

/* Compare NUL-terminated names with the mounted FatFs CP936 case rules. */
int AirValidGamePath(const char *directory, const char *name);
int AirFatNameEqual(const char *a, const char *b);
int AirReadProfile(const char *directory, const char *filename, AirProfile *profile);
int AirWriteProfile(const char *directory, const char *filename, const AirProfile *profile);
int AirEditProfile(const char *directory, const char *filename);
int AirAllowInstallSave(const char *directory, const char *filename, int emulated);
/* Both installers check capacity and ownership against the same fresh
   NOR index. Keep the open ROM, working directory and pReadCache intact. */
int AirConfirmInstallSave(const char *directory, const char *filename, int emulated);
int AirAllowNorSave(unsigned index);

static inline unsigned AirProfileFlag(uint8_t value, unsigned global)
{
    return value ? value == 2 : global == 1;
}

#endif
