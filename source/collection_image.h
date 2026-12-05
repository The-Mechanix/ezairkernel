#ifndef AIR_COLLECTION_IMAGE_H
#define AIR_COLLECTION_IMAGE_H
#include <stdint.h>

typedef struct {
    uint32_t order;
    uint32_t mix;
} AirImageFingerprint;

void AirHashNORBlock(uint32_t address, AirImageFingerprint *state);
#endif
