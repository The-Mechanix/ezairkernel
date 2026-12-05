#!/usr/bin/env python3
"""Optional Linux host UI renderer; requires GCC and Pillow.

Uses the production draw/menu/font code and themed image.bin with scripted
sample data. This is a UI preview, not a full cartridge or GBA emulator.
"""
from pathlib import Path
import re,subprocess
from PIL import Image,ImageDraw
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'ui-preview';OUT.mkdir(exist_ok=True)
import sys
sys.path.insert(0,str(ROOT/'tests'))
from test_save_io import function as extract

def strip(path):return re.sub(r'^#include[^\n]*\n','',path.read_bytes().decode('latin1').replace('\r\n','\n'),flags=re.M)
source=(ROOT/'source/ezkernelnew.c').read_bytes().decode('latin1').replace('\r\n','\n')
settings=(ROOT/'source/setwindow.c').read_bytes().decode('latin1').replace('\r\n','\n')
cheats=(ROOT/'source/showcht.c').read_bytes().decode('latin1').replace('\r\n','\n')
prefix=r'''
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <assert.h>
#include <sys/mman.h>
typedef char TCHAR; typedef int FIL;
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
#define EWRAM_BSS
#define IWRAM_CODE
#define MAX_CHT_LINES ((MAX_pReadCache_size - 0x2000)/sizeof(FM_CHT_LINE))
#include "ez_define.h"
#include "air_theme.h"
#include "display_dma_fixture.h"
#include "file_utils.h"
#include "save_history.h"
typedef struct {char filename[100];u32 filesize;} FM_FILE_FS;
typedef struct {char filename[100];} FM_Folder_FS;
typedef struct {char filename[100];u16 rompage,have_patch,have_RTS,is_64MBrom;u32 filesize;u8 savemode,reserved1;u16 reserved2;char gamename[16];} FM_NOR_FS;
typedef enum {NOR_list,SD_list,SET_win,HELP} PAGE_NUM;
FM_FILE_FS pFilename_buffer[MAX_files];FM_Folder_FS pFolder[MAX_folder];FM_NOR_FS pNorFS[MAX_NOR];
u32 folder_total,game_total_SD,game_total_NOR,gl_norOffset;
u8 pReadCache[MAX_pReadCache_size] __attribute__((aligned(4)));
u16 gl_select_lang,gl_reset_on=1,gl_cheat_on=1,gl_show_Thumbnail=1,gl_auto_save_sel,gl_ModeB_init=1;
u32 gl_cheat_count=5;
char p_recently_play[10][512];
typedef struct { u32 free_pages, largest_gap, slots, mode_b_index; } AirNorSpace;
u8 NOR_FAT_buffer[NOR_FAT_SIZE];
static void Check_NOR_flash(void) {}
static int AirNorNeedsRecovery(void) {return 0;}
static u32 AirLastNorMismatchAddress(void) {return 0;}
static int Read_S98NOR_ID(void){return NOR_ID;}
static int FormatNor(void){abort();}
int AirHistoryRestore(char *unused,unsigned slot){abort();}
static int AirAllowInstallSave(const char *directory,const char *name,int emulated){abort();}
static int AirAllowNorSave(unsigned index){abort();}
static int f_chdir(const char *unused){abort();}
#define FR_OK 0
#define RES_OK 0
typedef struct {u32 fs_type, csize, volbase;} FATFS;
FATFS EZcardFs={3,64,2048};
static int disk_read(unsigned n,u8 *dst,u32 sec,unsigned count){abort();}
static u32 crc32(const void *s,u32 size){abort();}
static u16 keysDown(void){return 0;}
static void rtc_gettime(u8 *out){out[0]=0x12;out[1]=0x34;out[2]=0x56;}
static jmp_buf capture;
static u16 stored[256];
static void wait_btn(void){}
static void dmaCopy(const void*from,void*to,u32 size){assert(!((uintptr_t)from&1));assert(!((uintptr_t)to&1));assert(!(size&1));memcpy(to,from,size);}
#define REG_VCOUNT 160
static void VBlankIntrWait(void){}
static void scanKeys(void){longjmp(capture,1);}
#define KEY_A 1
#define KEY_B 2
#define KEY_SELECT 4
#define KEY_START 8
#define KEY_RIGHT 16
#define KEY_LEFT 32
#define KEY_UP 64
#define KEY_DOWN 128
#define KEY_R 256
#define KEY_L 512
static u16 keysUp(void){return 0;}
static u16 keysDownRepeat(void){return 0;}
static u16 Read_SET_info(u32 slot){assert(slot<256);return stored[slot];}
static u16 Read_FPGA_ver(void){return 0xc005;}
static void rtc_enable(void){}
static void rtc_disenable(void){}
static int rtc_get(u8*out){const u8 raw[]={0x26,0x11,0x23,1,0x12,0x34,0x56};memcpy(out,raw,7);return 0;}
static void rtc_set(u8*out){(void)out;}
static void delay(u32 n){(void)n;}
static int save_setw_info(void){return 1;}
static void CheckSwitch(void){}
static void CheckLanguage(void);
u16 v_reset=1,v_cheat=1,language_sel,auto_save_sel,ModeB_INIT=1;
'''
components=[strip(ROOT/'source/asc126.h'),strip(ROOT/'source/HZK12.h'),strip(ROOT/'source/lang.c'),strip(ROOT/'source/draw.c'),strip(ROOT/'source/clock_draw.c')]
components += [extract((ROOT/'source/RTC.c').read_bytes().decode('latin1').replace('\r\n','\n'),n) for n in ['rtc_days_in_month','rtc_normalize_datetime']]
nor=(ROOT/'source/NORflash_OP.c').read_bytes().decode('latin1').replace('\r\n','\n')
components += [extract(nor,n) for n in ['NorOccupiedRun','AirReadNorSpace']]
components += [extract(source,n) for n in ['ShowTime','DrawListBackdrop','Check_file_type','Show_NOR_fat_use','FormatBrowserSize','DrawBrowserRow','Show_ICON_filename_SD','RefreshBrowserRows','Refresh_filename','Show_ICON_filename_NOR','Refresh_filename_NOR','Show_game_num','Show_free_space','NameUnitBytes','FileDialog','Filename_loop','Show_MENU_btn','Show_MENU']]
components += [extract(settings,n) for n in ['Draw_select_icon','ReadSettingsClock','DrawSettingsClock','Setting_window']]
components += [strip(ROOT/'source/helpwindow.c')]
header=strip(ROOT/'source/showcht.h')
components += [header,'u8 *pCHTbuffer = pReadCache+0x2000;u16 gl_color_chtBG=AIR_UI_BG;',extract(cheats,'Show_KEY_val'),extract(cheats,'Show_num')]
tools_source=strip(ROOT/'source/air_tools.c')
components += [tools_source[tools_source.index('typedef enum { SEARCH'):tools_source.index('void AirToolsMessage')], extract(tools_source,'draw_tools')]
search_source=strip(ROOT/'source/game_search.c')
components += [search_source[search_source.index('enum { PAGE_ROWS'):search_source.index('static void release_keys')]]
history=strip(ROOT/'source/save_history_ui.c')
components += [extract(history,n) for n in ['History_title','History_message','Version_label','Browse_versions']]
diag=strip(ROOT/'source/diagnostics.c')
components += [diag]
profile=strip(ROOT/'source/air_profile.c')
components += [profile[profile.index('/* Keep both the record'):profile.index('_Static_assert')],
               extract(profile,'draw_profile')]
