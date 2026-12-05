/* Unofficial AIR A02 review (2026-11-22): modified reliability, bounds, or IO handling; see AUDIT_A02.md. */
/* AIR A02 (2026-11-22): validate calendar/settings data and preserve persisted fields. */
#include <gba_systemcalls.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gba_base.h>
#include <gba_input.h>

#include "ez_define.h"
#include "lang.h"
#include "ezkernel.h"
#include "RTC.h"
#include "draw.h"
#include "air_theme.h"
#include "Ezcard_OP.h"

//extern const unsigned char __attribute__((aligned(4)))gImage_SET[76800];
extern u16 gl_select_lang;
//extern u16 gl_engine_sel;
extern u16 gl_show_Thumbnail;
//extern u16 gl_ingame_RTC_open_status;
extern u16 gl_auto_save_sel;
extern u16 gl_ModeB_init;


extern void CheckSwitch(void);
extern void CheckLanguage(void);
int save_setw_info(void);

u16 SET_info_buffer[0x100] EWRAM_BSS;

#define	K_A		 	 (0)
#define	K_B		 	 (1)
#define	K_SELECT (2)
#define	K_START  (3)
#define	K_RIGHT	 (4)
#define	K_LEFT	 (5)
#define	K_UP		 (6)
#define	K_DOWN	 (7)
#define	K_R		   (8)
#define	K_L		 	 (9)



u16 v_reset;

u16 v_cheat;
u16 language_sel;	


u16 auto_save_sel;
u16 ModeB_INIT;


//---------------------------------------------------------------------------------
void Draw_select_icon(u32 X,u32 Y,u32 mode)
{
	
	Clear(X+2, Y+2, 8, 8, gl_color_text, 1);
	Clear(X+3, Y+3, 6, 6, AIR_UI_BG, 1);
	if(mode)
		Clear(X+4, Y+4, 4, 4, gl_color_selected, 1);
}
//---------------------------------------------------------------------------------
static void ReadSettingsClock(u8 *time)
{
    static const u8 mask[7] = {0xff, 0x1f, 0x3f, 0x07, 0x3f, 0x7f, 0x7f};
    rtc_enable();
    rtc_get(time);
    rtc_disenable();
    for (unsigned i = 0; i < 7; ++i) time[i] = UNBCD(time[i] & mask[i]);
    rtc_normalize_datetime(time);
}

static void DrawSettingsClock(const u8 *time, unsigned field, unsigned x, unsigned y)
{
    static const u8 start[] = {0, 5, 8, 11, 14, 17, 20};
    static const u8 width[] = {4, 2, 2, 2, 2, 2, 3};
    const char *const weekdays[] = {gl_Sun, gl_Mon, gl_Tues, gl_Wed, gl_Thur, gl_Fri, gl_Sat};
    char text[32];
    snprintf(text, sizeof text, "%04u/%02u/%02u %02u:%02u:%02u %s",
             2000u + time[_YEAR], time[_MONTH], time[_DAY], time[_HOUR],
             time[_MIN], time[_SEC], weekdays[time[_WKD]]);
    DrawClockText((const u16 *)gImage_SET, x, y, AIR_SETTINGS_CLOCK_WIDTH, text,
                  field < 7 ? start[field] * 6 : 0, field < 7 ? width[field] * 6 : 0);
}

