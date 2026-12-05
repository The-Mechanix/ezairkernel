#include "file_utils.h"
#include <string.h>

size_t AirBoundedLength(const char *text, size_t capacity)
{
    size_t length = 0;
    if (!text) return capacity;
    while (length < capacity && text[length]) ++length;
    return length;
}

static unsigned char AsciiLower(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

int AirHasExtension(const char *name, const char *extension)
{
    size_t length = AirBoundedLength(name, AIR_FILENAME_CAPACITY);
    size_t ext_length = strlen(extension);
    size_t i;
    if (length == AIR_FILENAME_CAPACITY || length <= ext_length + 1)
        return 0;
    if (name[length - ext_length - 1] != '.') return 0;
    for (i = 0; i < ext_length; ++i)
        if (AsciiLower((unsigned char)name[length - ext_length + i]) !=
            AsciiLower((unsigned char)extension[i])) return 0;
    return 1;
}

int AirReplaceExtension(char *dest, size_t capacity,
                        const char *source, const char *extension)
{
    size_t length = AirBoundedLength(source, AIR_FILENAME_CAPACITY);
    size_t ext_length = strlen(extension);
    size_t prefix = length;
    if (!dest || !capacity || length == AIR_FILENAME_CAPACITY) return 0;
    while (prefix && source[prefix - 1] != '.') --prefix;
    if (prefix <= 1 || prefix == length || prefix >= capacity ||
        ext_length >= capacity - prefix) return 0;
    /* All validation precedes writes; overlapping source/destination is OK. */
    memmove(dest, source, prefix);
    memcpy(dest + prefix, extension, ext_length + 1);
    return 1;
}

int AirJoinPath(char *dest, size_t capacity,
                const char *directory, const char *leaf)
{
    size_t dir_length = AirBoundedLength(directory, capacity);
    size_t leaf_length = AirBoundedLength(leaf, AIR_FILENAME_CAPACITY);
    size_t separator;
    if (!dest || !dir_length || dir_length == capacity || !leaf_length ||
        leaf_length == AIR_FILENAME_CAPACITY) return 0;
    separator = directory[dir_length - 1] != '/';
    if (separator >= capacity - dir_length ||
        leaf_length >= capacity - dir_length - separator) return 0;
    memmove(dest, directory, dir_length);
    if (separator) dest[dir_length++] = '/';
    memcpy(dest + dir_length, leaf, leaf_length + 1);
    return 1;
}

int AirIsFileSelection(size_t selected, size_t folders, size_t files)
{
    return selected >= folders && selected - folders < files;
}
