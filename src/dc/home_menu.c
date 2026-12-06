/* The home game's mode menu, the system's task 3: the modes on its grid, the kinds of team and the
   network's choice, each mode started, and the sides' decide and cancel buttons; and its works: the
   frame, the grid, the covers and the cursor, the pieces that follow the cursor and the picture of the
   mode it is on, and a mode's choices slid in and out beside it as they open. */
#include "dc.h"
#include "scr.h"
#include "player.h"
#include "call.h"
#include "shinobi.h"
#ifdef HOST_PORT
extern void secret_all_open( void ) ;	/* every secret of the options opened (o_sub1.c) */
#endif

extern void *memset( void *s, int c, unsigned long n ) ;
extern int soft_reset_ck( int game ) ;
extern void pause_init( void ) ;
extern void nfInit( int mode ) ;
extern void sdStreamStopN( void ) ;
extern void home_help_disp( void ) ;	/* the mode's help */
extern void home_win_disp( VEC3 pos, VEC2 cen ) ;	/* the warnings' window */
extern void scene_file_set( int no ) ;
extern void sel_item00_set( void ) ;
extern void sdStreamFadeOutN( Uint16 time ) ;
extern void game_start( int side ) ;	/* the home attract's: a side starts a game */
extern void training_init( void ) ;
extern void ReplayModeMain( void ) ;
extern void col_edit( void ) ;
extern void groove_edit( void ) ;
extern void net_menu( void ) ;
void cs_menu_003( PLAYER_WORK *w ) ;
void cs_menu_004( PLAYER_WORK *w ) ;
void cs_menu_005( PLAYER_WORK *w ) ;
void cs_menu_006( PLAYER_WORK *w ) ;
void cs_menu_007( PLAYER_WORK *w ) ;
void menu_model_set00( void ) ;
void menu_model_set01( void ) ;

extern Uint8 rp_from_end ;

void home_menu( void ) ;
void cs_main_menu00( void ) ;
void cs_main_menu01( void ) ;
void home_menu_fade( void ) ;
void cs_main_menu03( void ) ;
void cs_main_menu31( void ) ;
void cs_main_menu04( void ) ;
void cs_main_menu05( void ) ;
void cs_main_menu06( void ) ;
void cs_main_menu08( void ) ;
void cs_main_menu09( void ) ;
static int home_menu_move( Sint8 dir, Sint8 no ) ;
static int home_menu_port_ck( void ) ;
static Sint8 home_decide_side( void ) ;
static void home_obj_set( void ) ;
Uint16 decide_sw_get( Sint8 side ) ;
int sw_decide_ck( Sint8 side ) ;
int decide_ck( void ) ;
int sw_cancel_ck( Sint8 side ) ;
int cancel_ck( void ) ;
void home_menu_return( void ) ;
int cancel_side_ck( void ) ;
void home_obj_main( PLAYER_WORK *w ) ;
void cs_menu_000( PLAYER_WORK *w ) ;
void cs_menu_001( PLAYER_WORK *w ) ;
static void home_cursor_set( PLAYER_WORK *w ) ;
static void home_cursor_blink( PLAYER_WORK *w ) ;
void cs_menu_002( PLAYER_WORK *w ) ;

static Sint16 unk_8C265250 ;
static Sint8 mode_no ;		/* the mode the cursor is on */
static Sint8 mode_max ;		/* the modes on the menu */
static const Sint8 *mode_tbl ;	/* and which they are */

/* each mode's place on the grid */
VEC3 home_pos[9] = {
	{ -49.639f, 27.546f, -74.98f }, { -16.546f, 27.546f, -74.98f }, { 16.546f, 27.546f, -74.98f },
	{ -33.093f, 11.0f, -74.98f }, { 0.0f, 11.0f, -74.98f }, { 49.639f, -5.546f, -74.98f },
	{ 33.093f, 11.0f, -74.98f }, { -16.546f, -5.546f, -74.98f }, { 16.546f, -5.546f, -74.98f },
} ;

/* the cursor's place while a mode's choices are open, a table of one */
VEC3 home_sub_pos[1] = { { -32.65f, 10.6f, -74.98f } } ;

/* the modes left off the menu (none) and the menu's modes, without and with the grooves' edit */
static const Sint8 mode_skip[] = { -1 } ;
static const Sint8 mode_tbl_8[8] = { 0, 1, 2, 3, 5, 6, 7, 8 } ;
static const Sint8 mode_tbl_9[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 } ;

