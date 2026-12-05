/* Unofficial AIR A05 (2026-11-23): cross-system review; see REVIEW_A05.md. */
/* Unofficial AIR A04 (2026-11-23): ROM flow, addon and emulator follow-up; see REVIEW_A04.md. */
/* Unofficial AIR A03 (2026-11-23): full-kernel follow-up repairs; see REVIEW_A03.md. */
/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* Modified in the unofficial AIR A01 review (2026-11-22):
   bound save-mode metadata names and reads. See AUDIT_A01.md. */
#include <stdio.h>
#include <stdlib.h>
#include <gba_base.h>
#include <string.h>
#include <gba_dma.h>

#include "ez_define.h"
#include "draw.h"
#include "GBApatch.h"
#include "file_utils.h"
#include "gba_nes_patch.h"
#include "ezkernel.h"
#include "reset_table.h"
#include "lang.h"
#include "showcht.h"
#include "Ezcard_OP.h"



u32 windows_offset;
u32 is_NORpatch;
u32 g_Offset;
u32 is_Nes;
u32 Nes_index;
u32 Nes_index_17_patch;
static u32 Nes_needs_vram_patch;
static u32 Nes_prepared_pointer, Nes_prepared_vram_patch;
u32 iTrimSize;
u32 EA_offset;

u32 w_reset_on;
u32 w_rts_on;
u32 w_sleep_on;
u32 w_cheat_on;

SPatchInfo2 iPatchInfo2[EMax];
u32 iCount2;
static u8 patch_overflow;

#define sizeofa(array) (sizeof(array)/sizeof(array[0]))
extern u32 FAT_table_buffer[FAT_table_size/4]EWRAM_BSS;

