#ifndef AIR_FILE_UTILS_H
#define AIR_FILE_UTILS_H

#include <stddef.h>

/* The on-cart game records reserve 100 bytes including the terminator. */
#define AIR_FILENAME_CAPACITY 100

/* Save kinds in the NOR index. 0..3 keep the vendor/A06 meaning. */
enum { AIR_SATORU = 4, AIR_SATORU_RAW, AIR_POCKETNES };

/* Internal load result. A media or directory fault never counts as absent. */
#define AIR_SAVE_ABSENT 0x14u

static inline unsigned AirInstallKind(unsigned file_type)
{
    if (!file_type) return 0;
    return file_type == 3 ? AIR_POCKETNES : AIR_SATORU;
}

static inline const char *AirSaveSuffix(unsigned kind)
{
    if (kind == AIR_SATORU || kind == AIR_SATORU_RAW) return "ssv";
    if (kind == AIR_POCKETNES) return "nsv";
    return kind ? "esv" : "sav";
}

size_t AirBoundedLength(const char *text, size_t capacity);
int AirHasExtension(const char *name, const char *extension);
int AirReplaceExtension(char *dest, size_t capacity,
                        const char *source, const char *extension);
int AirJoinPath(char *dest, size_t capacity,
                const char *directory, const char *leaf);
int AirIsFileSelection(size_t selected, size_t folders, size_t files);

#endif