/* the modes' help, two lines each */
static char *home_msg[33] = {
	/* arcade: the usual fight with the CPU, which may be joined */
	"\x92\xca\x8f\xed\x82\xcc\x82\x62\x82\x6f\x82\x74\x91\xce\x90\xed\x82\xaa\x8e\x6e\x82\xdc\x82\xe8\x82\xdc\x82\xb7\x81\x42",
	"\x93\x72\x92\x86\x97\x90\x93\xfc\x89\xc2\x94\x5c\x82\xc5\x82\xb7\x81\x42",
	/* survival: how many CPU fighters a vitality beats */
	"\x8c\xc0\x82\xe7\x82\xea\x82\xbd\x91\xcc\x97\xcd\x82\xc5\x81\x41\x82\x62\x82\x6f\x82\x74\x83\x4c\x83\x83\x83\x89\x83\x4e\x83\x5e\x81\x5b\x82\xf0",
	"\x82\xc7\x82\xea\x82\xbe\x82\xaf\x93\x7c\x82\xb9\x82\xe9\x82\xa9\x8b\xa3\x82\xa4\x83\x82\x81\x5b\x83\x68\x82\xc5\x82\xb7\x81\x42",
	/* versus: two players, its replays may be saved */
	"\x82\x51\x90\x6c\x91\xce\x90\xed\x90\xea\x97\x70\x83\x82\x81\x5b\x83\x68\x82\xc5\x82\xb7\x81\x42",
	"\x83\x8a\x83\x76\x83\x8c\x83\x43\x83\x74\x83\x40\x83\x43\x83\x8b\x82\xcc\x95\xdb\x91\xb6\x82\xe0\x8d\x73\x82\xa6\x82\xdc\x82\xb7\x81\x42",
	/* training */
	"\x95\x4b\x8e\x45\x8b\x5a\x82\xe2\x98\x41\x91\xb1\x8b\x5a\x82\xc8\x82\xc7\x82\xf0",
	"\x97\xfb\x8f\x4b\x82\xc5\x82\xab\x82\xe9\x83\x82\x81\x5b\x83\x68\x82\xc5\x82\xb7\x81\x42",
	/* the grooves' edit */
	"\x83\x51\x81\x5b\x83\x57\x82\xe2\x83\x56\x83\x58\x83\x65\x83\x80\x81\x41\x83\x54\x83\x75\x83\x56\x83\x58\x83\x65\x83\x80\x82\xf0",
	"\x8e\xa9\x97\x52\x82\xc9\x83\x4a\x83\x58\x83\x5e\x83\x7d\x83\x43\x83\x59\x82\xb7\x82\xe9\x82\xb1\x82\xc6\x82\xaa\x82\xc5\x82\xab\x82\xdc\x82\xb7\x81\x42",
	/* the network and the home page */
	"\x92\xca\x90\x4d\x91\xce\x90\xed\x81\x41\x83\x7a\x81\x5b\x83\x80\x83\x79\x81\x5b\x83\x57\x82\xc9",
	"\x88\xda\x93\xae\x82\xb5\x82\xdc\x82\xb7\x81\x42",
	/* the colours' and names' edit */
	"\x83\x4c\x83\x83\x83\x89\x83\x4e\x83\x5e\x81\x5b\x82\xcc\x83\x49\x83\x8a\x83\x57\x83\x69\x83\x8b\x83\x4a\x83\x89\x81\x5b\x82\xe2",
	"\x83\x49\x83\x8a\x83\x57\x83\x69\x83\x8b\x83\x6c\x81\x5b\x83\x80\x82\xf0\x8d\xec\x90\xac\x81\x45\x93\x6f\x98\x5e\x82\xb5\x82\xdc\x82\xb7\x81\x42",
	/* the replays saved in versus */
	"\x82\x75\x82\x72\x83\x82\x81\x5b\x83\x68\x82\xc5\x95\xdb\x91\xb6\x82\xb5\x82\xbd\x83\x8a\x83\x76\x83\x8c\x83\x43\x83\x74\x83\x40\x83\x43\x83\x8b\x82\xf0",
	"\x8a\xd3\x8f\xdc\x82\xb7\x82\xe9\x82\xb1\x82\xc6\x82\xaa\x82\xc5\x82\xab\x82\xdc\x82\xb7\x81\x42",
	/* options */
	"\x83\x51\x81\x5b\x83\x80\x82\xcc\x8a\x65\x8e\xed\x90\xdd\x92\xe8\x82\xf0\x95\xcf\x8d\x58\x89\xc2\x94\x5c\x82\xc5\x82\xb7\x81\x42",
	"\x81\x40",
	/* ratio: a team made by sharing out the ratio */
	"\x83\x8c\x83\x56\x83\x49\x82\xf0\x95\xaa\x94\x7a\x82\xb5\x82\xc4\x95\xd2\x90\xac\x82\xb5\x82\xbd\x83\x60\x81\x5b\x83\x80\x82\xc5\x93\xac\x82\xa2\x82\xdc\x82\xb7\x81\x42",
	"\x81\x40",
	/* single: one against one, by rounds */
	"\x82\x50\x91\xce\x82\x50\x82\xcc\x83\x89\x83\x45\x83\x93\x83\x68\x90\xa7\x82\xc5\x90\xed\x82\xa2\x82\xdc\x82\xb7\x81\x42",
	"\x81\x40",
	/* 3 on 3: teams with the ratio fixed */
	"\x83\x8c\x83\x56\x83\x49\x82\xf0\x8c\xc5\x92\xe8\x82\xb5\x82\xbd\x82\x52\x91\xce\x82\x52\x82\xcc\x83\x60\x81\x5b\x83\x80\x82\xc5\x93\xac\x82\xa2\x82\xdc\x82\xb7\x81\x42",
	"\x81\x40",
	/* survival: once against every fighter */
	"\x91\x53\x83\x4c\x83\x83\x83\x89\x83\x4e\x83\x5e\x81\x5b\x82\xc6\x82\x50\x89\xf1\x82\xb8\x82\xc2\x93\xac\x82\xa2\x82\xdc\x82\xb7\x81\x42",
	"\x81\x40",
	/* endless: until the vitality is gone */
	"\x91\xcc\x97\xcd\x82\xaa\x90\x73\x82\xab\x82\xe9\x82\xdc\x82\xc5\x96\xb3\x8c\xc0\x82\xc9\x93\xac\x82\xa2\x91\xb1\x82\xaf\x82\xdc\x82\xb7\x81\x42",
	"\x81\x40",
	/* the network: without a system file the data can't be saved */
	"\x83\x56\x83\x58\x83\x65\x83\x80\x83\x74\x83\x40\x83\x43\x83\x8b\x82\xaa\x96\xb3\x82\xa2\x8f\xea\x8d\x87\x81\x41",
	"\x8d\xec\x90\xac\x82\xb5\x82\xbd\x83\x66\x81\x5b\x83\x5e\x82\xf0\x95\xdb\x91\xb6\x82\xc5\x82\xab\x82\xdc\x82\xb9\x82\xf1\x81\x42",
	/* and data not saved may be lost; save? */
	"\x83\x6c\x83\x62\x83\x67\x83\x8f\x81\x5b\x83\x4e\x82\xc9\x93\xfc\x82\xe9\x82\xc6\x81\x41\x83\x5a\x81\x5b\x83\x75\x82\xb5\x82\xc4\x82\xa2\x82\xc8\x82\xa2",
	"\x83\x66\x81\x5b\x83\x5e\x82\xaa\x8e\xb8\x82\xed\x82\xea\x82\xe9\x82\xb1\x82\xc6\x82\xaa\x82\xa0\x82\xe8\x82\xdc\x82\xb7\x81\x42",
	"\x83\x5a\x81\x5b\x83\x75\x82\xb5\x82\xdc\x82\xb7\x82\xa9\x81\x48",
} ;

char **home_help[16] = {
	&home_msg[0], &home_msg[2], &home_msg[4], &home_msg[6], &home_msg[8], &home_msg[10], &home_msg[12],
	&home_msg[14], &home_msg[16], &home_msg[18], &home_msg[22], &home_msg[20], &home_msg[24], &home_msg[26],
	&home_msg[28], &home_msg[30],
} ;