u32 spend_address;
//------------------------------------------------------------------
void Write(u32 romaddress, const u8* buffer, u32 size)
{
    u32 skip = 0, local;
    if (!is_NORpatch || !buffer || !size) return;
    /* Copy the intersection, including patches crossing a 128 KiB window. */
    if (romaddress < windows_offset) {
        skip = windows_offset - romaddress;
        if (skip >= size) return;
        romaddress = windows_offset;
    }
    local = romaddress - windows_offset;
    if (local >= MAX_pReadCache_size) return;
    size -= skip;
    if (size > MAX_pReadCache_size - local) size = MAX_pReadCache_size - local;
    memcpy(pReadCache + local, buffer + skip, size);
}
//------------------------------------------------------------------
bool IWRAM_CODE PatchDragonBallZ(u32 *Data)
{
  bool res=false;
	const u32 game_codes_DragonBallZ[]=
	{
	  0x45464c42, //2 Games in 1 - Dragon Ball Z - The Legacy of Goku I & II (USA).gba
	  0x50474c41, //Dragon Ball Z - The Legacy of Goku (Europe) (En,Fr,De,Es,It).gba
	  0x45474c41, //Dragon Ball Z - The Legacy of Goku (USA).gba
	  0x50464c41, //Dragon Ball Z - The Legacy of Goku II (Europe) (En,Fr,De,Es,It).gba
	  0x45464c41, //Dragon Ball Z - The Legacy of Goku II (USA).gba
	  0x4a464c41,  //Dragon Ball Z - The Legacy of Goku II International (Japan).gba

	  0x45593241   //1928 - Top Gun - Combat Zones(US).gba
	  
	};
  const u32 patch_1_offsets[]=
  {
    0x033C,
    0x0340,
    0x0356,
    0x035A,
    0x035E,
    0x0384,
    0x0388,
    0x494C,
    0x4950,
    0x4978,
    0x497C,
    0x998E,
    0x9992
  };
  const u32 patch_2_offsets[]=
  {
    0x356,
    0x35e,
    0x37e,
    0x382
  };
  s32 index_DragonBallZ=-1;
  for(u32 ii=0;ii<sizeofa(game_codes_DragonBallZ);ii++)
  {
    if( *(u32*)GAMECODE==game_codes_DragonBallZ[ii])
    {
      index_DragonBallZ=ii;
      break;
    }
  }
  if( index_DragonBallZ!=-1)
  {
    u16 patch=0;
    res=true;
    switch( index_DragonBallZ)
    {
      case 0: //2in1 us
        for(u32 ii=0;ii<sizeofa(patch_2_offsets);ii++)
        {
          Write(patch_2_offsets[ii]+0x40000,(u8*)&patch,sizeof(patch));
        }
        patch=0x1001;
        Write(0xbb9016,(u8*)&patch,sizeof(patch));
        break;
      case 1: //I eu
        patch=0x46c0;
        for(u32 ii=0;ii<sizeofa(patch_1_offsets);ii++)
        {
          Write(patch_1_offsets[ii],(u8*)&patch,sizeof(patch));
        }
        break;
      case 2: //I us
        for(u32 ii=0;ii<sizeofa(patch_2_offsets);ii++)
        {
          Write(patch_2_offsets[ii],(u8*)&patch,sizeof(patch));
        }
        break;
      case 3: //II eu
        patch=0x1001;
        Write(0x6f42b2,(u8*)&patch,sizeof(patch));
        break;
      case 4: //II us
        patch=0x1001;
        Write(0x3b8e9e,(u8*)&patch,sizeof(patch));
        break;
      case 5: //II jp
        patch=0x1001;
        Write(0x3fc8f6,(u8*)&patch,sizeof(patch));
        break;
      case 6: //1928 - Top Gun - Combat Zones(US).gba
    	patch=0x3401;
	    Write(0x088816,(u8*)&patch,sizeof(patch));
    	patch=0x46c0; //only need one
	    Write(0x088814,(u8*)&patch,sizeof(patch));
	    Write(0x088932,(u8*)&patch,sizeof(patch));
	    Write(0x088938,(u8*)&patch,sizeof(patch));
	    Write(0x08893C,(u8*)&patch,sizeof(patch));
	    Write(0x08897C,(u8*)&patch,sizeof(patch));
	    Write(0x088982,(u8*)&patch,sizeof(patch));
	    Write(0x088986,(u8*)&patch,sizeof(patch));
	    Write(0x088988,(u8*)&patch,sizeof(patch));
	    break;
      default:
        res=false;
        break;
    }
  }
  return res;
}
//------------------------------------------------------------------
void IWRAM_CODE CheckNes(u32 *Data)
{
    u32 jump = Data[0];
    is_Nes = 0;
    Nes_index = 0;
    Nes_index_17_patch = 0;
    Nes_needs_vram_patch = 0;
    if ((jump & 0xff000000) != 0xea000000) return;
    /* This detector only has the first 128 KiB window available. */
    if ((jump & 0xffffff) > MAX_pReadCache_size / 4 - 21) return;
    Nes_index = (jump & 0xffffff) + 2;
    if ((Data[Nes_index] & 0xffffff00) == 0xe28f5000 &&
        Data[Nes_index+1] == 0xe8b503d3 && Data[Nes_index+2] == 0xe129f007 &&
        Data[Nes_index+3] == 0xe281deba && Data[Nes_index+4] == 0xe129f008 &&
        Data[Nes_index+5] == 0xe281debe && Data[Nes_index+6] == 0xe129f009 &&
        Data[Nes_index+7] == 0xe281dc0b && Data[Nes_index+8] == 0xe92d0003 &&
        Data[Nes_index+9] == 0xef110000 && Data[Nes_index+10] == 0xe8bd8001) {
        if (Data[Nes_index] == 0xe28f503c) is_Nes = 1;
        else if (Data[Nes_index] == 0xe28f5040) is_Nes = 2;
    }
}
//------------------------------------------------------------------
/* Return 0 on invalid metadata/IO, 1 for a normal ROM, 2 for wrapped NES.
   Called on a freshly read first window, before allocation or NOR erase. */
