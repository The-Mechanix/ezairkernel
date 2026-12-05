/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* A02: bound cheat records, text, parsed byte entries and menu selections. */
#include <gba_systemcalls.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gba_base.h>
#include <gba_input.h>
#include <gba_dma.h>

#include "ezkernel.h"
#include "showcht.h"
#include "draw.h"
#include "air_theme.h"
#include "file_utils.h"


FM_CHT_LINE tmpCHTFS ;

u8 *pCHTbuffer = (u8*)(pReadCache + 0x2000); //patchbuffer


ST_entry pCHEAT[AIR_CHEAT_CAPACITY]EWRAM_BSS;
u32 gl_cheat_count;

extern u16 gl_select_lang;

u16 gl_color_chtBG    = AIR_UI_BG;
//------------------------------------------------------------------


extern FIL gfile;
char buf[MAX_BUF_LEN]EWRAM_BSS;
char _paramv[MAX_BUF_LEN] EWRAM_BSS;
extern void Draw_select_icon(u32 X,u32 Y,u32 mode);
//------------------------------------------------------------------
//------------------------------------------------------------------
void Trim(char s[])
{
    size_t n = strlen(s);
    while (n && (s[n-1] == ' ' || s[n-1] == '\t' ||
                 s[n-1] == '\r' || s[n-1] == '\n')) s[--n] = 0;
}

unsigned char HexToChar(unsigned char bChar);

#define MAX_CHT_LINES ((MAX_pReadCache_size - 0x2000) / sizeof(FM_CHT_LINE))
#define MAX_CHEAT_ENTRIES (sizeof pCHEAT / sizeof pCHEAT[0])

/* Read complete lines only; never interpret a truncated tail as a new key. */
static int Cht_read_line(FIL *file, char *line, int capacity)
{
    size_t n;
    if (!f_gets(line, capacity, file)) return f_error(file) ? -1 : 0;
    if (f_error(file)) return -1;
    n = strlen(line);
    if (n == (size_t)capacity - 1 && line[n-1] != '\n' && !f_eof(file))
        return -1;
    Trim(line);
    return 1;
}

/* The historical format ignores whitespace inside section/key/value text. */
static void Cht_compact(char *line, int *comment)
{
    size_t r = 0, w = 0;
    while (line[r])
    {
        if (*comment)
        {
            if (line[r] == '*' && line[r+1] == '/') { *comment = 0; r += 2; }
            else r++;
        }
        else if (line[r] == '/' && line[r+1] == '*') { *comment = 1; r += 2; }
        else if (line[r] == '#' || (line[r] == '/' && line[r+1] == '/')) break;
        else
        {
            if (line[r] != ' ' && line[r] != '\t') line[w++] = line[r];
            r++;
        }
    }
    line[w] = 0;
}