/****************************************************************/
/*			The mode menu, each frame							*/
/****************************************************************/
void home_menu( void )
{
	static void ( *home_menu_jmp[] )( void ) = {
		cs_main_menu00, cs_main_menu01, home_menu_fade, cs_main_menu03, cs_main_menu31,
		cs_main_menu04, cs_main_menu05, cs_main_menu06, cs_main_menu08, cs_main_menu09
	} ;

	if( !soft_reset_ck( 1 ) ) home_menu_jmp[Sys->task_step]() ;
	if( Sys->task_step != 7 ){
		Work_move( 5 ) ;
		Work_move( 3 ) ;
		SysTransSet( scene_disp_c ) ;
	}
}

/* the mode each direction moves the cursor to, from each mode */
static Sint8 mode_up[9] = { 7, 8, 5, 0, 1, 6, 2, 3, 4 } ;
static Sint8 mode_down[9] = { 3, 4, 6, 7, 8, 2, 5, 0, 1 } ;
static Sint8 mode_right[9] = { 1, 2, 0, 4, 6, 7, 3, 8, 5 } ;
static Sint8 mode_left[9] = { 2, 0, 1, 6, 3, 8, 4, 5, 7 } ;

/* the menu started, with its music */
void cs_main_menu00( void )
{
	Sys->task_step = 1 ;
	Sys->timer7 = 1 ;
}

/* the menu set up: its modes, its works, and the cursor on the mode last played */
void cs_main_menu01( void )
{
	int i ;

	Sys->task_step = 2 ;
	Sys->timer0 = 40 ;
	Sys->routine_1 = 0 ;
	Sys->routine_2 = 0 ;
	Sys->timer1 = 0 ;
	Sys->timer2 = 0 ;
	Sys->timer3 = 0 ;
	Sys->timer4 = 0 ;
	Sys->home_mode = HOME_ARCADE ;
	Sys->start_char[0] = -1 ;
	Sys->start_char[1] = -1 ;
	rp_from_end = 0 ;
	unk_8C265250 = 0 ;
	mode_no = 0 ;
#ifdef HOST_PORT
	if( host_unlock ) secret_all_open() ;	/* the host's unlock = all: every secret, as the NGP link opens them */
#endif
	if( option_w.edit_open ){
		mode_max = 9 ;
		mode_tbl = mode_tbl_9 ;
	} else {
		mode_max = 8 ;
		mode_tbl = mode_tbl_8 ;
	}
	for( i = 0 ; i < mode_max ; i ++ ){
		if( mode_tbl[i] == Sys->home_mode ) break ;
		mode_no ++ ;
	}
	home_menu_move( 0, mode_no ) ;
	Palette_Init() ;
	Texture_Init() ;
	Work_init_all() ;
	replay_off() ;
	sys_conf_set() ;
	pause_init() ;
	nfInit( 0 ) ;
	load_init() ;
	cam_init( 4 ) ;
	back_color_set( 0 ) ;
	fog_init( 0 ) ;
	light_set( 0 ) ;
	scene_file_set( SCENE_HOME_MENU ) ;
	scene_file_set( SCENE_COMMON ) ;
	sel_item00_set() ;
	menu_model_set00() ;
	home_obj_set() ;
	fade_set( -1, Sys->timer0, 0 ) ;
}

/* the fade in, and the music started again */
void home_menu_fade( void )
{
	if( -- Sys->timer0 == 0 ){
		if( Sys->timer7 ){
			sdStreamStopN() ;
			bgm_load( BGM_MENU ) ;
		}
		Sys->task_step = 3 ;
		Sys->scene_no = 0 ;
	}
}

/* the cursor moved over the modes, and one chosen: those with choices open them */
void cs_main_menu03( void )
{
	Uint16 key ;
	Sint8 side ;

	Rnd() ;
	home_help_disp() ;
	home_menu_port_ck() ;
	Sys->routine_1 = 0 ;
	if( Sys->timer3 == 0 ){
		Sys->timer4 = 0 ;
		if( ( key = ( sw_work[0].rep | sw_work[1].rep | sw_work[0].on | sw_work[1].on ) & KEY_LEVER ) ){
			Sys->timer3 = 8 ;
			CpSnd_cm_sd_Req( 0x90, 8 ) ;
			if( key & KEY_UP ){
				mode_no = mode_up[mode_no] ;
				Sys->routine_1 = home_menu_move( 0, mode_no ) ;
			}
			if( key & KEY_DOWN ){
				mode_no = mode_down[mode_no] ;
				Sys->routine_1 = home_menu_move( 1, mode_no ) ;
			}
			if( key & KEY_LEFT ){
				mode_no = mode_left[mode_no] ;
				Sys->routine_1 = home_menu_move( 2, mode_no ) ;
			}
			if( key & KEY_RIGHT ){
				mode_no = mode_right[mode_no] ;
				Sys->routine_1 = home_menu_move( 3, mode_no ) ;
			}
		}
		if( cancel_ck() ){
			Sys->task_step = 5 ;
			Sys->timer0 = 90 ;
			CpSnd_cm_sd_Req( 0x93, 8 ) ;
			return ;
		}
		side = home_decide_side() ;
		if( !side ) return ;
		if( Sys->routine_1 ){
			CpSnd_cm_sd_Req( 0x94, 8 ) ;
			return ;
		}
		switch( Sys->home_mode ){
		case HOME_ARCADE: case HOME_VERSUS: case HOME_SURVIVAL:
			Sys->task_step = 4 ;
			CpSnd_cm_sd_Req( 0x92, 8 ) ;
			Sys->timer1 = 1 ;
			Sys->battle_type = 0 ;
			Sys->timer3 = 30 ;
			Sys->timer4 = 1 ;
			menu_model_set01() ;
			break ;
		case HOME_NETWORK:
			if( side & 2 ){
				CpSnd_cm_sd_Req( 0x94, 8 ) ;
				break ;
			}
			Sys->task_step = 4 ;
			CpSnd_cm_sd_Req( 0x92, 8 ) ;
			Sys->timer1 = 1 ;
			Sys->timer3 = 30 ;
			Sys->timer4 = 1 ;
			Sys->timer5 = 0 ;
			break ;
		case HOME_COLOR_EDIT: case HOME_GROOVE_EDIT:
			Sys->task_step = 4 ;
			CpSnd_cm_sd_Req( 0x92, 8 ) ;
			Sys->timer1 = 1 ;
			Sys->timer3 = 30 ;
			Sys->timer4 = 1 ;
			Sys->timer5 = 1 ;
			break ;
		default:
			CpSnd_cm_sd_Req( 0x92, 8 ) ;
			Sys->task_step = 6 ;
			Sys->timer0 = 60 ;
			Sys->pause_side = side ;
			break ;
		}
	} else {
		Sys->timer3 -- ;
	}
}