int AirPrepareNesPatch(FIL *file, u32 filesize)
{
    u32 pointer, literal, value, first, pointer_offset;
    UINT count = 0;
    FRESULT result, restore_result;
    Nes_prepared_pointer = 0;
    Nes_prepared_vram_patch = 0;
    if (!file || filesize < 0xc0 || filesize > 0x2000000) return 0;
    CheckNes((u32*)pReadCache);
    if (!is_Nes) return 1;
    first = filesize > MAX_pReadCache_size ? MAX_pReadCache_size : filesize;
    pointer_offset = (Nes_index + 17 + is_Nes - 1) * 4;
    if (pointer_offset > first - 4) return 0;
    memcpy(&pointer, pReadCache + pointer_offset, sizeof pointer);
    if (pointer < 0x08000004 || (pointer & 3)) return 0;
    literal = pointer - 0x08000004;
    if (literal > filesize - 4) return 0;
    if (literal <= first - 4) {
        memcpy(&value, pReadCache + literal, sizeof value);
    } else {
        result = f_lseek(file, literal);
        if (result == FR_OK) result = f_read(file, &value, sizeof value, &count);
        restore_result = f_lseek(file, first);
        if (result != FR_OK || count != sizeof value || restore_result != FR_OK) return 0;
    }
    Nes_prepared_pointer = pointer;
    Nes_prepared_vram_patch = value == 0x3032;
    return 2;
}

bool PatchNes(u32 *Data)
{
    u32 patch, literal;
    if (!is_Nes) return false;
    patch = 0xea000000 | (0x3fdf5 - Nes_index);
    Write(36 + Nes_index * 4, (u8*)&patch, sizeof patch);
    if (windows_offset == 0) {
        Nes_index_17_patch = Data[Nes_index + 17 + is_Nes - 1];
        if (Nes_prepared_pointer == Nes_index_17_patch)
            Nes_needs_vram_patch = Nes_prepared_vram_patch;
    }
    if (Nes_index_17_patch >= 0x08000004 && Nes_index_17_patch <= 0x0a000000 &&
        (Nes_index_17_patch & 3) == 0) {
        literal = Nes_index_17_patch - 0x08000004;
        if (literal >= windows_offset && literal - windows_offset < MAX_pReadCache_size)
            Nes_needs_vram_patch = Data[(literal - windows_offset) / 4] == 0x3032;
    }
    Write(0xff800, gba_nes_patch_bin, 0x340);
    Write(0xff840, (u8*)&Nes_index_17_patch, sizeof patch);
    if (Nes_needs_vram_patch) {
        patch = 0x060000f8;
        Write(0xff86c, (u8*)&patch, sizeof patch);
    }
    return true;
}
//---------------------------------------------------------------------------------
void Add2(u32 anOffset, u32 aValue)
{
	if (iCount2<(EMax))
	{
		anOffset = anOffset+ g_Offset ;
		SPatchInfo2 info = { anOffset,aValue };
		iPatchInfo2[iCount2++] = info;
	} else patch_overflow = 1;
}
//------------------------------------------------------------------
static u32 EntryBranchOffset(u32 instruction)
{
    u32 offset = instruction & 0x00ffffff;
    return offset | ((offset & 0x00800000) ? 0xff000000 : 0);
}

int AirValidateEntry(u32 instruction, u32 filesize)
{
    u32 target = EntryBranchOffset(instruction) * 4 + 8;
    return (instruction & 0xff000000) == 0xea000000 &&
        filesize >= 4 && target <= filesize - 4;
}

