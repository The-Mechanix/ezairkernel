/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* Modified in the unofficial AIR A01 review (2026-11-22):
   return explicit format completion status. See AUDIT_A01.md. */
#ifndef AIR_NORFLASH_OP_H
#define AIR_NORFLASH_OP_H
#include <gba_base.h>

#include "ff.h"
//---------------------------------------------------------------
//void Chip_Reset();
int IWRAM_CODE AirEraseGameBlock(u32 address);
int AirStoreNorRemoval(void);
u32 FormatNor(void);
u32 Loadfile2NOR(TCHAR *filename, u32 NORaddress,u16 have_patch,u8 SAVEMODE);
u32 GetFileListFromNor(void);
/* A02: search is read-only; publish allocation only after complete source IO. */
u32 Find_NOR_space(u32 needsize);
struct FM_NOR_FILE_SECT;
int AirPublishNorGame(const struct FM_NOR_FILE_SECT *record);

void Check_NOR_flash(void);


typedef struct {
    u32 free_pages, largest_gap, slots, mode_b_index;
} AirNorSpace;
int AirNorNeedsRecovery(void);
void AirReadNorSpace(AirNorSpace *space, u8 *map);
u32 AirFindGameSpace(u32 bytes);
u32 AirLastNorRequestedSize(void);
u32 AirLastNorMismatchAddress(void);
int IWRAM_CODE AirProgramGameBlock(u32 address);
int IWRAM_CODE AirCommitModeBHeader(u16 header[96]);
#endif