/* a mode's choices: the kind of team, or the network's choice, and the mode started */
void cs_main_menu31( void )
{
	Uint16 key ;
	VEC3 pos ;
	VEC2 cen ;
	Sint8 flag, side ;

	Rnd() ;
	home_help_disp() ;
	if( home_menu_port_ck() ){
		Sys->task_step = 3 ;
		Sys->timer3 = 30 ;
		Sys->timer1 = 0 ;
		return ;
	}
	Sys->routine_1 = 0 ;
	flag = 0 ;
	key = sw_work[0].rep | sw_work[1].rep | sw_work[0].on | sw_work[1].on ;
	if( Sys->timer3 == 0 ){
		Sys->timer4 = 1 ;
		if( cancel_ck() ){
			Sys->task_step = 3 ;
			switch( Sys->home_mode ){
			case HOME_NETWORK: case HOME_COLOR_EDIT: case HOME_GROOVE_EDIT:
				Sys->timer3 = 0 ;
				break ;
			default:
				Sys->timer3 = 30 ;
				break ;
			}
			Sys->timer1 = 0 ;
			CpSnd_cm_sd_Req( 0x93, 8 ) ;
			return ;
		}
		switch( Sys->home_mode ){
		case HOME_ARCADE: case HOME_VERSUS:
			if( key & ( KEY_UP | KEY_DOWN ) ){
				Sys->timer3 = 8 ;
				CpSnd_cm_sd_Req( 0x90, 8 ) ;
				if( key & KEY_UP ) Sys->battle_type -- ;
				if( key & KEY_DOWN ) Sys->battle_type ++ ;
				Sys->battle_type = ( Sys->battle_type + 3 ) % 3 ;
				flag = 1 ;
			}
			break ;
		case HOME_SURVIVAL:
			if( key & ( KEY_UP | KEY_DOWN ) ){
				Sys->timer3 = 8 ;
				CpSnd_cm_sd_Req( 0x90, 8 ) ;
				if( key & KEY_UP ) Sys->battle_type -- ;
				if( key & KEY_DOWN ) Sys->battle_type ++ ;
				Sys->battle_type &= 1 ;
				flag = 1 ;
			}
			break ;
		case HOME_NETWORK:
			if( key & ( KEY_LEFT | KEY_RIGHT ) ){
				Sys->timer3 = 8 ;
				CpSnd_cm_sd_Req( 0x90, 8 ) ;
				if( key & KEY_LEFT ) Sys->timer5 -- ;
				if( key & KEY_RIGHT ) Sys->timer5 ++ ;
				Sys->timer5 &= 1 ;
				flag = 1 ;
			}
			break ;
		}
		if( !flag ){
			side = home_decide_side() ;
			if( side ){
				if( Sys->home_mode == HOME_NETWORK ){
					Sys->pause_side = 1 ;
					CpSnd_cm_sd_Req( 0x92, 8 ) ;
					if( Sys->timer5 ){
						Sys->task_step = 6 ;
						Sys->timer0 = 60 ;
					} else {
						Sys->task_step = 8 ;
						Sys->timer0 = 31 ;
						fade_set( -1, 30, 1 ) ;
					}
				} else {
					CpSnd_cm_sd_Req( 0x92, 8 ) ;
					Sys->task_step = 6 ;
					Sys->timer0 = 60 ;
					Sys->pause_side = side ;
				}
			}
		}
	} else {
		Sys->timer3 -- ;
	}
	switch( Sys->home_mode ){
	case HOME_NETWORK: case HOME_COLOR_EDIT: case HOME_GROOVE_EDIT:
		pos.x = 95.0f ;
		pos.y = 105.0f ;
		pos.z = 9.7f ;
		cen.x = 315.0f ;
		cen.y = 210.0f ;
		home_win_disp( pos, cen ) ;
		break ;
	}
}

/* cancelled: the fade out, and back to the title */
void cs_main_menu04( void )
{
	if( Sys->timer0 == 31 ){
		fade_set( -1, 30, 1 ) ;
		sdStreamFadeOutN( 60 ) ;
	}
	if( -- Sys->timer0 == 0 ){
		Sys->play_mode = PLAY_DEMO ;
		Sys->task_no = 1 ;
		Sys->task_step = Sys->scene_no = Sys->routine_0 = Sys->routine_1 = Sys->routine_2 = Sys->routine_3
			= Sys->exit_flag = 0 ;
		Sys->timer0 = Sys->timer1 = Sys->timer2 = Sys->timer3 = Sys->timer4 = Sys->timer5 = Sys->timer6
			= Sys->timer7 = 0 ;
		Sys->attract_step = 5 ;
	}
}