void IWRAM_CODE PatchInternal(u32* Data,int iSize,u32 offset)
{
  u32 search_size=iSize/4;
  g_Offset = offset/4;
  if(offset==0)
  {
	  EA_offset = EntryBranchOffset(Data[0]);
	  
      patch_overflow = 0;
	  iCount2 = 0;
	  memset(iPatchInfo2, 0x00, sizeof(iPatchInfo2));//2025
  }
  
  for(u32 ii=0;ii<search_size;ii++)
  {
    switch(Data[ii])
    {
      case 0x3007FFC: // IRQ handler
        {
          Add2(ii, 0x3007FF4);//0x3007FFC的位置
        }
        break;
      case 0x3FFFFFC: // IRQ handler
        {
          Add2(ii, 0x3007FF4);
        }
        break;
    }
  }
}
//------------------------------------------------------------------
void SetTrimSize(u8* buffer, u32 romsize, u32 iSize, u32 mode, BYTE saveMODE)
{
    const u32 reserve = 0x2000;
    u32 tail, run, candidate, limit;
    u8 pad;
    (void)mode;
    iTrimSize = 0;
    if (!buffer || !romsize || !iSize || iSize > MAX_pReadCache_size || romsize > 0x2000000)
        return;
    limit = romsize <= 0x1000000 && (saveMODE == 0x21 || saveMODE == 0x22)
        ? 0x1000000 : 0x2000000;
    /* Appending preserves every source byte. Reuse a tail only when a complete
       aligned addon fits inside conventional 00/FF padding actually read. */
    candidate = (romsize + 15) & ~15u;
    tail = (romsize - 1) % iSize + 1;
    pad = buffer[tail - 1];
    if (pad == 0 || pad == 0xff) {
        run = 0;
        while (run < tail && run < reserve + 32 && buffer[tail - run - 1] == pad) run++;
        if (run >= reserve) {
            u32 padded = (romsize - run + 15) & ~15u;
            if (padded >= 0xc0 && padded <= romsize - reserve) candidate = padded;
        }
    }
    if (candidate >= 0xc0 && candidate <= limit - reserve) iTrimSize = candidate;

}
//------------------------------------------------------------------
void Patch_B_address(void)
{
	if (!iCount2) return;
	//u32 B_install_handler;

	for (u32 ii = 0; ii<iCount2; ii++)
	{
		Write(iPatchInfo2[ii].iOffset*4, (u8*)&(iPatchInfo2[ii].iValue), sizeof(iPatchInfo2[ii].iValue));
	}	
}
//------------------------------------------------------------------
int AirValidateAddon(void)
{
    u32 cheat_count = gl_cheat_on == 1 ? gl_cheat_count : 0;
    size_t header = (u8*)no_CHEAT_end - (u8*)CHEAT_ReplaceIRQ_start;
    size_t image = (u8*)CHEAT_ReplaceIRQ_end - (u8*)CHEAT_ReplaceIRQ_start;
    return header <= 0x2000 && image <= 0x5400 &&
        cheat_count <= AIR_CHEAT_CAPACITY && cheat_count <= (0x2000 - header) / 8 &&
        iTrimSize >= 0xc0 && iTrimSize <= 0x2000000 - 0x2000 &&
        (iTrimSize & 15) == 0;
}
/* Before the first block is staged, check the actual bytes that a
   game-specific slot would overwrite. ROM hacks and trimmed dumps can
   share the stock game code. Keep the ordinary padding/append fallback,
   but never move an EEPROM game past its addressing limit. */
int AirCheckAddonSlot(FIL *file, u32 filesize, u8 savemode)
{
    u32 ordinary = iTrimSize;
    Patch_SpecialROM_TrimSize();
    if (iTrimSize != ordinary) {
        u32 limit = filesize <= 0x1000000 && (savemode == 0x21 || savemode == 0x22)
            ? 0x1000000 : 0x2000000;
        if (iTrimSize >= filesize || iTrimSize > limit - 0x2000 || !AirValidateAddon()) {
            iTrimSize = ordinary;
        } else {
            u32 length = (u8 *)no_CHEAT_end - (u8 *)CHEAT_ReplaceIRQ_start;
            if (gl_cheat_on == 1) length += gl_cheat_count * 8;
            if (length > filesize - iTrimSize) length = filesize - iTrimSize;
            UINT read_count = 0;
            if (f_lseek(file, iTrimSize) != FR_OK ||
                f_read(file, pReadCache, length, &read_count) != FR_OK ||
                read_count != length || f_lseek(file, 0) != FR_OK) return 3;
            u8 pad = pReadCache[0];
            if (pad != 0 && pad != 0xff) iTrimSize = ordinary;
            else for (u32 i = 1; i < length; ++i) {
                if (pReadCache[i] != pad) { iTrimSize = ordinary; break; }
            }
        }
    }
    return AirValidateAddon() ? 0 : 13;
}

/* Keep a recognized wrapped NES compatibility stub disjoint from the addon.
   Append past the complete source and fixed 1 MiB wrapper area if necessary. */