static int Cht_section(char *line, char *section)
{
    size_t n = strlen(line);
    if (n < 3 || line[0] != '[' || line[n-1] != ']' || n-2 >= MAX_KEY_LEN)
        return 0;
    memcpy(section, line+1, n-2);
    section[n-2] = 0;
    return 1;
}
//------------------------------------------------------------------
void Get_KEY_val(FIL* file,char*KEY_section,char*KEY_secval,char getbuff[])
{
    char section[MAX_KEY_LEN] = {0};
    int comment = 0, status;
    getbuff[0] = 0;
    if (f_lseek(file, 0) != FR_OK) return;
    while ((status = Cht_read_line(file, buf, sizeof buf)) > 0)
    {
        char *equals;
        Cht_compact(buf, &comment);
        if (buf[0] == '[')
        {
            if (!Cht_section(buf, section)) return;
            continue;
        }
        equals = strchr(buf, '=');
        if (!equals) continue;
        *equals++ = 0;
        if (!strcmp(section, KEY_section) && !strcmp(buf, KEY_secval))
        {
            if (strlen(equals) < MAX_KEY_LEN) strcpy(getbuff, equals);
            return;
        }
    }
}
//------------------------------------------------------------------
u32 Get_CHT_val(FIL* file,char*KEY_section,char*KEY_secval)
{
    char section[MAX_KEY_LEN] = {0};
    size_t used = 0;
    int comment = 0, selected = 0, status;
    _paramv[0] = 0;
    if (f_lseek(file, 0) != FR_OK) return 0;
    while ((status = Cht_read_line(file, buf, sizeof buf)) > 0)
    {
        char *value = buf, *equals;
        size_t count;
        Cht_compact(buf, &comment);
        if (!buf[0]) continue;
        if (buf[0] == '[')
        {
            if (selected) return used;
            if (!Cht_section(buf, section)) return 0;
            continue;
        }
        if (buf[0] == '-' && buf[1] == '-') break;
        equals = strchr(buf, '=');
        if (equals)
        {
            if (selected) return used;
            *equals = 0;
            selected = !strcmp(section, KEY_section) && !strcmp(buf, KEY_secval);
            value = equals + 1;
        }
        if (!selected) continue;
        count = strlen(value);
        if (count >= sizeof _paramv - used) { _paramv[0] = 0; return 0; }
        memcpy(_paramv + used, value, count + 1);
        used += count;
    }
    if (status < 0) { _paramv[0] = 0; return 0; }
    return used;
}
//------------------------------------------------------------------
u32 Get_all_Section_val(FIL* file)
{
    char section[MAX_KEY_LEN] = {0};
    u32 count = 0;
    int comment = 0, status;
    if (f_lseek(file, 0) != FR_OK) return 0;
    while ((status = Cht_read_line(file, buf, sizeof buf)) > 0)
    {
        char *equals;
        size_t len;
        Cht_compact(buf, &comment);
        if (!buf[0]) continue;
        if (buf[0] == '-' && buf[1] == '-') break;
        memset(&tmpCHTFS, 0, sizeof tmpCHTFS);
        if (buf[0] == '[')
        {
            if (!Cht_section(buf, section)) return 0;
            strcpy(tmpCHTFS.LINEname, section);
            tmpCHTFS.is_section = 1;
        }
        else
        {
            equals = strchr(buf, '=');
            if (!equals || !section[0]) continue;
            len = equals - buf;
            if (!len || len >= sizeof tmpCHTFS.LINEname) return 0;
            memcpy(tmpCHTFS.LINEname, buf, len);
        }
        tmpCHTFS.len = strlen(tmpCHTFS.LINEname);
        if (count >= MAX_CHT_LINES) return 0;
        dmaCopy(&tmpCHTFS, &((FM_CHT_LINE*)pCHTbuffer)[count++], sizeof tmpCHTFS);
    }
    return status < 0 ? 0 : count;
}
//------------------------------------------------------------------
void Show_KEY_val(u32 total,u32 Select,u32 showoffset)
{
	u32 need_show;	
	u32 line;
	//char buffer_temp[128]={0};
	
	char msg[256];
	
	u32 X_offset=15;
	u32 Y_offset=20;
	u32 line_x = 14;
	//u32 str_len;
	u16 name_color;
	
	if (total > MAX_CHT_LINES || showoffset >= total) return;
	need_show = total - showoffset;
	if (need_show > 10) need_show = 10;
		
	for(line=0;line<need_show;line++)
	{
		if(line== Select)
			name_color = gl_color_selected;
		else
			name_color = gl_color_text;
			
		u8 select	= ((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].select;
		
		if( ((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].is_section==1)
		{
			Clear(X_offset+3, Y_offset+line*line_x+4, 4, 4, gl_color_text, 1);//section flag
			
			sprintf(msg,"%s",((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname);		
			
			//int res = utf8_check(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname,strlen(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname));
			//DEBUG_printf(" %x",res);
		
			//DEBUG_printf(" %x %x %x %x ",((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname[0],((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname[1],((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname[2],((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname[3]);
	
			//if(res==1)
			//{
				//Utf8ToGb2312(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname,strlen(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname),buffer_temp);
				//sprintf(msg,"%s ",buffer_temp);
			//}
			
			DrawHZText12(msg,30,X_offset+13,Y_offset+line*line_x, name_color,1);					
		}
		else
		{
			VBlankIntrWait();	
			Draw_select_icon(X_offset+13,Y_offset+line*line_x,select)	;
				
			sprintf(msg,"%s",((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname);	
			
			/*int res = utf8_check(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname,strlen(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname));
			if(res==1)
			{
				Utf8ToGb2312(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname,strlen(((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].LINEname),buffer_temp);
				sprintf(msg,"%s ",buffer_temp);
			}*/
			
			DrawHZText12(msg,30,X_offset+15+13,Y_offset+line*line_x,name_color,1);	
			//sprintf(msg,"%s",((FM_CHT_LINE*)pCHTbuffer)[showoffset+line].KEY_val);	
			//DrawHZText12(msg,20,X_offset+15+13+60,Y_offset+line*line_x,name_color,1);				
		}
			
	}		
}
//------------------------------------------------------------------
unsigned long str2hex( char*str)
{
	unsigned long sum=0;
	unsigned long i;
	int len = strlen(str);
	
	if(len >8) return 0;
	for(i=0;i<len;i++)
	{
		if(str[i] >= '0' && str[i] <= '9')
			sum = sum*16 + str[i]-'0';
		else if(str[i] >= 'a' && str[i] <= 'f')
			sum = sum*16 + str[i]-0x57;
		else if(str[i] >= 'A' && str[i] <= 'F')
			sum = sum*16 + str[i]-0x37;										
	}
	return sum;
}
//------------------------------------------------------------------
static u8 Analyze_KEYVAL(FIL* file,u32 total)
{
    FM_CHT_LINE *lines = (FM_CHT_LINE*)pCHTbuffer;
    u32 section = 0;
    int have_section = 0;
    gl_cheat_count = 0;
    if (total > MAX_CHT_LINES) return 12;
    for (u32 line = 0; line < total; line++)
    {
        const char *value;
        u32 length, pos = 0;
        if (lines[line].is_section) { section = line; have_section = 1; continue; }
        if (!lines[line].select) continue;
        if (!have_section) goto invalid;
        length = Get_CHT_val(file, lines[section].LINEname, lines[line].LINEname);
        if (!length) goto invalid;
        value = _paramv;
        while (pos < length)
        {
            u32 address = 0, digits = 0, offset = 0;
            while (pos < length && value[pos] != ',')
            {
                u8 digit = HexToChar(value[pos++]);
                if (digit > 15 || ++digits > 8) goto invalid;
                address = address * 16 + digit;
            }
            if (!digits || pos == length) goto invalid;
            pos++;
            while (1)
            {
                u32 byte = 0;
                digits = 0;
                while (pos < length && value[pos] != ',' && value[pos] != ';')
                {
                    u8 digit = HexToChar(value[pos++]);
                    if (digit > 15 || ++digits > 2) goto invalid;
                    byte = byte * 16 + digit;
                }
                if (!digits || gl_cheat_count >= MAX_CHEAT_ENTRIES ||
                    address > 0xFFFFFFFFu - offset) goto invalid;
                u32 target = address + offset++;
                /* Normalize absolute RAM addresses to the existing flat format.
                   Flat 48000..4FFFF still mirrors the first IWRAM window. */
                if (target >= 0x02000000 && target <= 0x0203FFFF)
                    target -= 0x02000000;
                else if (target >= 0x03000000 && target <= 0x03007FFF)
                    target = target - 0x03000000 + 0x40000;
                else if (target > 0x4FFFF) goto invalid;
                /* Check each byte, including runs crossing into the addon
                   latch, IRQ vector, BIOS flags or relocated IRQ pointer. */
                if (target >= 0x40000 && (target & 0x7FFF) >= 0x7FE0) {
                    gl_cheat_count = 0;
                    return 11;
                }
                pCHEAT[gl_cheat_count].address = target;
                pCHEAT[gl_cheat_count++].VAL = byte;
                if (pos == length) break;
                if (value[pos++] == ';') break;
            }
        }
    }
    return 0;
invalid:
    gl_cheat_count = 0;
    return 12;
}
//------------------------------------------------------------------
u32 Check_count(u32 all_count)
{
	u32 count=0;
	u32 Line;
	if (all_count > MAX_CHT_LINES) return 0;
	for(Line=0;Line<all_count;Line++)
	{
		if (((FM_CHT_LINE*)pCHTbuffer)[Line].is_section &&
            strcmp(((FM_CHT_LINE*)pCHTbuffer)[Line].LINEname,"GameInfo") == 0)
			break;
			
		count++;	
		//if(count>512)
			//break;
	}
	return count;
}
//------------------------------------------------------------------
unsigned char HexToChar(unsigned char bChar)  
{  
    if((bChar>=0x30)&&(bChar<=0x39))  
    {  
        bChar -= 0x30;  
    }  
    else if((bChar>=0x41)&&(bChar<=0x46)) // Capital  
    {  
        bChar -= 0x37;  
    }  
    else if((bChar>=0x61)&&(bChar<=0x66)) //littlecase  
    {  
        bChar -= 0x57;  
    }  
    else   
    {  
        bChar = 0xff;  
    }  
    return bChar;  
}  
//------------------------------------------------------------------
u32 Change2cht_folder(u32 chtname)
{
	TCHAR chtnamebuf[100];
	u32 res;
	TCHAR* folder_name;
	TCHAR currentpath[256];
	memset(currentpath,00,256);
	
	memset(chtnamebuf,0x00,100);
	sprintf(chtnamebuf,"%d%d%d%d",HexToChar(((u8*)&chtname)[0]),HexToChar(((u8*)&chtname)[1]),HexToChar(((u8*)&chtname)[2]),HexToChar(  ((u8*)&chtname)[3] )  );
	u32 num=atoi(chtnamebuf);
	//DEBUG_printf("num =%d", num);					
	if(num < 200){
		folder_name = (TCHAR*)"0000";
	}
	else if(num < 400){
		folder_name = (TCHAR*)"0200";
	}
	else if(num < 600){
		folder_name = (TCHAR*)"0400";
	}			
	else if(num < 800){
		folder_name = (TCHAR*)"0600";
	}
	else if(num < 1000){
		folder_name = (TCHAR*)"0800";
	}
	else if(num < 1200){
		folder_name = (TCHAR*)"1000";
	}			
	else if(num < 1400){
		folder_name = (TCHAR*)"1200";
	}	
	else if(num < 1600){
		folder_name = (TCHAR*)"1400";
	}
	else if(num < 1800){
		folder_name = (TCHAR*)"1600";
	}			
	else if(num < 2000){
		folder_name = (TCHAR*)"1800";
	}				
	else if(num < 2200){
		folder_name = (TCHAR*)"2000";
	}
	else if(num < 2400){
		folder_name = (TCHAR*)"2200";
	}			
	else if(num < 2600){
		folder_name = (TCHAR*)"2400";
	}	
	else if(num < 2800){
		folder_name = (TCHAR*)"2600";
	}				
	else {
		folder_name = (TCHAR*)"2800";
	}						
	
	
	if(gl_select_lang == 0xE1E1)//english
	{
		sprintf(currentpath,"/CHEAT/Eng/%s",folder_name);
	}
	else{		
		sprintf(currentpath,"/CHEAT/Chn/%s",folder_name);
	}
	res=f_chdir(currentpath);		
	return res;
}
//------------------------------------------------------------------
u32 Check_cheat_file(TCHAR *gamefilename)
{
    u32 GAMEID = 0, result = 0;
    UINT got = 0;
    TCHAR chtnamebuf[100];
    FRESULT status, closed;
    if (!AirReplaceExtension(chtnamebuf, sizeof chtnamebuf, gamefilename, "cht")) return 0;
    if (f_open(&gfile, gamefilename, FA_READ) != FR_OK) return 0;
    status = f_lseek(&gfile, 0xAC);
    if (status == FR_OK) status = f_read(&gfile, &GAMEID, 4, &got);
    closed = f_close(&gfile);
    if (status != FR_OK || got != 4 || closed != FR_OK || !GAMEID) return 0;
    if (f_chdir("/CHEAT") != FR_OK) return 0;
    if (f_open(&gfile, chtnamebuf, FA_READ) == FR_OK)
        return f_close(&gfile) == FR_OK ? 0x0000FFFF : 0;
    if (f_open(&gfile, "GameID2cht.bin", FA_READ) != FR_OK) return 0;
    {
        FSIZE_t size = f_size(&gfile);
        u32 *entries = (u32*)pReadCache;
        if (size % 8) { f_close(&gfile); return 0; }
        if (size > 0x10000) size = 0x10000;
        status = f_read(&gfile, entries, (UINT)size, &got);
        closed = f_close(&gfile);
        if (status != FR_OK || got != size || closed != FR_OK) return 0;
        for (u32 i = 0; i < size/4; i += 2)
            if (entries[i] == GAMEID) { result = entries[i+1]; break; }
    }
    if (!result || Change2cht_folder(result) != FR_OK) return 0;
    snprintf(chtnamebuf, sizeof chtnamebuf, "%d%d%d%d.cht",
             HexToChar(((u8*)&result)[0]), HexToChar(((u8*)&result)[1]),
             HexToChar(((u8*)&result)[2]), HexToChar(((u8*)&result)[3]));
    if (f_open(&gfile, chtnamebuf, FA_READ) != FR_OK) return 0;
    return f_close(&gfile) == FR_OK ? result : 0;
}
//---------------------------------------------------------------------------------
void Show_num(u32 totalcount,u32 select)
{
	char msg[20];
	Clear(186, 3, 7*6, 15, gl_color_chtBG, 1);
	sprintf(msg,"[%03lu/%03lu]",select,totalcount);

	DrawHZText12(msg,0,182,3, gl_color_text,1);
}
//------------------------------------------------------------------
void Open_cht_file(TCHAR *gamefilename,u32 havecht)
{
    TCHAR chtnamebuf[100];
    char title[MAX_KEY_LEN] = {0};
    FM_CHT_LINE *lines = (FM_CHT_LINE*)pCHTbuffer;
    u32 total, selected = 0, offset = 0;
    int redraw = 1;
    u8 error = 0;
    gl_cheat_count = 0;
    if (havecht == 0x0000FFFF)
    {
        if (f_chdir("/CHEAT") != FR_OK ||
            !AirReplaceExtension(chtnamebuf, sizeof chtnamebuf, gamefilename, "cht")) return;
    }
    else
    {
        if (Change2cht_folder(havecht) != FR_OK) return;
        snprintf(chtnamebuf, sizeof chtnamebuf, "%d%d%d%d.cht",
                 HexToChar(((u8*)&havecht)[0]), HexToChar(((u8*)&havecht)[1]),
                 HexToChar(((u8*)&havecht)[2]), HexToChar(((u8*)&havecht)[3]));
    }
    if (f_open(&gfile, chtnamebuf, FA_READ) != FR_OK) return;
    Get_KEY_val(&gfile, "GameInfo", "Name", title);
    total = Check_count(Get_all_Section_val(&gfile));
    while (selected < total && lines[selected].is_section) selected++;
    if (selected >= total) { f_close(&gfile); return; }
    Clear(0, 0, 240, 160, gl_color_chtBG, 1);
    Clear(0, 18, 240, 1, gl_color_selected, 1);
    DrawHZText12(title, 30, 2, 4, gl_color_text, 1);
    setRepeat(15, 1);
    while (1)
    {
        u16 pressed, released, repeat;
        VBlankIntrWait();
        if (redraw)
        {
            if (selected < offset) offset = selected;
            if (selected >= offset + 10) offset = selected - 9;
            Clear(0, 19, 240, 141, gl_color_chtBG, 1);
            Show_KEY_val(total, selected-offset, offset);
            Show_num(total, selected+1);
            redraw = 0;
        }
        scanKeys();
        pressed = keysDown(); released = keysUp(); repeat = keysDownRepeat();
        if (released & KEY_B) { error = Analyze_KEYVAL(&gfile, total); break; }
        if (repeat & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
        {
            int direction = (repeat & (KEY_UP | KEY_LEFT)) ? -1 : 1;
            int candidate = selected;
            int step = (repeat & (KEY_LEFT | KEY_RIGHT)) ? 10 : 1;
            candidate += direction * step;
            if (candidate < 0) candidate = 0;
            if ((u32)candidate >= total) candidate = total - 1;
            while (candidate >= 0 && (u32)candidate < total && lines[candidate].is_section)
                candidate += direction;
            if (candidate >= 0 && (u32)candidate < total) selected = candidate;
            redraw = 1;
        }
        else if (pressed & KEY_A)
        {
            u32 first = selected, last = selected + 1;
            u8 choice = !lines[selected].select;
            while (first && !lines[first-1].is_section) first--;
            while (last < total && !lines[last].is_section) last++;
            for (u32 i = first; i < last; i++) lines[i].select = 0;
            lines[selected].select = choice;
            redraw = 1;
        }
    }
    if (f_close(&gfile) != FR_OK) { gl_cheat_count = 0; error = 1; }
    if (error) Show_error_num(error);
}