/* decided: the fade out, and the mode chosen started */
void cs_main_menu05( void )
{
	int mode ;

	if( Sys->timer0 == 31 ){
		fade_set( -1, 30, 1 ) ;
		mode = Sys->home_mode ;
		if( mode == HOME_ARCADE || mode == HOME_SURVIVAL || mode == HOME_VERSUS || mode == HOME_TRAINING ) sdStreamFadeOutN( 60 ) ;
	}
	if( -- Sys->timer0 == 0 ){
		Sys->task_step = 7 ;
		Sys->scene_no = Sys->routine_0 = Sys->routine_1 = Sys->routine_2 = Sys->routine_3 = Sys->exit_flag = 0 ;
		Sys->timer7 = 0 ;
		Sys->entry_side = Sys->pause_side ;
		memset( &sys_work.stage_cnt, 0, 0x100 ) ;
		switch( Sys->home_mode ){
		case HOME_ARCADE:
			if( Sys->battle_type == 1 ) Sys->battle_type = 2 ;
			else if( Sys->battle_type == 2 ) Sys->battle_type = 1 ;
			game_start( Sys->pause_side ) ;
			break ;
		case HOME_SURVIVAL:
			Sys->no_challenge_flag = 1 ;
			Sys->cont_enable = 0 ;
			game_start( Sys->pause_side ) ;
			break ;
		case HOME_VERSUS:
			if( Sys->battle_type == 1 ) Sys->battle_type = 2 ;
			else if( Sys->battle_type == 2 ) Sys->battle_type = 1 ;
			Sys->no_challenge_flag = 1 ;
			Sys->event_flag = 1 ;
			Sys->cont_enable = 0 ;
			sdStreamStopN() ;
			game_start( 3 ) ;
			break ;
		case HOME_TRAINING:
			training_init() ;
			Sys->no_challenge_flag = 1 ;
			Sys->cont_enable = 0 ;
			Sys->round_time_no = 3 ;
			Sys->battle_type = 0 ;
			game_start( Sys->pause_side ) ;
			break ;
		case HOME_COLOR_EDIT:
			match_conf_set() ;
			Player_work_init( 0 ) ;
			Player_work_init( 1 ) ;
			to_game_init( &pl_work[0] ) ;
			to_game_init( &pl_work[1] ) ;
			break ;
		case HOME_REPLAY:
			break ;
		case HOME_NETWORK:
			Sys->attract_load = 0 ;
			break ;
		case HOME_GROOVE_EDIT:
			break ;
		case HOME_OPTION:
			break ;
		}
	}
}

/* the modes that run in the menu's task */
void cs_main_menu06( void )
{
	switch( Sys->home_mode ){
	case HOME_ARCADE: case HOME_SURVIVAL: case HOME_VERSUS: case HOME_TRAINING:
		break ;
	case HOME_REPLAY:
		ReplayModeMain() ;
		break ;
	case HOME_COLOR_EDIT:
		col_edit() ;
		break ;
	case HOME_GROOVE_EDIT:
		groove_edit() ;
		break ;
	case HOME_NETWORK:
		net_menu() ;
		break ;
	case HOME_OPTION:
		option_menu() ;
		break ;
	}
}

/* the network: the fade out, then its start */
void cs_main_menu08( void )
{
	Sys->timer0 -- ;
	if( Sys->timer0 <= 0 ){
		Sys->task_step = 9 ;
		memory_card_move_init() ;
	}
}

void cs_main_menu09( void )
{
	if( memory_card_move( CARD_SYS | CARD_SAVE ) ){
		Sys->task_step = 6 ;
		Sys->timer0 = 2 ;
	}
}

/* the cursor put on a mode: versus needs both pads and the network the first, a mode off the menu is
   passed over in the way it moved, and one not found gives the menu's first */
static int home_menu_move( Sint8 dir, Sint8 no )
{
	static Sint8 *move_tbl[4] = { mode_up, mode_down, mode_left, mode_right } ;
	Sint8 i, j, n, k, keep ;
	Sint8 *skip ;

	if( no == 2 && ( !port_state[0].now || !port_state[1].now ) ) no = 1 ;
	if( no == 5 && !port_state[0].now ) no = 8 ;
	keep = no ;
	for( i = 0 ; i < mode_max ; i ++ ){
		if( no == mode_tbl[i] ) goto found ;
	}
	i = n = 0 ;
	skip = mode_skip ;
	while( skip[i] != -1 ){
		if( skip[i] == no ){
			no = move_tbl[dir][no] ;
			i = 0 ;
			n ++ ;
			if( n >= 3 ){
				no = keep ;
				break ;
			}
		} else {
			i ++ ;
		}
	}
	for( k = 0 ; k < 3 ; k ++ ){
		for( j = 0 ; j < mode_max ; j ++ ){
			if( no == mode_tbl[j] ) goto found ;
		}
		no = move_tbl[dir][no] ;
	}
	no = mode_tbl[0] ;
found :
	Sys->home_mode = no ;
	mode_no = no ;
	return 0 ;
}

/* 1 if the mode can't be played with the pads in: the cursor goes to the mode that can */
static int home_menu_port_ck( void )
{
	if( Sys->home_mode == HOME_VERSUS && ( !port_state[0].now || !port_state[1].now ) ){
		mode_no = Sys->home_mode = HOME_SURVIVAL ;
		Sys->timer1 = 0 ;
		return 1 ;
	}
	if( Sys->home_mode == HOME_NETWORK && !port_state[0].now ){
		mode_no = Sys->home_mode = HOME_OPTION ;
		Sys->timer1 = 0 ;
		return 1 ;
	}
	return 0 ;
}

/* the side that decided, a bit, by its decide button or start */
static Sint8 home_decide_side( void )
{
	Sint8 side ;

	side = 0 ;
	if( sw_decide_ck( 0 ) || ( sw_work[0].on & KEY_START ) ) side = 1 ;
	else if( sw_decide_ck( 1 ) || ( sw_work[1].on & KEY_START ) ) side = 2 ;
	return side ;
}

/* the menu's works: the modes' frame, and one for each mode left off */
static void home_obj_set( void )
{
	PLAYER_WORK *w ;
	Sint8 i ;

	i = 0 ;
	if( !option_w.edit_open ){
		if( ( w = Pull_work( 0, 3, 0 ) ) == 0 ) return ;
		w->work_func = home_obj_main ;
		w->disp_flag = 0 ;
		w->rate_x = 2 ;
		w->obj_no = w->rate_x ;
		w->obj = scene_head->obj[( Sint16 )w->rate_x] ;
		w->sub_no = 0 ;
		w->sub_type = 4 ;
		w->pos = home_pos[4] ;
		w->pos.z = -74.99f ;
		w->rot = menu_vec_tbl[1] ;
		w->col = menu_col_tbl[0] ;
		w->scale = menu_vec_tbl[1] ;
		w->obj_flag = OBJ_POS ;
	}
	for( ; mode_skip[i] != -1 ; i ++ ){
		if( ( w = Pull_work( 0, 3, 0 ) ) == 0 ) return ;
		w->work_func = home_obj_main ;
		w->disp_flag = 0 ;
		w->rate_x = 2 ;
		w->obj_no = w->rate_x ;
		w->obj = scene_head->obj[( Sint16 )w->rate_x] ;
		w->sub_no = 0 ;
		w->sub_type = mode_skip[i] ;
		w->pos = home_pos[mode_skip[i]] ;
		w->pos.z = -74.99f ;
		w->rot = menu_vec_tbl[1] ;
		w->col = menu_col_tbl[0] ;
		w->scale = menu_vec_tbl[1] ;
		w->obj_flag = OBJ_POS ;
	}
}