int AirResolveNesAddon(u32 filesize)
{
    u32 append;
    if (filesize < 0xc0 || filesize > 0x2000000 || !AirValidateAddon()) return 0;
    if (iTrimSize + 0x2000 <= 0xff800 || iTrimSize >= 0xffb40) return 1;
    append = (filesize + 15) & ~15u;
    if (append < 0x100000) append = 0x100000;
    if (append > 0x2000000 - 0x2000) return 0;
    iTrimSize = append;
    return AirValidateAddon();
}
void Patch_Reset_Cheat(u32 *Data)
{
    u32 cheat_count = gl_cheat_on == 1 ? gl_cheat_count : 0;
    if (!AirValidateAddon()) return;
	Patch_B_address();
    /* A04: IRQ references belong to every window; payload construction does
       not. Avoid rebuilding VRAM bytes when Write() cannot use any of them. */
    u32 payload_size = (u8*)no_CHEAT_end - (u8*)CHEAT_ReplaceIRQ_start;
    payload_size += cheat_count * 8;
    if (iTrimSize >= windows_offset) {
        if (iTrimSize - windows_offset >= MAX_pReadCache_size) return;
    } else if (windows_offset - iTrimSize >= payload_size) return;
	u32 Return_address = 0x8000000+ EA_offset*4 + 8;
		
  u8 * p_patch_start  = (u8*)CHEAT_ReplaceIRQ_start;
  u8 * p_patch_end 		= (u8*)CHEAT_ReplaceIRQ_end;
  u8 * p_patch_Return_address_L  = (u8*)CHEAT_Return_address_L;

  u8* patchbuffer = (u8*)_UnusedVram ;
  u32 Return_address_offset = p_patch_Return_address_L-p_patch_start;

  dmaCopy((void*)p_patch_start,patchbuffer, p_patch_end-p_patch_start);
  /* Specialize once at install time. A reset-only IRQ never touches cheat
     state or the IRQ stack. A cheats-only install cannot remap the cart. */
  if (gl_reset_on != 1)
      *(vu32 *)(patchbuffer + ((const u8 *)AirResetBranch - p_patch_start)) = 0xe1a00000u; /* ARM NOP */
  if (!cheat_count)
      *(vu32 *)(patchbuffer + ((const u8 *)AirCheatCheck - p_patch_start)) = AirChainIRQ[0];
  *(vu32*)(patchbuffer+Return_address_offset) = Return_address;//修改gba_sleep_patch_bin里面的返回地址

  if(spend_address != 0x0){
  	*(vu32*)(patchbuffer+Return_address_offset+4) = spend_address;
	}	

	//cheat
	u8*p_no_cheat_end =  (u8*)no_CHEAT_end;
	
	u32 cheat_count_offset = (u8*)Cheat_count - p_patch_start;		
	*(vu32*)(patchbuffer+cheat_count_offset) = cheat_count;	
	
	u32 cheat_offset = (u8*)CHEAT - p_patch_start;

	for (u32 ii = 0; ii<cheat_count; ii++)
	{
		if(pCHEAT[ii].address >= 0x40000)
		{
			*(vu32*)(patchbuffer+cheat_offset+8*ii) = ((pCHEAT[ii].address)&0x7FFF) + 0x3000000;	
		}
		else
		{
			*(vu32*)(patchbuffer+cheat_offset+8*ii) = ((pCHEAT[ii].address)&0x3FFFF) + 0x2000000;	
		}
		*(vu32*)(patchbuffer+cheat_offset+8*ii+4) = pCHEAT[ii].VAL;	
		//DEBUG_printf("%x=%x", *(vu32*)(patchbuffer+cheat_offset+8*ii),*(vu32*)(patchbuffer+cheat_offset+8*ii+4));
	}

	u32 copysize = p_no_cheat_end-p_patch_start ;
	copysize = copysize +  cheat_count*8;
	
	if(	iTrimSize+copysize > 0x2000000){
		copysize = 0x2000000 - iTrimSize;
	}
	//DEBUG_printf("iTrimSize =%x %x", iTrimSize,copysize);
		
	Write(iTrimSize, patchbuffer,copysize);
}
//------------------------------------------------------------------
//------------------------------------------------------------------
u32 Get_spend_address(u32* Data)
{
    u32 ii, instruction, displacement, address;
    for (ii = 0; ii + 2 < 0x5000 / 4; ii++) {
        /* Only MOV r0,#SystemMode (optionally disabling IRQ/FIQ), followed
           by the matching MSR r0 and an AL, word, immediate PC-relative LDR
           into sp establishes the stack literal. Other instruction fields
           cannot be inferred from the U/L bits alone. */
        if ((Data[ii] & 0xFFFFFF3F) != 0xE3A0001F ||
            (Data[ii+1] != 0xE129F000 && Data[ii+1] != 0xE121F000)) continue;
        instruction = Data[ii+2];
        if ((instruction & 0xFF7FF000) != 0xE51FD000) continue;
        displacement = instruction & 0xFFF;
        address = ii * 4 + 16;
        if (instruction & 0x00800000) address += displacement;
        else {
            if (displacement > address) continue;
            address -= displacement;
        }
        if ((address & 3) || address > MAX_pReadCache_size - 4) continue;
        if ((Data[address/4] > 0x03007E80 && Data[address/4] <= 0x03008000) ||
            Data[address/4] == 0x0203FFFC) {
            Data[address/4] -= 0x80;
            return Data[address/4];
        }
        /* An unrelated early signature must not hide a later valid startup. */
    }
    return 0;
}
//------------------------------------------------------------------
//------------------------------------------------------------------
void GBApatch_Cleanrom_NOR(u32* address,u32 offset)
{
	windows_offset = offset;
	is_NORpatch = 1;
	if(offset==0)
  {
		CheckNes(address);
	}
	PatchNes(address);
	PatchDragonBallZ(address);
	//Check_Fire_Emblem();
}
//------------------------------------------------------------------
void GBApatch_NOR(u32* address,int filesize,u32 offset)
{
	windows_offset = offset;
	is_NORpatch = 1;
  if(offset==0)
  {
	  CheckNes(address);
	  EA_offset = EntryBranchOffset(address[0]);
	  
		u32 B_install_handler;
		B_install_handler = 0xEA000000|((iTrimSize-8)/4);
		Write(0,(u8*)&B_install_handler , 4); //B
		spend_address = Get_spend_address(address);
		
		Patch_somegame(address);
  }
	PatchNes(address);
	PatchDragonBallZ(address);

	if(  (gl_cheat_on == 1) || (gl_reset_on == 1)   ) 
	{
		Patch_Reset_Cheat(address);
	}
}
//------------------------------------------------------------------
void make_pat_name(TCHAR *patnamebuf, TCHAR *gamefilename)
{
    if (!AirReplaceExtension(patnamebuf, AIR_FILENAME_CAPACITY, gamefilename, "pat"))
        patnamebuf[0] = 0;
}
//------------------------------------------------------------------
//------------------------------------------------------------------
void Make_pat_file(TCHAR* gamefilename)
{
	u32 res;
	u32 written;
	u32 w_buffer[16];
	
	res = f_mkdir("/PATCH");
	res=f_chdir("/PATCH");
	
	memset(w_buffer, 0x00, sizeof(w_buffer));

	if(res == FR_OK){
		TCHAR patnamebuf[100];	
		make_pat_name(patnamebuf,gamefilename);
        if (!patnamebuf[0]) { f_chdir("/"); return; }

		res = f_open(&gfile,patnamebuf, FA_WRITE | FA_OPEN_ALWAYS);
		if(res == FR_OK)
		{	
			f_lseek(&gfile, 0x0000);
			res=f_write(&gfile, (void*)iPatchInfo2, sizeof(iPatchInfo2), (UINT*)&written);
			w_buffer[0] = is_NORpatch;
			w_buffer[1] = windows_offset;
			w_buffer[2] = is_Nes;
			w_buffer[3] = Nes_index;
			w_buffer[4] = g_Offset;
			w_buffer[5] = iCount2;
			w_buffer[6] = iTrimSize;
			w_buffer[7] = EA_offset;

			w_buffer[8] = gl_reset_on;
			//w_buffer[9] = gl_rts_on;
			//w_buffer[10] = gl_sleep_on;
			w_buffer[11] = gl_cheat_on;
					
			res=f_write(&gfile, (void*)w_buffer, sizeof(w_buffer), (UINT*)&written);
			f_close(&gfile);
		}
	}
	res=f_chdir("/");
}
//------------------------------------------------------------------
static int make_mde_name(TCHAR *mdenamebuf, TCHAR *gamefilename)
{
    return AirReplaceExtension(mdenamebuf, AIR_FILENAME_CAPACITY, gamefilename, "mde");
}
//------------------------------------------------------------------
/* Only a missing legacy override means AUTO. Distinguish unreadable or
   malformed settings before writing a game with a different save type. */