u32 Setting_window(void)
{
	u16 keys;
	u32 line;
	u32 select;
	u32 Set_OK=0;
	u32 Set_OK_line=0;
	
	u8 edit_pos=0;
	//u32 i; 
	u32 currstate=0;
	
	char msg[128];
	u16 clean_color;
    unsigned clock_countdown = 0;
	u32 re_show=1;

	u32 addon_sel=2;
	
	
	 
    u8 datetime[7] = {0};
	u8 edit_datetime[7]={0};
	

	u8 lang_pos = 1;
	u8 auto_save_pos = 1;	
	u8 ModeB_pos = 2;
		
	
	select = 0;
	u32 y_offset = 34;
	u32 set_offset = 1;
	u32 x_offset = set_offset+9*6+3;
	
	u32 line_x = 17;
	u32 line_MAX = 5;
			
reload_settings:
	if(gl_select_lang == 0xE1E1)
	{
		language_sel = 0;
	}
	else
	{
		language_sel = 1;
	}	
	v_reset = Read_SET_info(address_v_reset);

	v_cheat = Read_SET_info(address_v_cheat);
	if( (v_reset != 0x0) && (v_reset != 0x1))
	{
		v_reset = 0x0;
	}
	if( (v_cheat != 0x0) && (v_cheat != 0x1))
	{
		v_cheat = 0x0;
	}
	

	//engine_sel = gl_engine_sel;
	auto_save_sel = (gl_auto_save_sel <= 1) ? gl_auto_save_sel : 1;
	ModeB_INIT = (gl_ModeB_init <= 1) ? gl_ModeB_init : 1;
	
	while(1)
	{
		VBlankIntrWait(); 	
		
		currstate = Set_OK;
		if(re_show)
		{	
			//
			DrawHZText12(gl_time,0,set_offset,y_offset,gl_color_selected,1);	

			//
			DrawHZText12(gl_addon,0,set_offset,y_offset+line_x,gl_color_selected,1);	
			
				Draw_select_icon(x_offset,y_offset+line_x,v_reset);
				DrawHZText12(gl_reset,0,x_offset+15,y_offset+line_x,(addon_sel==0)?gl_color_selected:gl_color_text,1);	
			
				Draw_select_icon(x_offset+12*6,y_offset+line_x,v_cheat);
				DrawHZText12(gl_cheat,0,x_offset+12*6+15,y_offset+line_x,(addon_sel==1)?gl_color_selected:gl_color_text,1);
			
			//		
			DrawHZText12(gl_language,0,set_offset,y_offset+line_x*2,gl_color_selected,1);			
				Draw_select_icon(x_offset,y_offset+line_x*2,(language_sel == 0x0));
				Draw_select_icon(x_offset+12*6,y_offset+line_x*2,(language_sel == 0x1));	
				DrawHZText12(gl_en_lang,0,x_offset+15,y_offset+line_x*2,((language_sel==0)&&currstate&& (2== select))?gl_color_selected:gl_color_text,1);
				DrawHZText12(gl_zh_lang,0,x_offset+12*6+15,y_offset+line_x*2,((language_sel==1)&&currstate&& (2== select))?gl_color_selected:gl_color_text,1);			
			
			//
						
			DrawHZText12(gl_save,0,set_offset,y_offset+line_x*3,gl_color_selected,1);
				Draw_select_icon(x_offset,y_offset+line_x*3,(auto_save_sel == 0x1));
				DrawHZText12(gl_auto_save,0,x_offset+15,y_offset+line_x*3,(auto_save_pos==0)?gl_color_selected:gl_color_text,1);	

			//
			DrawHZText12(gl_modeB_INITstr,0,set_offset,y_offset+line_x*4,gl_color_selected,1);
			
				Draw_select_icon(x_offset,y_offset+line_x*4,(ModeB_INIT == 0x0));
				DrawHZText12(gl_modeB_RUMBLE,0,x_offset+15,y_offset+line_x*4,(ModeB_pos==0)?gl_color_selected:gl_color_text,1);									
				Draw_select_icon(x_offset+12*6,y_offset+line_x*4,(ModeB_INIT == 0x1));
				DrawHZText12(gl_modeB_LINK,0,x_offset+12*6+15,y_offset+line_x*4,(ModeB_pos==1)?gl_color_selected:gl_color_text,1);	
					
					
					
			DrawHZText12(gl_select_lang == 0xE1E1 ? "A Edit / OK   B Back   L/R Pages" : "A ±à¼­/È·¶¨   B ·µ»Ø   L/R ·­Ò³", 37, 6, 139, AIR_UI_MUTED, 1);
			u32 offsety;
			for(line=0;line<line_MAX;line++)
			{
				if(Set_OK==1)
				{
					if((line== select) && (0== select)&& (edit_pos==7))
						clean_color = gl_color_btn_clean;					
					else if((line== select) && (1== select) && (addon_sel==2)) 
						clean_color = gl_color_btn_clean;	
					else if((line== select) && (2== select) && (lang_pos==1)) 
						clean_color = gl_color_btn_clean;	
					else if((line== select) && (3== select) && (auto_save_pos==1)) 
						clean_color = gl_color_btn_clean;	
					else if((line== select) && (4== select) && (ModeB_pos==2)) 
						clean_color = gl_color_btn_clean;							
					
					else 
						clean_color = gl_color_MENU_btn;
				}		
				else
				{
					if(line== select)
						clean_color = gl_color_btn_clean;
					else 
						clean_color = gl_color_MENU_btn;
				}	
				offsety = y_offset + line*line_x;
				//if(line>1) offsety += line_x; 
					
				Clear(202,offsety-2 ,30,14,clean_color,1);	
				
				if(Set_OK && (line == Set_OK_line)){
					sprintf(msg,"%s",gl_ok_btn);
				}
				else {
					sprintf(msg,"%s",gl_set_btn);
				}
				DrawHZText12(msg,0,200+5,offsety,gl_color_text,1);	
						
			}						
		}		
			
		switch(currstate) {
			case 0: //initial state
                if (re_show || !clock_countdown) {
                    u8 sample[7];
                    ReadSettingsClock(sample);
                    if (re_show || memcmp(sample, datetime, sizeof datetime))
                        DrawSettingsClock(sample, 7, x_offset, y_offset);
                    memcpy(datetime, sample, sizeof datetime);
                    clock_countdown = 7;
                } else {
                    --clock_countdown;
                }
				re_show = 0;		
				scanKeys();
				keys = keysUp();//keysDown();
				if (keys & KEY_B) return 0;
				if (keys & KEY_A) {//set
                    edit_pos = 0;
					Set_OK_line = select;
					Set_OK = 1;//!Set_OK;
					re_show=1;

                    memcpy(edit_datetime, datetime, sizeof edit_datetime);

					if(select==1)
					{
						addon_sel = 0;
					}	
					else if(select==3)
					{								
						auto_save_pos = 0;
					}
					else if(select==4)
					{								
						ModeB_pos = 0;
					}				

				}
				else if (keys  & KEY_DOWN){  
					if(select < (line_MAX-1)){
						select++;		
						re_show=1;
					}
				}
				else if(keys & KEY_UP){
					if(select){
						select--;
						re_show=1;
					}
				}  	
				else if(keys & KEY_L) {
					return 0;
				}
				else if(keys & KEY_R) {
					return 1;
				}
				break	;
			case 1: //edit state	
				//if(Set_OK_line==0) {														
					if(re_show)
					{																
						if(select ==0){
							rtc_normalize_datetime(edit_datetime);
                            DrawSettingsClock(edit_datetime, edit_pos, x_offset, y_offset);
						}
						
						
					}
					re_show = 0;		
					scanKeys();
					keys = keysUp();//keysDown();
					u16 keysrepeat = keysDownRepeat();
					if (keys & KEY_B) {
                        Set_OK = 0;
                        addon_sel = ModeB_pos = 2;
                        auto_save_pos = 1;
                        re_show = 1;
                        goto reload_settings;
                    }
                    if(keysrepeat & (KEY_UP | KEY_DOWN)) {
                        if (select == 0 && edit_pos < 7) {
                            /* The displayed field order differs from the RTC byte order. */
                            static const u8 field[] = {_YEAR, _MONTH, _DAY, _HOUR, _MIN, _SEC, _WKD};
                            static const u8 max[] = {99, 12, 31, 23, 59, 59, 6};
                            u8 low = edit_pos == 1 || edit_pos == 2;
                            u8 high = edit_pos == 2 ?
                                rtc_days_in_month(edit_datetime[_YEAR], edit_datetime[_MONTH]) :
                                max[edit_pos];
                            u8 *value = &edit_datetime[field[edit_pos]];
                            if (keysrepeat & KEY_UP)
                                *value = *value == high ? low : *value + 1;
                            else
                                *value = *value == low ? high : *value - 1;
                            re_show = 1;
                        }
                    } else if(keys & KEY_RIGHT) {
						if(select ==0){
							if(edit_pos==7) {
								edit_pos=0;
							} else {
								edit_pos++;
							}
						}
						else if(select ==1) 
						{
							if(addon_sel<2){
								addon_sel ++;
							}
						}
						else if(select ==2) //lang
						{
							language_sel = 1;								
						}
						else if(select ==3)//auto save
						{
							auto_save_pos = 1;
						}
						else if	(select ==4)
						{
							if(ModeB_pos<2){
								ModeB_pos ++;
							}
						}

						re_show = 1;	
					}
					else if(keys & KEY_LEFT) {
						if(select ==0){
							if(edit_pos==0) {
								edit_pos=7;
							} else {
								edit_pos--;
							}
						}
						else if(select ==1) 
						{
							if(addon_sel){
								addon_sel --;
							}		
						}
						else if(select ==2) //lang
						{
								language_sel = 0;
						}						
						else if(select ==3)//auto save
						{
								auto_save_pos = 0;
						}
						else if(select ==4)	
						{
							if(ModeB_pos){
								ModeB_pos--;
							}
						}	

						re_show = 1;	
					} else if(keys & KEY_A) {
						if((0== select) && (edit_pos==7)){
							rtc_enable();
							rtc_set(edit_datetime);
							rtc_disenable();
							delay(0x200);
							Set_OK = 0;//!Set_OK;
						}
						else if(select == 1) 
						{
							switch(addon_sel)
							{
								case 0:v_reset = !v_reset;break;
								case 1:v_cheat = !v_cheat;break;	
								case 2:
									{
										if (!save_setw_info()) return 0;
										CheckSwitch(); //read again  
										Set_OK = 0;	
										break;							
									}
							}	
						}
						else if(select == 2) 
						{
							if (!save_setw_info()) return 0;
							CheckLanguage(); //read again    	
							RestoreClockBackdrop(gImage_SET, 20, x_offset, y_offset, AIR_SETTINGS_CLOCK_WIDTH);
							Set_OK = 0;													
						}
						else if(select == 3) 
						{
							switch(auto_save_pos)
							{
								case 0:auto_save_sel = !auto_save_sel;break;
								case 1:
									{
										if (!save_setw_info()) return 0;
										Set_OK = 0;	
										gl_auto_save_sel = Read_SET_info(address_auto_save_sel);
										if( (gl_auto_save_sel != 0x0) && (gl_auto_save_sel != 0x1))
										{
											gl_auto_save_sel = 0x1;
										}
										break;							
									}
							}	
						}
						else if(select == 4) 
						{
							switch(ModeB_pos)
							{
								case 0:ModeB_INIT = 0;break;
								case 1:ModeB_INIT = 1;break;
								//case 2:ModeB_INIT = 2;break;	
								case 2:
									{
										if (!save_setw_info()) return 0;
										gl_ModeB_init = ModeB_INIT;
										Set_OK = 0;	
										break;
									}
							}
						}		
		
						re_show = 1;
					}
				break	;			
		}//end switch 		
	}//end while(1)
}
//---------------------------------------------------------------------------------
int save_setw_info(void)
{
	u32 address;
	/* Preserve all 512 persisted bytes, including reserved fields. */
	for (address = 0; address < 0x200 / sizeof(u16); address++)
		SET_info_buffer[address] = Read_SET_info(address);
		
	if(language_sel == 0x0){//english						
		SET_info_buffer[address_language] = 0xE1E1;
	}
	else{					
		SET_info_buffer[address_language] = 0xE2E2;
	}	
	
	SET_info_buffer[address_v_reset] = v_reset;
	SET_info_buffer[address_v_cheat] = v_cheat;	
	
	SET_info_buffer[address_show_Thumbnail] = gl_show_Thumbnail;		
	
	SET_info_buffer[address_auto_save_sel] = auto_save_sel;
	SET_info_buffer[address_ModeB_INIT] = ModeB_INIT;	
	

	for (address = 0; address < 0x200 / sizeof(u16); address++)
		if (SET_info_buffer[address] != Read_SET_info(address)) break;
	if (address == 0x200 / sizeof(u16)) return 1;
	if (Save_SET_info(SET_info_buffer, sizeof SET_info_buffer)) return 1;

	/* Preserve live values and leave the editor after a failed write. */
	Show_error_num(0x16);
	return 0;
}