/* a side's decide button: its light kick, and its heavy kick on a pad with C and Z */
Uint16 decide_sw_get( Sint8 side )
{
	Uint16 sw ;

	sw = KEY_LK ;
	if( port_peri[side]->support & ( PDD_DGT_TC | PDD_DGT_TZ ) ) sw = KEY_LK | KEY_HK ;
	return sw ;
}

/* a side pressed its decide button */
int sw_decide_ck( Sint8 side )
{
	if( !( sw_work[side].on & decide_sw_get( side ) ) ) return 0 ;
	return 1 ;
}

/* either side did */
int decide_ck( void )
{
	if( !sw_decide_ck( 0 ) && !sw_decide_ck( 1 ) ) return 0 ;
	return 1 ;
}

/* a side pressed its cancel button, its medium kick */
int sw_cancel_ck( Sint8 side )
{
	if( !( sw_work[side].on & KEY_MK ) ) return 0 ;
	return 1 ;
}

/* either side did */
int cancel_ck( void )
{
	if( !sw_cancel_ck( 0 ) && !sw_cancel_ck( 1 ) ) return 0 ;
	return 1 ;
}

/* back to the mode menu, from a mode */
void home_menu_return( void )
{
	Sys->play_mode = PLAY_TEST ;
	Sys->task_no = 3 ;
	Sys->task_step = 1 ;
	Sys->scene_no = Sys->routine_0 = Sys->routine_1 = Sys->routine_2 = Sys->routine_3 = Sys->exit_flag = 0 ;
	Sys->timer0 = Sys->timer1 = Sys->timer2 = Sys->timer3 = Sys->timer4 = Sys->timer5 = Sys->timer6
		= Sys->timer7 = 0 ;
}

/* a side that may cancel (entry_side) did */
int cancel_side_ck( void )
{
	int ret ;

	ret = 0 ;
	if( Sys->entry_side & 1 ) ret |= sw_cancel_ck( 0 ) ;
	if( Sys->entry_side & 2 ) ret |= sw_cancel_ck( 1 ) ;
	return ret ;
}

/* the menu's works, by sub_no */
void home_obj_main( PLAYER_WORK *w )
{
	static void ( *home_obj_jmp[] )( PLAYER_WORK *w ) = {
		cs_menu_000, cs_menu_001, cs_menu_002, cs_menu_003, cs_menu_004, cs_menu_005, cs_menu_006, cs_menu_007,
	} ;

	/* a model's bytes: sub_no its routine (home_obj_jmp), sub_type the mode or choice it stands for */
	home_obj_jmp[w->sub_no]( w ) ;
}

/* the modes' frame, grey while a mode's choices are open */
void cs_menu_000( PLAYER_WORK *w )
{
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->obj_flag |= OBJ_FADE ;
	case 1:
		if( Sys->timer4 ) w->col = menu_col_tbl[5] ;
		else w->col = menu_col_tbl[0] ;
		break ;
	}
}

/* the cursor: on its mode, blinking, and stretched open over a mode's choices */
void cs_menu_001( PLAYER_WORK *w )
{
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->obj_flag |= OBJ_SCALE | OBJ_FADE ;
		home_cursor_set( w ) ;
	case 1:
		if( Sys->timer1 ){
			switch( Sys->home_mode ){
			case HOME_ARCADE: case HOME_SURVIVAL: case HOME_VERSUS:
				w->routine_0 ++ ;
				w->pos = home_sub_pos[0] ;
				w->scale.x = 1.0f ;
				w->scale.y = 0.0f ;
				w->timer0 = 30 ;
				w->acc.y = 1.0f / w->timer0 ;
				break ;
			case HOME_NETWORK: case HOME_COLOR_EDIT: case HOME_GROOVE_EDIT:
				w->routine_0 = 5 ;
				w->scale.y = 1.0f ;
				home_cursor_set( w ) ;
				w->pos = home_pos[Sys->home_mode] ;
				break ;
			}
			break ;
		}
		w->pos = home_pos[Sys->home_mode] ;
		w->sub_type = Sys->home_mode ;
		home_cursor_blink( w ) ;
		break ;
	case 2:
		w->timer0 -- ;
		if( w->timer0 < 0 ){
			w->routine_0 ++ ;
			w->scale.y = 1.0f ;
		} else {
			w->scale.y = w->scale.y + w->acc.y ;
		}
		break ;
	case 3:
		if( Sys->timer1 == 0 ){
			w->routine_0 ++ ;
			w->timer0 = 30 ;
			break ;
		}
		home_cursor_blink( w ) ;
		break ;
	case 4:
		w->timer0 -- ;
		if( w->timer0 < 0 ){
			w->routine_0 = 1 ;
			w->scale.y = 1.0f ;
			home_cursor_set( w ) ;
			w->pos = home_pos[Sys->home_mode] ;
		} else {
			w->scale.y = w->scale.y - w->acc.y ;
		}
		break ;
	case 5:
		if( Sys->timer1 == 0 ) w->routine_0 = 1 ;
		break ;
	}
}

/* the cursor's blink started: dark, at its size, and its steps over sixty frames */
static void home_cursor_set( PLAYER_WORK *w )
{
	w->timer1 = 60 ;
	w->col.r = 0.0f ;
	w->col.g = 0.0f ;
	w->col.b = 0.0f ;
	w->scale.x = 1.0f ;
	w->scale.y = 1.0f ;
	w->scale.z = 1.0f ;
	w->spd.x = 0.15f / w->timer1 ;
	w->spd.z = 1.0f / w->timer1 ;
}

/* the cursor's blink: it grows and lights, then shrinks and darkens */
static void home_cursor_blink( PLAYER_WORK *w )
{
	w->timer1 -- ;
	if( w->timer1 <= 0 ){
		w->timer1 = 60 ;
		w->spd.x = -w->spd.x ;
		w->spd.z = -w->spd.z ;
	} else {
		if( w->routine_0 <= 1 ){
			w->scale.x = w->scale.x + w->spd.x ;
			w->scale.y = w->scale.x ;
		}
		w->col.r = w->col.r + w->spd.z ;
		w->col.g = w->col.b = w->col.r ;
	}
}