u8 Check_mde_file(TCHAR *gamefilename)
{
    TCHAR path[sizeof SAVER_FOLDER + AIR_FILENAME_CAPACITY + 1] = SAVER_FOLDER "/";
    TCHAR *name = path + sizeof SAVER_FOLDER;
    FIL file;
    UINT got = 0;
    u8 mode = 0;
    if (!make_mde_name(name, gamefilename)) return 0xff;
    u32 result = f_open(&file, path, FA_READ);
    if (result == FR_NO_FILE || result == FR_NO_PATH) return 0;
    if (result != FR_OK) return 0xff;
    result = f_read(&file, &mode, 1, &got);
    if (f_close(&file) != FR_OK || result != FR_OK || got != 1 || mode > 5)
        return 0xff;
    return mode;
}
//------------------------------------------------------------------
u8 Make_mde_file(TCHAR *gamefilename, u8 Save_num)
{
    TCHAR path[MAX_path_len], name[AIR_FILENAME_CAPACITY];
    u8 data[16] = {0};
    UINT written = 0;
    u32 result, close_result, restore_result;
    if (Save_num > 5 || !make_mde_name(name, gamefilename)) return 2;
    if (f_getcwd(path, sizeof path / sizeof *path) != FR_OK) return 2;
    result = f_mkdir(SAVER_FOLDER);
    if (result != FR_OK && result != FR_EXIST) return 2;
    if (f_chdir(SAVER_FOLDER) != FR_OK) return 2;
    result = f_open(&gfile, name, FA_WRITE | FA_CREATE_ALWAYS);
    if (result == FR_OK) {
        data[0] = Save_num;
        result = f_write(&gfile, data, sizeof data, &written);
        close_result = f_close(&gfile);
        if (close_result != FR_OK || written != sizeof data) result = 2;
    }
    restore_result = f_chdir(path);
    return result == FR_OK && restore_result == FR_OK ? 0 : 2;
}
//------------------------------------------------------------------
//------------------------------------------------------------------
u32 use_internal_engine(u8 gamecode[])
{
	u32 i;
	u32 count0x3007FFC=0;
	u32 result=0;
	
	g_Offset = 0;
	
	dmaCopy((void*)reset_table, (void*)pReadCache, sizeof(reset_table));
	for(i=0;i<sizeof(reset_table)/4;i++)
	{
		count0x3007FFC = ((vu32*)pReadCache)[i+1];				

		if( ((vu32*)pReadCache)[i] == *(vu32*)gamecode )
		{	
			result =1;			
			break;
		}
		i += (count0x3007FFC+1);
	}	
	if(result==0)	return 0;
		
	#ifdef DEBUG
		//DEBUG_printf("%d: %X VS %X %x",i,((vu32*)pReadCache)[i],*(vu32*)gamecode,count0x3007FFC);
		//wait_btn();	
	#endif
	i += 2;
	iCount2 = 0;
  for(u32 ii=0;ii<count0x3007FFC;ii++)
  {
      Add2(((vu32*)pReadCache)[i+ii], 0x3007FF4);//0x3007FFC offset
  }
	return result;
}
//------------------------------------------------------------------
//------------------------------------------------------------------
void Patch_SpecialROM_TrimSize(void)
{
	switch(*(u32*)GAMECODE)
	{
	case 0x4A4D4F41://1058 - Disney Sports - Motocross(JP)
	case 0x504D4F41://1068 - Disney Sports - Motocross(EU)
		iTrimSize = 0xFE3000;
		break;
	case 0x4A494442://1176 - Koinu to Issho - Aijou Monogatari(JP)
	case 0x4A324942://1741 - Koinu to Issho 2(JP)	
	case 0x454A4142://1864 - Banjo Pilot(US)
	case 0x504A4142://1899 - Banjo Pilot(EU)		
	case 0x4A324D42://2045 - Momotarou Densetsu G - Gold Deck wo Tsukure!(JP)
	case 0x4A464842://2071 - Twin Series 4 - Hamu Hamu Monster EX + F Puzzle Hamusuta(JP)		
	case 0x50514442://2214 - Donkey Kong Country 3(EU)
	case 0x45514442://2220 - Donkey Kong Country 3(US)	
	case 0x4A514442://2270 - Super Donkey Kong Country 3(JP)	
	case 0x4A564642://2286 - Twin Series 1 - Mezase Debut! Fashion Designer Monogatari + Kawaii Pet Game Gallery 2(JP)
	case 0x4A575A42://2335 - Akagi(JP)
	case 0x50385442://2342 - 2 Games in 1 - Teenage Mutant Ninja Turtles + Teenage Mutant Ninja Turtles 2 - Battle Nexus(EU)
	case 0x50384E41://2351 - Tales of Phantasia(EU)
	case 0x4A534842://2457 - Hamster Monogatari 3EX + 4 Special(JP)
	case 0x45385442://2526 - 2 Games in 1 - Teenage Mutant Ninja Turtles + Teenage Mutant Ninja Turtles 2 - Battle Nexus(US)			
		iTrimSize = 0xFE4000;
		break;
	case 0x45505342://1553 - Spider-Man 2(UE)
	case 0x58505342://1565 - Spider-Man 2(EU)		
	case 0x49505342://1657 - Spider-Man 2(IT).zip
	case 0x45585142://2618 - Superman Returns - Fortress of Solitude(UE)
		iTrimSize = 0xFE1000;
		break;
	case 0x44504C42://1815 - 2 Games in 1 - Disneys Konig der Lowen + Disneys Prinzessinnen(DE)
		iTrimSize = 0x3A9FD0;
		break;
	case 0x46504C42://1827 - 2 Games in 1 - Roi Lion, Le + Disney Princesse(FR)
		iTrimSize = 0x5ABF00;
		break;
	case 0x58424C42://1867 - 2 Games in 1 - Brother Bear + Lion King, The(EU)
		iTrimSize = 0xFFB510;
		break;
	case 0x50413542://2053 - 2 Games in 1 - Spyro - Season of Ice + Crash Bandicoot 2 - N-Tranced(EU)
		iTrimSize = 0x5E3CC0;
		break;	
	case 0x45533842://2394 - 2 Games in 1 - Spyro - Season of Ice + Spyro 2 - Season of Flame(US)
		iTrimSize = 0x7CFF00;
		break;		
	case 0x46425742://2503 - 2 Games in 1 - Disney Princesse + Frere des Ours(FR) cant work
		iTrimSize = 0x7FF000;
		break;			
	case 0x49425742://2703 - 2 Games in 1 - Disney Principesse + Koda, Fratello Orso(IT) cant work
		iTrimSize = 0x7FEC30;
		break;	
	case 0x44425742://2009 - 2 Games in 1 - Disneys Prinzessinnen + Baren Bruder(DE)
	case 0x53425742://2012 - 2 Games in 1 - Disney Princesas + Hermano Oso(ES)
		iTrimSize = 0x731000;
		break;
	case 0x53434B42://2361 - Shin-chan - Aventuras en Cineland(ES)
		iTrimSize = 0xAFF000;
		break;
	case 0x50504C42://2745 - 2 Games in 1 - Lion King, The + Disney Princess(EU)
	case 0x50425742://2780 - 2 Games in 1 - Disney Princess + Brother Bear(EU)		
		iTrimSize = 0x738000;
		break;
	case 0x4A553341://A3UJ
			iTrimSize = 0x1F90000;
		break;
	case 0x45343242://B24E 2485 - Pokemon Mystery Dungeon - Red Rescue Team(US)
			iTrimSize = 0x1FFD750;
		break;
	case 0x45555942://BYUE 2598 - Yggdra Union - We'll Never Fight Alone(US)
			iTrimSize = 0x1FFF000;
		break;
	}
}
//------------------------------------------------------------------
//------------------------------------------------------------------
void Patch_somegame(u32 *Data)
{
	u32 size = 0x7FF0;
	if( *(u32*)GAMECODE == 0x50424732 )
	{
  	for(u32 ii=0;ii<0x100;ii++)
  	{
   	 if(0x3000000==Data[ii])
    	{
    		if(0x8000 ==Data[ii+1] )
    		{
    			Write((ii+1)*4,(u8*)&size,4 );
    		}
    	}
		}
	}
}
int AirPatchOverflowed(void) { return patch_overflow; }
