/* Unofficial AIR A03 (2026-11-23): full-kernel follow-up repairs; see REVIEW_A03.md. */
/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
#include <gba_base.h>

#include "ff.h"

enum
{
	EMax = 32
};
typedef struct SPatchInfo
{
	u32 iOffset;
	u32 iValue;
}SPatchInfo2;

extern FIL gfile;


extern const u32 AirResetBranch[], AirCheatCheck[], AirChainIRQ[];
extern void CHEAT_ReplaceIRQ_start(void);
extern void CHEAT_ReplaceIRQ_end(void);
extern void CHEAT_Return_address_L(void);
extern void Cheat_count(void);
extern void CHEAT(void);
extern void no_CHEAT_end(void);

extern void Modify_address_A(void);
extern void Fire_Emblem_B_patch_start(void);
extern void Fire_Emblem_B_patch_end(void);
extern void Modify_address_B(void);
extern void Fire_Emblem_iQue_patch_start(void);
extern void Fire_Emblem_iQue_patch_end(void);

extern u32 gl_cheat_count;


void GBApatch_Cleanrom_NOR(u32* address,u32 offset);
void GBApatch_NOR(u32* address,int filesize,u32 offset);
u32  Check_pat(TCHAR* gamefilename);
void Make_pat_file(char* filename);

u8 Check_mde_file(TCHAR* gamefilename);
u8 Make_mde_file(TCHAR* gamefilename,u8 Save_num);

void Patch_SpecialROM_sheepmode(void);
u32 use_internal_engine(u8 gamecode[]);
u32 Check_cheat_file(TCHAR *gamefilename);
void SetTrimSize(u8* buffer,u32 romsize,u32 iSize,u32 mode,BYTE saveMODE);
u32 Find_spend_address_SpecialROM(u32* Data);
void Patch_SpecialROM_TrimSize(void);
u32 Check_game_RTS_FAT(TCHAR *filename,u32 game_save_rts);
void IWRAM_CODE PatchInternal(u32* Data,int iSize,u32 offset);

void Patch_somegame(u32 *Data);
int AirValidateAddon(void);
int AirCheckAddonSlot(FIL *file, u32 filesize, u8 savemode);
int AirPatchOverflowed(void);
int AirPrepareNesPatch(FIL *file, u32 filesize);
int AirValidateEntry(u32 instruction, u32 filesize);
int AirResolveNesAddon(u32 filesize);