/* a piece that follows the work in master_w, in front of it */
void cs_menu_002( PLAYER_WORK *w )
{
	PLAYER_WORK *pl ;

	pl = w->master_w ;
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->pos.z = -74.97f ;
		w->obj_flag |= OBJ_SCALE | OBJ_FADE ;
	case 1:
		w->col = pl->col ;
		w->pos.x = pl->pos.x ;
		w->pos.y = pl->pos.y ;
		w->scale.x = pl->scale.x ;
		w->scale.y = pl->scale.y ;
		break ;
	}
}

/* a piece that follows the work in master_w, in front of it, scaled */
void cs_menu_003( PLAYER_WORK *w )
{
	PLAYER_WORK *pl ;

	pl = w->master_w ;
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->pos.z = -74.96f ;
		w->obj_flag |= OBJ_SCALE ;
	case 1:
		w->col = pl->col ;
		w->pos.x = pl->pos.x ;
		w->pos.y = pl->pos.y ;
		w->scale.x = pl->scale.x ;
		w->scale.y = pl->scale.y ;
		break ;
	}
}

/* the mode's picture, from the modes' texture, three across, at the cursor; full size while the
   cursor blinks, and opened with it */
void cs_menu_004( PLAYER_WORK *w )
{
	PLAYER_WORK *pl ;
	Sint16 x, y ;

	pl = w->master_w ;
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->pos.z = -74.95f ;
		w->obj_flag |= OBJ_SCALE | OBJ_UV_SCROLL ;
	case 1:
		w->pos.x = pl->pos.x ;
		w->pos.y = pl->pos.y ;
		x = Sys->home_mode % 3 ;
		y = Sys->home_mode / 3 ;
		w->scroll_u = x * 85.0f / 256.0f ;
		w->scroll_v = y * 55.0f / 256.0f ;
		if( pl->routine_0 <= 1 ) w->scale = menu_vec_tbl[1] ;
		else {
			w->scale.x = pl->scale.x ;
			w->scale.y = pl->scale.y ;
		}
		break ;
	}
}

/* a choice of a mode (sub_type): slid in from the right, lit while chosen, and slid out once the
   choices close */
void cs_menu_005( PLAYER_WORK *w )
{
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->obj_flag |= OBJ_TRNSL ;
		w->col.a = 1.0f ;
		w->acc = w->pos ;
		w->acc.x = 0.0f ;
		w->timer0 = 30 ;
		dm09_sp_calc_ss( &w->spd, &w->acc, dm09_dist_calc( w->pos, w->acc ), w->timer0 ) ;
		if( Sys->battle_type != w->sub_type ){
			w->col.r = 0.5f ;
			w->col.a = 1.0f ;
		}
	case 1:
		w->timer0 -- ;
		if( w->timer0 < 0 ){
			w->routine_0 ++ ;
			w->timer0 = 30 ;
			w->acc.x = 1.0f / w->timer0 ;
			break ;
		}
		dm09_pos_add( &w->pos, &w->spd, &w->acc ) ;
		break ;
	case 2:
		if( Sys->timer1 == 0 ){
			w->routine_0 ++ ;
			w->acc = w->pos ;
			w->acc.x = 150.0f ;
			w->timer0 = 30 ;
			dm09_sp_calc_as( &w->spd, &w->acc, dm09_dist_calc( w->pos, w->acc ), w->timer0 ) ;
		} else {
			if( Sys->battle_type == w->sub_type ){
				if( w->routine_1 == 0 ){
					w->routine_1 ++ ;
					w->col.r = 1.0f ;
					w->col.a = 1.0f ;
					w->timer0 = 30 ;
					w->acc.x = -1.0f / w->timer0 ;
				}
				w->timer0 -- ;
				if( w->timer0 <= 0 ){
					w->timer0 = 30 ;
					w->acc.x = -w->acc.x ;
				} else {
					w->col.a = w->col.a + w->acc.x ;
				}
			} else {
				w->routine_1 = 0 ;
				w->col.r = 0.5f ;
				w->col.a = 1.0f ;
			}
		}
		break ;
	case 3:
		w->timer0 -- ;
		if( w->timer0 < 0 ){
			w->routine_0 ++ ;
			w->disp_flag = 0 ;
			break ;
		}
		dm09_pos_add( &w->pos, &w->spd, &w->acc ) ;
		break ;
	case 4:
		w->routine_0 ++ ;
		break ;
	case 5:
		Push_work( w ) ;
		break ;
	}
}

/* a choice's name, on the choice in master_w: white while chosen, grey while not */
void cs_menu_006( PLAYER_WORK *w )
{
	PLAYER_WORK *pl ;

	pl = w->master_w ;
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 1 ;
		w->obj_flag |= OBJ_FADE ;
	case 1:
		if( pl->routine_0 >= 4 ){
			w->routine_0 ++ ;
			w->disp_flag = 0 ;
		} else {
			w->pos.x = pl->pos.x ;
			if( Sys->battle_type == w->sub_type ) w->col = menu_col_tbl[0] ;
			else w->col.r = w->col.g = w->col.b = 0.6f ;
		}
		break ;
	case 2:
		Push_work( w ) ;
		break ;
	}
}

/* a cover on a mode (sub_type) that needs pads: the network's the first, versus's (type 0) both */
void cs_menu_007( PLAYER_WORK *w )
{
	switch( w->routine_0 ){
	case 0:
		w->routine_0 ++ ;
		w->disp_flag = 0 ;
		w->obj_flag |= OBJ_FADE ;
		w->pos = home_pos[w->sub_type] ;
		w->pos.z = -74.99f ;
	case 1:
		if( Sys->timer4 ) w->col = menu_col_tbl[5] ;
		else w->col = menu_col_tbl[0] ;
		if( w->type ){
			if( !port_state[0].now ) w->disp_flag = 1 ;
			else w->disp_flag = 0 ;
		} else if( !port_state[0].now || !port_state[1].now ) w->disp_flag = 1 ;
		else w->disp_flag = 0 ;
		break ;
	case 2:
		break ;
	}
}