main=r'''
static void CheckLanguage(void){if(gl_select_lang==0xe1e1)LoadEnglish();else LoadChinese();}
static void frame(const char*name){char file[128];snprintf(file,sizeof file,"%s.rgb555",name);FILE*f=fopen(file,"wb");assert(f);assert(fwrite(VideoBuffer,2,240*160,f)==240*160);assert(fclose(f)==0);}
static void lang(int chinese){gl_select_lang=chinese?0xe2e2:0xe1e1;stored[address_language]=gl_select_lang;CheckLanguage();}
int main(int argc,char**argv){
 assert(argc==2);assert(mmap((void*)0x08100000,0x1066a0,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=(void*)-1);
 assert(mmap((void*)0x06000000,0x18000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=(void*)-1);
 FILE*f=fopen(argv[1],"rb");assert(f && fread((void*)0x08100000,1,0x1066a0,f)==0x1066a0);fclose(f);
 stored[address_v_reset]=stored[address_v_cheat]=1;stored[address_ModeB_INIT]=1;
 for(unsigned i=0;i<MAX_files;i++){snprintf(pFilename_buffer[i].filename,100,"Game %03u with a long filename.gba",i+1);pFilename_buffer[i].filesize=(i%32+1)*0x100000;}
 for(unsigned i=0;i<MAX_folder;i++)snprintf(pFolder[i].filename,100,"Folder %03u",i+1);
 for(unsigned i=0;i<MAX_NOR;i++){snprintf(pNorFS[i].filename,100,"Installed Game %02u.gba",i+1);pNorFS[i].filesize=(i%8+1)*0x100000;}
 lang(0);DrawPic(gImage_splash,0,0,240,160,0,0,1);frame("01-splash");
 strcpy(pFolder[0].filename,"Arcade");strcpy(pFolder[1].filename,"Homebrew");strcpy(pFolder[2].filename,"Racing");strcpy(pFilename_buffer[0].filename,"Mario Kart - Super Circuit.gba");strcpy(pFilename_buffer[1].filename,"Circuit Demo.gb");strcpy(pFilename_buffer[2].filename,"Platform Demo.nes");strcpy(pFilename_buffer[3].filename,"Readme.txt");folder_total=3;game_total_SD=4;DrawListBackdrop(SD_list);Show_ICON_filename_SD(0,2,0);Show_game_num(3,SD_list);frame("02-sd-list");
 folder_total=0;game_total_SD=24;DrawListBackdrop(SD_list);Show_ICON_filename_SD(12,8,1);Show_game_num(21,SD_list);DrawPic(gImage_NOTFOUND,120,80,120,80,0,0,1);frame("03-sd-thumbnail");
 strcpy(pNorFS[0].filename,"Mario Kart - Super Circuit.gba");strcpy(pNorFS[1].filename,"Platform Demo.nes");strcpy(pNorFS[2].filename,"Puzzle Demo.gbc");game_total_NOR=3;pNorFS[0].rompage=64;pNorFS[1].rompage=96;pNorFS[2].rompage=256;gl_norOffset=0x1400000;DrawListBackdrop(NOR_list);Show_ICON_filename_NOR(0,1);Show_free_space();frame("04-nor-list");
 DrawListBackdrop(SD_list);Show_ICON_filename_SD(0,0,0);DrawPic(gImage_MENU,56,25,128,110,0,0,1);Show_MENU_btn();Show_MENU(1,SD_list,1,2,0,0);frame("05-sd-menu");
 DrawListBackdrop(NOR_list);DrawPic(gImage_MENU,56,25,128,110,0,0,1);Show_MENU_btn();Show_MENU(3,NOR_list,0,0,0,1);frame("06-nor-menu");
 DrawPic(gImage_SET,0,0,240,160,0,0,1);if(!setjmp(capture))Setting_window();frame("07-settings-en");
 DrawPic(gImage_HELP,0,0,240,160,0,0,1);if(!setjmp(capture))Show_help_window();frame("08-help-en");
 Clear(0,0,240,160,gl_color_chtBG,1);FM_CHT_LINE*lines=(FM_CHT_LINE*)pCHTbuffer;memset(lines,0,8*sizeof *lines);
 const char*names[]={"Player","Infinite health","Max shields","Inventory","All weapons","Maximum ammo","Movement","Fast movement"};
 for(unsigned i=0;i<8;i++){strcpy(lines[i].LINEname,names[i]);lines[i].is_section=(i==0||i==3||i==6);lines[i].select=(i==1||i==5);}
 Show_KEY_val(8,1,0);Show_num(8,2);frame("09-cheats-en");
 lang(1);DrawListBackdrop(SD_list);Show_ICON_filename_SD(0,1,0);Show_game_num(2,SD_list);DrawPic(gImage_MENU,56,25,128,110,0,0,1);Show_MENU_btn();Show_MENU(0,SD_list,1,0,0,0);frame("10-menu-zh");
 DrawPic(gImage_SET,0,0,240,160,0,0,1);if(!setjmp(capture))Setting_window();frame("11-settings-zh");
 DrawPic(gImage_HELP,0,0,240,160,0,0,1);if(!setjmp(capture))Show_help_window();frame("12-help-zh");

 lang(0);const Tool tools[]={SEARCH,FAVORITES,RECENT,TOGGLE,HISTORY,SPACE,DIAGNOSTICS};
 draw_tools(tools,sizeof tools/sizeof tools[0],1,1);frame("13-installed-tools");
 strcpy(pFilename_buffer[0].filename,"Mario Kart - Super Circuit (USA) (Revision 1) Long Filename.gba");
 Search search={.query="KART",.filter=1};collect(&search,0,game_total_SD);draw_results(&search,0,game_total_SD);
 frame("14-search-long-filename");draw_keyboard("KART",0,0);frame("15-search-keyboard");
 AirSaveVersion history[]={{65536,0x5d79,0x6421,0},{65536,0x5d78,0x2331,1},{65536,0x5d64,0x7503,2}};
 if(!setjmp(capture))Browse_versions("Mario Kart - Super Circuit.sav",history,3,"Mario Kart - Super Circuit.gba",0,"/Games",0);frame("16-save-history");
 Show_NOR_fat_use();frame("17-nor-space");
 if(!setjmp(capture))AirDiagnostics();frame("18-diagnostics");
 draw_profile("Circuit Demo.gb",gb_rows,(uint8_t[]){1,0,3,0},2);frame("19-game-boy");
 draw_profile("Puzzle Demo.gbc",gb_rows,(uint8_t[]){2,2,0,0},0);frame("20-game-boy-color");
 draw_profile("Platform Demo.nes",nes_rows,(uint8_t[]){1,1,1,0},2);frame("21-nes");
 DrawListBackdrop(SD_list);Show_ICON_filename_SD(0,2,0);
 DrawPic(gImage_MENU,56,25,128,110,0,0,1);Show_MENU_btn();Show_MENU(0,SD_list,0,15,3,0);frame("22-install-nes");
 DrawListBackdrop(NOR_list);Show_ICON_filename_NOR(0,2);Show_free_space();
 DrawPic(gImage_MENU,56,25,128,110,0,0,1);Show_MENU_btn();Show_MENU(0,NOR_list,0,0,AIR_SATORU,1);frame("23-nor-gbc");
 FileDialog("Mario Kart - Super Circuit.sav","Discard latest progress?","START Discard   A Save   B Back");frame("24-confirm-discard");
 /* At 240 x 160, all six possible save choices in both languages must
    retain a five-pixel gap between name and value, and a clean right border. */
 for(int zh=0;zh<=1;zh++)for(int mode=0;mode<=5;mode++){
   lang(zh);DrawPic(gImage_MENU,56,25,128,110,0,0,1);Show_MENU(2,SD_list,1,mode,0,0);
   for(int y=58;y<70;y++){
     for(int x=110;x<115;x++)assert(((u16*)VideoBuffer)[y*240+x]==AIR_UI_FOCUS);
     assert(((u16*)VideoBuffer)[y*240+181]!=AIR_UI_TEXT);
   }
 }
 puts("Verified 12 native-resolution popup layouts with gutters intact");
 puts("Rendered 24 frames from production UI, fonts and artwork with mock records / hardware inputs");return 0;
}
'''
unit=OUT/'ui.c';unit.write_bytes((prefix+'\n'.join(components)+main).encode('latin1'))
subprocess.run(['gcc','-std=gnu11','-O1','-g','-I',str(ROOT/'source'),'-I',str(ROOT/'tests'),str(unit),str(ROOT/'source/file_utils.c'),'-o',str(OUT/'ui')],check=True)
subprocess.run([str(OUT/'ui'),str(ROOT/'image.bin')],cwd=OUT,check=True)
images=[]
for path in sorted(OUT.glob('*.rgb555')):
 raw=path.read_bytes();pixels=[]
 for i in range(0,len(raw),2):
  v=raw[i]|(raw[i+1]<<8);pixels.append(((v&31)*255//31,((v>>5)&31)*255//31,((v>>10)&31)*255//31))
 image=Image.new('RGB',(240,160));image.putdata(pixels);image.save(path.with_suffix('.png'));images.append((path.stem,image))
sheet=Image.new('RGB',(4*500,((len(images)+3)//4)*360),(24,24,24));draw=ImageDraw.Draw(sheet)
for i,(label,img) in enumerate(images):
 x=(i%4)*500+10;y=(i//4)*360+25;sheet.paste(img.resize((480,320),Image.Resampling.NEAREST),(x,y));draw.text((x,y-19),label,fill='white')
sheet.save(OUT/'contact-sheet.png')
print(OUT/'contact-sheet.png')