/* a work of the menu: its kind (home_obj_main's), model, type, sub_type and place */
typedef struct HOME_OBJ_DATA {
	Sint8	kind;
	Sint8	model;
	Sint8	type;
	Sint8	sub_type;
	Sint8	pos;
} HOME_OBJ_DATA;

/* the menu's works: its frame and grid, the covers on versus and the network, then the cursor and
   the three pieces that follow it */
void menu_model_set00( void )
{
	static VEC3 home_obj_pos[3] = {
		{ 0.0f, 0.0f, 0.0f }, { 0.0f, -1.0f, -14.0f }, { 0.0f, 0.0f, -112.5f },
	} ;
	static HOME_OBJ_DATA home_obj_data[4] = {
		{ 0, 0, 0, 0, 2 }, { 0, 1, 0, 0, 1 }, { 7, 14, 0, 2, 0 }, { 7, 14, 1, 5, 0 },
	} ;
	PLAYER_WORK *w, *cur ;
	int i, n ;

	for( i = 0 ; i < sizeof( home_obj_data ) / sizeof( home_obj_data[0] ) ; i = i + 1 ){
		if( ( w = Pull_work( 0, 3, 0 ) ) == 0 ) return ;
		w->work_func = home_obj_main ;
		w->disp_flag = 0 ;
		w->rate_x = home_obj_data[i].model ;
		w->obj_no = w->rate_x ;
		w->obj = scene_head->obj[( Sint16 )w->rate_x] ;
		w->sub_no = home_obj_data[i].kind ;
		w->type = home_obj_data[i].type ;
		w->sub_type = home_obj_data[i].sub_type ;
		w->pos = home_obj_pos[home_obj_data[i].pos] ;
		w->rot = menu_vec_tbl[1] ;
		w->col = menu_col_tbl[0] ;
		w->obj_flag |= OBJ_POS ;
		w->timer1 = w->timer0 = 0 ;
		w->dir = 0 ;
	}
	if( ( cur = Pull_work( 0, 3, 0 ) ) == 0 ) return ;
	cur->work_func = home_obj_main ;
	cur->disp_flag = 0 ;
	cur->rate_x = 3 ;
	cur->obj_no = cur->rate_x ;
	cur->obj = scene_head->obj[( Sint16 )cur->rate_x] ;
	cur->sub_no = 1 ;
	cur->type = 0 ;
	cur->sub_type = 0 ;
	cur->pos = home_pos[Sys->home_mode] ;
	cur->rot = menu_vec_tbl[1] ;
	cur->col = menu_col_tbl[0] ;
	cur->scale = menu_vec_tbl[1] ;
	cur->obj_flag |= OBJ_POS | OBJ_SCALE ;
	cur->timer1 = cur->timer0 = 0 ;
	cur->dir = 0 ;
	n = 2 ;
	for( i = 4 ; i < 7 ; i ++ ){
		if( ( w = Pull_work( cur, 3, 2 ) ) == 0 ) return ;
		w->work_func = home_obj_main ;
		w->disp_flag = 0 ;
		w->rate_x = i ;
		w->obj_no = w->rate_x ;
		w->obj = scene_head->obj[( Sint16 )w->rate_x] ;
		w->sub_no = n ;
		w->type = 0 ;
		w->sub_type = 0 ;
		w->pos = cur->pos ;
		w->rot = menu_vec_tbl[1] ;
		w->col = menu_col_tbl[0] ;
		w->scale = menu_vec_tbl[1] ;
		if( 0 ) w->scale = menu_vec_tbl[1] ;	/* left out of the build */
		w->obj_flag |= OBJ_POS ;
		w->timer1 = w->timer0 = 0 ;
		w->dir = 0 ;
		w->master_w = cur ;
		n = n + 1 ;
	}
}

/* a mode's choices, each with its name: survival's two, and the three kinds of team */
void menu_model_set01( void )
{
	static Sint8 home_sub_type[3] = { 0, 2, 1 } ;
	static VEC3 home_sub_pos3[3] = {
		{ 150.0f, 13.0f, -74.985f }, { 150.0f, -13.0f, -74.985f }, { 150.0f, 0.0f, -74.985f },
	} ;
	static VEC3 home_sub_pos2[2] = {
		{ 150.0f, 8.0f, -74.985f }, { 150.0f, -8.0f, -74.985f },
	} ;
	PLAYER_WORK *w, *nw ;
	int i, max, model ;

	if( Sys->home_mode == HOME_SURVIVAL ){
		max = 2 ;
		model = 11 ;
	} else {
		max = 3 ;
		model = 8 ;
	}
	for( i = 0 ; i < max ; i ++ ){
		if( ( w = Pull_work( 0, 3, 0 ) ) == 0 ) return ;
		w->work_func = home_obj_main ;
		w->disp_flag = 0 ;
		w->obj_flag |= OBJ_POS | OBJ_FADE ;
		w->rate_x = 7 ;
		w->obj_no = w->rate_x ;
		w->obj = scene_head->obj[( Sint16 )w->rate_x] ;
		w->sub_no = 5 ;
		if( Sys->home_mode == HOME_SURVIVAL ){
			w->pos = home_sub_pos2[i] ;
			w->sub_type = i ;
		} else {
			w->pos = home_sub_pos3[i] ;
			w->sub_type = home_sub_type[i] ;
		}
		w->rot = menu_vec_tbl[1] ;
		w->col.r = 1.0f ;
		w->col.g = 0.168f ;
		w->col.b = 0.0f ;
		if( ( nw = Pull_work( 0, 3, 0 ) ) == 0 ) return ;
		nw->work_func = home_obj_main ;
		nw->disp_flag = 0 ;
		nw->rate_x = model + i ;
		nw->obj_no = nw->rate_x ;
		nw->obj = scene_head->obj[( Sint16 )nw->rate_x] ;
		nw->sub_no = 6 ;
		if( Sys->home_mode == HOME_SURVIVAL ) nw->sub_type = i ;
		else nw->sub_type = home_sub_type[i] ;
		nw->pos = menu_vec_tbl[0] ;
		nw->rot = menu_vec_tbl[1] ;
		nw->col = menu_col_tbl[0] ;
		nw->scale = menu_vec_tbl[1] ;
		nw->obj_flag = OBJ_POS ;
		nw->master_w = w ;
	}
}
