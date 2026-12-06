/* Small routines for the works and the system: the random numbers, the sides' switches and their
   checks, whether a work is on the screen, the direction between two places and a move along one,
   the LZ unpacker and the board's settings copied into Sys; on the Dreamcast also the replays, the
   network game's colours and data, and the downloaded patches. */
#include "player.h"
#include "scr.h"
#include "key.h"
#ifndef TARGET_DC
#include "naomi.h"
#endif

#ifdef TARGET_DC
extern void *memcpy( void *s1, const void *s2, unsigned long n ) ;
extern void *memset( void *s, int c, unsigned long n ) ;
extern char *strcpy( char *s1, const char *s2 ) ;
extern char *strncpy( char *s1, const char *s2, unsigned long n ) ;
extern Sint8 net_my_side ;	/* in a network game, the side that is this console's */
extern int sprintf( char *s, const char *format, ... ) ;
extern int rtc_date_get( SYS_RTC_DATE *date ) ;
extern int serial_get( char *buf ) ;
#ifdef HOST_PORT
void secret_all_open( void ) ;	/* below: the host's unlock = all opens every secret */
#endif
extern void training_main( void ) ;

extern char net_my_id[8] ;	/* this side's player */
extern char net_my_handle[18] ;
extern Uint8 net_my_rank ;	/* and rank */
extern char net_riv_id[8] ;	/* the other side's player */
extern char net_riv_handle[18] ;
extern Uint16 net_riv_rank ;	/* and rank */
extern SW_WORK net_game_sw2[2] ;	/* each side's keys in a network game */
extern int groove_snk_ck( int side, int groove ) ;	/* 1 for the S, N and K grooves, and for a side's edited one like them */
extern void disp_adjust_set( void ) ;
extern Uint16 *net_word_send_p ;	/* the words to send with the keys */
extern Uint16 *net_word_recv_p ;	/* where the words received go */
extern Uint8 net_word_left ;	/* the bytes left to send */

static void sw_data_conv_sub( int side ) ;
void replay_rec( void ) ;
void replay_play( void ) ;
static void rec_sw_clear( void ) ;
static void rec_key_set( int side, int net ) ;
void replay_rec_end( void ) ;
static void play_key_get( int side ) ;
void patch_data_set( void ) ;
void net_rule_set( void *data ) ;
#endif
static int play_sw_ck( Uint16 sw ) ;

static Uint8 rnd_hi ;
static Uint8 rnd_lo ;
#ifdef TARGET_US
static Uint32 unk_us_work[7] ;	/* on the US disc, never used */
#endif
#ifdef TARGET_DC
static Uint16 rec_frame[2] ;	/* each side's frames with its keys as they are */
static Uint16 play_now[2] ;	/* each side's keys played back */
static Uint32 rec_cnt[2] ;	/* each side's words of keys recorded */
static Uint32 play_cnt[2] ;	/* and played back */
static struct {
	Uint16	now;	/* 000: the keys played back */
	Uint16	old;	/* 002: and the frame before */
	Uint16	on;	/* 004: newly pressed */
	Uint16	unk_06;
	Uint16	off;	/* 008: newly released */
	Uint16	unk_0a;
} play_key[2] ;
static Uint8 rec_skip ;	/* the first frame not recorded */
static char rec_serial[64] ;	/* the console's serial number, as serial_get writes it */
static Uint16 key_bit[2][8] ;	/* each side's pad buttons, by their places */

static char *chr_name_tbl[PL_MAX] = {	/* each character's name in three letters */
	"RYU", "KEN", "CHU", "GUI", "ZAN", "DHA", "HON", "BLA", "BAL", "SAG", "VEG", "SAK", "CAM", "GOU", "MOR", "RY2",
	"KYO", "IOR", "TER", "RYO", "MAI", "KIM", "GEE", "YAM", "RAI", "RUG", "VIC", "BEN", "YUR", "KIN", "NAK", "IO2",
	"BIS", "DAN", "JOE", "EAG", "MAK", "KSK", "ATH", "CHA", "TOD", "ROK", "HIB", "HAO", "YUN", "SGK", "GOD", "ROL"
} ;

static Uint16 key_bit_tbl[8] = {	/* the pad's button in each place */
	KEY_LP, KEY_MP, KEY_HP, KEY_LK, KEY_MK, KEY_HK, 0, 0
} ;
static Uint16 key_conf_tbl[13] = {	/* the keys each choice of the key config gives */
	KEY_LP, KEY_MP, KEY_HP, KEY_LK, KEY_MK, KEY_HK, KEY_PUNCH, KEY_KICK,
	KEY_LP | KEY_LK, KEY_MP | KEY_MK, KEY_HP | KEY_HK, KEY_START | KEY_LK, 0
} ;
static char rank_tbl[] = "RQPONMLKJIHGFEDCBASs" ;	/* a network player's rank as a letter */
#endif


/****************************************************************/
/*			Start the random numbers							*/
/****************************************************************/
void rnd_init( void )
{
	rnd_hi = 1 ;
	rnd_lo = 0xc3 ;
}

/****************************************************************/
/*			The next random number, 0 to 255					*/
/****************************************************************/
Uint32 Rnd( void )
{
	Uint16 seed ;
	int n ;

	seed = ( rnd_hi << 8 ) + rnd_lo ;
	n = seed * 3 / 256 ;
	rnd_lo += n ;
	rnd_hi = n ;
	return rnd_lo ;
}

/****************************************************************/
/*			Each fighter given its side's switches, and a copy	*/
/*			of them for the frame								*/
/****************************************************************/
void sw_set( void )
{
	pl_work[0].side_sw = &sw_work[0] ;
	pl_work[1].side_sw = &sw_work[1] ;
#ifdef TARGET_DC
	sw_data_conv_sub( 0 ) ;
	sw_data_conv_sub( 1 ) ;
#else
	sw_copy[0] = sw_work[0] ;
	sw_copy[1] = sw_work[1] ;
#endif
	pl_work[0].play_sw = &sw_copy[0] ;
	pl_work[1].play_sw = &sw_copy[1] ;
#ifdef TARGET_DC
	if( Sys->home_mode == HOME_TRAINING ) training_main() ;
	else if( Sys->replay_mode == REPLAY_REC ) replay_rec() ;
	else if( Sys->replay_mode == REPLAY_PLAY && !( replay_file.head.flag & 0x10 ) ) replay_play() ;
#endif
}

#ifdef TARGET_DC
/*==============================================================*/
/*			The side's pad turned into the game's keys by its	*/
/*			key config, with the newly pressed and released		*/
/*==============================================================*/
static void sw_data_conv_sub( int side )
{
	SW_WORK *sw ;
	Uint16 *conf ;
	Uint16 now, c ;
	int i ;

	for( i = 0 ; i < 8 ; i ++ ) key_bit[side][i] = sw_work[side].now & key_bit_tbl[i] ;
	now = 0 ;
	conf = option_w.key_config[side].key ;
	for( i = 0 ; i < 8 ; i ++ ){
		if( key_bit[side][i] ){
			c = conf[i] ;
			now |= key_conf_tbl[c] ;
		}
	}
	sw = &sw_copy[side] ;
	sw->old = sw->now ;
	sw->now = now | ( sw_work[side].now & ( KEY_START | KEY_LEVER ) ) ;
	sw->on = sw->now & ~sw->old ;
	sw->off = ~sw->now & sw->old ;
}
#endif

/****************************************************************/
/*			Start pressed on a side that plays					*/
/****************************************************************/
int start_sw_ck( void )
{
	return play_sw_ck( KEY_START ) ;
}

/****************************************************************/
/*			Start or a button pressed on a side that plays		*/
/****************************************************************/
int any_sw_ck( void )
{
	return play_sw_ck( KEY_START | KEY_BUTTON ) ;
}

/****************************************************************/
/*			The same before the sides play: on the sides that	*/
/*			entered the game									*/
/****************************************************************/
int entry_sw_ck( void )
{
	int ret = 0 ;

	if( Sys->play_side ) return any_sw_ck() ;
	else {
		if( Sys->entry_side & 1 ) if( pl_work[0].side_sw->on & ( KEY_START | KEY_BUTTON ) ) ret = 1 ;
		if( Sys->entry_side & 2 ) if( pl_work[1].side_sw->on & ( KEY_START | KEY_BUTTON ) ) ret = 1 ;
	}
	return ret ;
}

/*==============================================================*/
/*			One of the switches sw pressed on a side that plays	*/
/*==============================================================*/
static int play_sw_ck( Uint16 sw )
{
	int ret = 0 ;

	if( Sys->play_side & 1 ) if( pl_work[0].play_sw->on & sw ) ret = 1 ;
	if( Sys->play_side & 2 ) if( pl_work[1].play_sw->on & sw ) ret = 1 ;
	return ret ;
}

#ifdef CVS2_REV2
/****************************************************************/
/*			Start or a button pressed on a side that may pause	*/
/****************************************************************/
int pause_sw_ck( void )
{
	int ret = 0 ;

	if( Sys->pause_side & 1 ) if( pl_work[0].play_sw->on & ( KEY_START | KEY_BUTTON ) ) ret = 1 ;
	if( Sys->pause_side & 2 ) if( pl_work[1].play_sw->on & ( KEY_START | KEY_BUTTON ) ) ret = 1 ;
	return ret ;
}

#endif
/****************************************************************/
/*			Do nothing											*/
/****************************************************************/
void sub_dummy( PLAYER_WORK *w )
{
}

/****************************************************************/
/*			Whether the work is on the screen: 1 it is, 0 it	*/
/*			is not												*/
/****************************************************************/
int screen_in_ck( PLAYER_WORK *w )
{
	int x, y ;

	x = scr_work.center_x.w.h ;
	if( x + scr_work.scr_left > w->xyz.x.w.h + w->size_right ) return 0 ;
	if( x + scr_work.scr_right < w->xyz.x.w.h - w->size_left ) return 0 ;
	y = scr_work.center_y.w.h ;
	if( y + scr_work.scr_top + 224 < w->xyz.y.w.h + w->size_top ) return 0 ;
	if( y + scr_work.scr_bottom > w->xyz.y.w.h - w->size_bottom ) return 0 ;
	return 1 ;
}

/****************************************************************/
/*			Whether the work is on the screen across			*/
/****************************************************************/
int screen_lr_ck( PLAYER_WORK *w )
{
	int x ;

	x = scr_work.center_x.w.h ;
	if( x + scr_work.scr_left > w->xyz.x.w.h + w->size_right ) return 0 ;
	if( x + scr_work.scr_right < w->xyz.x.w.h - w->size_left ) return 0 ;
	return 1 ;
}

/****************************************************************/
/*			Whether the work is on the screen up and down		*/
/****************************************************************/
int scr_in_y_ck( PLAYER_WORK *w )
{
	int y ;

	y = scr_work.center_y.w.h ;
	if( y + scr_work.scr_top + 224 < w->xyz.y.w.h + w->size_top ) return 0 ;
	if( y + scr_work.scr_bottom > w->xyz.y.w.h - w->size_bottom ) return 0 ;
	return 1 ;
}

/****************************************************************/
/*			The direction from one place to another, 0 to 255	*/
/****************************************************************/
int caldir_xyz( XYZ *from, XYZ *to )
{
	Float a ;
	int dir ;

	a = ANG_DEG( nlArcTan2( to->y.w.h - from->y.w.h, to->x.w.h - from->x.w.h ) ) ;
	if( a < 0.0f ) a += 360.0f ;
	dir = 64 - ( int )( a * 256.0f / 360.0f ) ;
	return dir ;
}

/****************************************************************/
/*			Move the work spd along its direction				*/
/****************************************************************/
void dir_move( PLAYER_WORK *w, Sint16 spd )
{
	Float s ;
	Sint16 rad ;
	Float f ;

	s = spd * 256.0f ;
	rad = ( ( 40 - w->dir ) & 31 ) << 11 ;
	f = s * nlCos( DEG_ANG( ANG_DEG( rad ) ) ) * 1000.0f / 100000.0f * 416.0f ;
	w->xyz.x.l += ( int )f ;
	f = s * nlSin( DEG_ANG( ANG_DEG( rad ) ) ) * 1000.0f / 125000.0f * 512.0f ;
	w->xyz.y.l += ( int )f ;
}

/****************************************************************/
/*			Unpack src's words into dst							*/
/****************************************************************/
void lz_unpack16( Sint16 *src, Uint16 *dst )
{
	Uint16 *p ;
	int flag ;
	int bit = 0 ;
	Uint32 w, n ;

	for( ;; ){
		if( !bit ){
			flag = *src ++ ;
			bit = 0x8000 ;
		}
		if( flag & bit ){
			w = *src ++ & 0xffff ;
			if( w >> 11 ){
				n = w >> 11 ;
				w = w & 0x7ff ;
			} else n = *src ++ & 0xffff ;
			if( !w ){
				if( !n ) return ;
				do {
					*dst ++ = 0 ;
				} while( --n ) ;
			} else {
				p = dst - w ;
				do {
					*dst ++ = *p ++ ;
				} while( --n ) ;
			}
		} else {
			*dst ++ = *src ++ ;
		}
		bit >>= 1 ;
	}
}

#ifdef TARGET_DC
/****************************************************************/
/*			The replay's end: the keys recorded full, or played	*/
/*			back to their end									*/
/****************************************************************/
int replay_end_ck( void )
{
	if( Sys->replay_mode == REPLAY_REC ){
		if( rec_cnt[0] >= 0xd58 || rec_cnt[1] >= 0xd58 ) return -1 ;
	}
	else if( Sys->replay_mode == REPLAY_PLAY ){
		if( play_cnt[0] > replay_file.len[0] || play_cnt[1] > replay_file.len[1] ) return -1 ;
	}
	return 0 ;
}

/****************************************************************/
/*			No replay											*/
/****************************************************************/
void replay_off( void )
{
	Sys->replay_mode = 0 ;
}

/*==============================================================*/
/*			Both sides' keys taken as changed					*/
/*==============================================================*/
static void rec_sw_clear( void )
{
	sw_copy[0].now = 0 ;
	sw_copy[1].now = 0 ;
}

/****************************************************************/
/*			The replay's file begun: the match's settings, the	*/
/*			teams and their text, and the recording started		*/
/****************************************************************/
void Replay_record( void )
{
	EDIT_GROOVE *g0, *g1 ;
	int side, i ;
	int top ;	/* where this side's names start in the text */

	rtc_date_get( ( SYS_RTC_DATE * )&replay_file ) ;
	rec_cnt[0] = 0 ;
	rec_cnt[1] = 0 ;
	rec_frame[0] = 0 ;
	rec_frame[1] = 0 ;
	replay_file.head.flag = Sys->battle_type ;
	replay_file.side = 0 ;
	if( Sys->home_mode == HOME_NETWORK ) replay_file.side = Sys->play_side ;
	else {
		if( !option_w.vs_cpu_1p ) replay_file.side |= 1 ;
		if( !option_w.vs_cpu_2p ) replay_file.side |= 2 ;
	}
	replay_file.seed = rnd_lo << 8 | rnd_hi ;
	replay_file.cpu_difficulty = Sys->cpu_difficulty ;
	replay_file.handicap[0] = Sys->handicap[0] ;
	replay_file.handicap[1] = Sys->handicap[1] ;
	if( replay_file.side != 3 ){
		replay_file.head.flag |= 0x20 ;
		replay_file.round_win_max = option_w.vs_round + 1 ;
	}
	else if( Sys->home_mode == HOME_NETWORK ){
		replay_file.head.flag |= 0x10 ;
		replay_file.round_win_max = Sys->round_win_max ;
	}
	else replay_file.round_win_max = option_w.vs_round + 1 ;
	replay_file.stage = stage_no ;
	replay_file.len[0] = 0 ;
	replay_file.len[1] = 0 ;
	for( side = 0 ; side < 2 ; side ++ ){
		for( i = 0 ; i < 3 ; i ++ ){
			replay_file.head.chr[side][i] = pl_work[side].team_pl_type[i] ;
			replay_file.col[side][i] = pl_work[side].team_color[i] ;
			replay_file.ratio[side][i] = pl_work[side].team_ratio[i] ;
			replay_file.team_order[side][i] = pl_work[side].team_order[i] ;
			if( Sys->home_mode == HOME_NETWORK ){
				memcpy( &replay_file.pal[( side * 3 + i ) * 32], member_col[side * 3 + i], 32 ) ;
				if( side == net_my_side ) memcpy( replay_file.name[side * 3 + i], col_edit_name[pl_work[side].team_pl_type[i]], 8 ) ;
				else memcpy( replay_file.name[side * 3 + i], net_data_p->name[pl_work[side].team_pl_type[i]], 8 ) ;
			}
			else {
				memcpy( &replay_file.pal[( side * 3 + i ) * 32], col_edit_pal[pl_work[side].team_pl_type[i]], 32 ) ;
				memcpy( replay_file.name[side * 3 + i], col_edit_name[pl_work[side].team_pl_type[i]], 8 ) ;
			}
		}
		replay_file.head.member[side] = pl_work[side].team_cnt ;
		replay_file.groove[side] = pl_work[side].groove ;
	}
	replay_file.head.groove = replay_file.groove[0] > 5 ? 6 : replay_file.groove[0] ;
	replay_file.head.groove |= replay_file.groove[1] > 5 ? 0x60 : replay_file.groove[1] << 4 ;
	replay_file.damage_level = Sys->damage_level ;
	replay_file.speed = Sys->game_speed ;
	replay_file.round_time_no = Sys->round_time_no ;
	replay_file.train_mode[0] = Sys->vital_mode[1] << 4 | Sys->vital_mode[0] ;
	replay_file.train_mode[1] = Sys->dummy_guard[1] << 4 | Sys->dummy_guard[0] ;
	replay_file.train_mode[2] = Sys->gauge_mode[1] << 4 | Sys->gauge_mode[0] ;
	replay_file.train_mode[3] = Sys->guard_gauge_mode[1] << 4 | Sys->guard_gauge_mode[0] ;
	if( Sys->no_disp_flag ) replay_file.stage |= 0x80 ;
	memcpy( replay_file.patch_data, patch_data, sizeof( replay_file.patch_data ) ) ;
	if( Sys->home_mode == HOME_NETWORK && net_my_side ){
		g0 = &net_data_p->edit_groove[0] ;
		if( pl_work[0].groove == 7 ) g0 = &net_data_p->edit_groove[1] ;
	}
	else {
		g0 = &edit_groove[0] ;
		if( pl_work[0].groove == 7 ) g0 = &edit_groove[1] ;
	}
	if( Sys->home_mode == HOME_NETWORK && net_my_side != 1 ){
		g1 = &net_data_p->edit_groove[0] ;
		if( pl_work[1].groove == 7 ) g1 = &net_data_p->edit_groove[1] ;
	}
	else {
		g1 = &edit_groove[0] ;
		if( pl_work[1].groove == 7 ) g1 = &edit_groove[1] ;
	}
	replay_file.ed_gauge = g1->gauge << 4 | g0->gauge ;
	replay_file.ed_block = g1->block << 4 | g0->block ;
	replay_file.ed_chain = g1->chain << 4 | g0->chain ;
	replay_file.ed_just = g1->just << 4 | g0->just ;
	replay_file.ed_air_chain = g1->air_chain << 4 | g0->air_chain ;
	replay_file.ed_sp_cancel = g1->sp_cancel << 4 | g0->sp_cancel ;
	replay_file.ed_nm_cancel = g1->nm_cancel << 4 | g0->nm_cancel ;
	replay_file.ed_step = g1->step << 4 | g0->step ;
	replay_file.ed_run = g1->run << 4 | g0->run ;
	replay_file.ed_roll = g1->roll << 4 | g0->roll ;
	replay_file.ed_dodge = g1->dodge << 4 | g0->dodge ;
	replay_file.ed_gc_attack = g1->gc_attack << 4 | g0->gc_attack ;
	replay_file.ed_gc_move = g1->gc_move << 4 | g0->gc_move ;
	replay_file.ed_air_guard = g1->air_guard << 4 | g0->air_guard ;
	replay_file.ed_small_jump = g1->small_jump << 4 | g0->small_jump ;
	replay_file.ed_late_up = g1->late_up << 4 | g0->late_up ;
	replay_file.ed_down_recover = g1->down_recover << 4 | g0->down_recover ;
	memset( replay_file.key, 0, sizeof( replay_file.key ) ) ;
	replay_file.head.state = 1 ;
	replay_file.unk_397c = 0 ;
	rec_sw_clear() ;
	rec_skip = 1 ;

	/* the text: its kind and date */
	strcpy( &replay_file.text[0], "ULD=" ) ;
	sprintf( &replay_file.text[4], "%1c%1c%1c%1c", '0' + ( replay_file.head.flag & 15 ), '0' + ( replay_file.head.flag >> 4 ), '0',
			'0' + ( ( replay_file.head.flag >> 4 ) & 1 ? net_my_side : 0 ) ) ;
	sprintf( &replay_file.text[8], "%04d%02d%02d%02d%02d", replay_file.head.year, replay_file.head.month, replay_file.head.day,
			replay_file.head.hour, replay_file.head.minute, replay_file.head.second ) ;

	/* side 1: its team, its members' names, its player and rank */
	sprintf( &replay_file.text[22], "%3s%3s%3s%1c%1c%1c%1c",
			chr_name_tbl[( Uint8 )replay_file.head.chr[0][0]],
			replay_file.head.chr[0][1] != -1 ? chr_name_tbl[( Uint8 )replay_file.head.chr[0][1]] : "XXX",
			replay_file.head.chr[0][2] != -1 ? chr_name_tbl[( Uint8 )replay_file.head.chr[0][2]] : "XXX",
			'0' + replay_file.groove[0],
			replay_file.ratio[0][0] > 3 ? 'X' : '0' + replay_file.ratio[0][0],
			replay_file.ratio[0][1] > 3 ? 'X' : '0' + replay_file.ratio[0][1],
			replay_file.ratio[0][2] > 3 ? 'X' : '0' + replay_file.ratio[0][2] ) ;
	top = 35 ;
	memset( &replay_file.text[top], 0, 24 ) ;
	if( Sys->home_mode == HOME_NETWORK ){
		for( i = 0 ; i < 3 ; i ++ ){
			if( pl_work[0].team_pl_type[i] >= 0 ){
				if( !net_my_side ) memcpy( &replay_file.text[top + i * 8], col_edit_name[pl_work[0].team_pl_type[i]], 8 ) ;
				else memcpy( &replay_file.text[top + i * 8], net_data_p->name[pl_work[0].team_pl_type[i]], 8 ) ;
			}
		}
	}
	else {
		for( i = 0 ; i < 3 ; i ++ ){
			if( pl_work[0].team_pl_type[i] >= 0 ) memcpy( &replay_file.text[top + i * 8], col_edit_name[pl_work[0].team_pl_type[i]], 8 ) ;
		}
	}
	for( i = 0 ; i < 24 ; i ++ ) replay_file.text[top + i] += 32 ;
	strncpy( &replay_file.text[59], net_my_side ? net_riv_handle : net_my_handle, 18 ) ;
	strncpy( &replay_file.text[77], net_my_side ? net_riv_id : net_my_id, 8 ) ;
	replay_file.text[85] = net_my_side ? rank_tbl[net_riv_rank] : rank_tbl[net_my_rank] ;

	/* and side 2 */
	sprintf( &replay_file.text[86], "%3s%3s%3s%1c%1c%1c%1c",
			chr_name_tbl[( Uint8 )replay_file.head.chr[1][0]],
			replay_file.head.chr[1][1] != -1 ? chr_name_tbl[( Uint8 )replay_file.head.chr[1][1]] : "XXX",
			replay_file.head.chr[1][2] != -1 ? chr_name_tbl[( Uint8 )replay_file.head.chr[1][2]] : "XXX",
			'0' + replay_file.groove[1],
			replay_file.ratio[1][0] > 3 ? 'X' : '0' + replay_file.ratio[1][0],
			replay_file.ratio[1][1] > 3 ? 'X' : '0' + replay_file.ratio[1][1],
			replay_file.ratio[1][2] > 3 ? 'X' : '0' + replay_file.ratio[1][2] ) ;
	top = 99 ;
	memset( &replay_file.text[top], 0, 24 ) ;
	if( Sys->home_mode == HOME_NETWORK ){
		for( i = 0 ; i < 3 ; i ++ ){
			if( pl_work[1].team_pl_type[i] >= 0 ){
				if( net_my_side == 1 ) memcpy( &replay_file.text[top + i * 8], col_edit_name[pl_work[1].team_pl_type[i]], 8 ) ;
				else memcpy( &replay_file.text[top + i * 8], net_data_p->name[pl_work[1].team_pl_type[i]], 8 ) ;
			}
		}
	}
	else {
		for( i = 0 ; i < 3 ; i ++ ){
			if( pl_work[1].team_pl_type[i] >= 0 ) memcpy( &replay_file.text[top + i * 8], col_edit_name[pl_work[1].team_pl_type[i]], 8 ) ;
		}
	}
	for( i = 0 ; i < 24 ; i ++ ) replay_file.text[top + i] += 32 ;
	strncpy( &replay_file.text[123], net_my_side ? net_my_handle : net_riv_handle, 18 ) ;
	strncpy( &replay_file.text[141], net_my_side ? net_my_id : net_riv_id, 8 ) ;
	replay_file.text[149] = net_my_side ? rank_tbl[net_my_rank] : rank_tbl[net_riv_rank] ;
	serial_get( rec_serial ) ;
	memcpy( replay_file.serial, rec_serial, 8 ) ;
	Sys->replay_mode = REPLAY_REC ;
}

/*==============================================================*/
/*			The side's keys of the frame before written, with	*/
/*			the frames they were held							*/
/*==============================================================*/
static void rec_key_set( int side, int net )
{
	SW_WORK *sw ;
	Uint16 key ;

	if( pl_work[side].cpu_flag ) return ;
	if( net ) sw = &net_game_sw2[side] ;
	else sw = &sw_copy[side] ;
	key = 0 ;
	if( sw->old & KEY_UP ) key |= 0x8000 ;
	if( sw->old & KEY_DOWN ) key |= 0x4000 ;
	if( sw->old & KEY_LEFT ) key |= 0x1000 ;
	if( sw->old & KEY_RIGHT ) key |= 0x2000 ;
	if( sw->old & KEY_LP ) key |= 0x800 ;
	if( sw->old & KEY_MP ) key |= 0x400 ;
	if( sw->old & KEY_HP ) key |= 0x200 ;
	if( sw->old & KEY_LK ) key |= 0x100 ;
	if( sw->old & KEY_MK ) key |= 0x80 ;
	if( sw->old & KEY_HK ) key |= 0x40 ;
	if( sw->old & KEY_START ) key |= 0x20 ;
	replay_file.key[side][rec_cnt[side]] = key ;
	if( rec_frame[side] ){
		if( rec_frame[side] > 15 ){
			replay_file.key[side][rec_cnt[side]] |= 16 ;
			replay_file.key[side][rec_cnt[side] + 1] = rec_frame[side] ;
			rec_cnt[side] += 2 ;
		}
		else {
			replay_file.key[side][rec_cnt[side]] |= rec_frame[side] & 15 ;
			rec_cnt[side] ++ ;
		}
		rec_frame[side] = 0 ;
	}
	else rec_cnt[side] ++ ;
	replay_file.len[side] = rec_cnt[side] ;
}

/****************************************************************/
/*			Each side's keys recorded as they change			*/
/****************************************************************/
void replay_rec( void )
{
	int side ;

	if( Sys->home_mode == HOME_NETWORK ) return ;
	if( rec_skip ){
		rec_skip = 0 ;
		return ;
	}
	for( side = 0 ; side < 2 ; side ++ ){
		if( rec_cnt[side] >= 0xd58 ) continue ;
		if( sw_copy[side].old != sw_copy[side].now || rec_frame[side] >= 0xffff ) rec_key_set( side, 0 ) ;
		else rec_frame[side] ++ ;
	}
}

/****************************************************************/
/*			The same with the network game's keys				*/
/****************************************************************/
void replay_rec_net( void )
{
	int side ;

	if( rec_skip ){
		rec_skip = 0 ;
		return ;
	}
	for( side = 0 ; side < 2 ; side ++ ){
		if( rec_cnt[side] >= 0xd58 ) continue ;
		if( net_game_sw2[side].old != net_game_sw2[side].now || rec_frame[side] >= 0xffff ) rec_key_set( side, 1 ) ;
		else rec_frame[side] ++ ;
	}
}

/****************************************************************/
/*			The recording ended: each side's last keys written	*/
/****************************************************************/
void replay_rec_end( void )
{
	int side ;

	for( side = 0 ; side < 2 ; side ++ ){
		if( rec_cnt[side] >= 0xd58 ) continue ;
		rec_key_set( side, Sys->home_mode == HOME_NETWORK ? 1 : 0 ) ;
	}
	Sys->replay_mode = REPLAY_END ;
}

/****************************************************************/
/*			The recording started again							*/
/****************************************************************/
void replay_rec_start( void )
{
	Sys->replay_mode = REPLAY_REC ;
}

/****************************************************************/
/*			The network game's recording ended, with the		*/
/*			sides' teams shown									*/
/****************************************************************/
void replay_net_end( void )
{
	if( Sys->replay_mode == 0 ) return ;
	replay_rec_end() ;
	Sys->replay_mode = 0 ;
	replay_file.head.winner = Sys->winner ;
	replay_file.text[6] = Sys->winner + '0' ;
}

/****************************************************************/
/*			The replay's playback begun							*/
/****************************************************************/
void replay_play_init( void )
{
	Sys->replay_mode = REPLAY_PLAY ;
	play_cnt[0] = 0 ;
	play_cnt[1] = 0 ;
	rec_frame[0] = 0 ;
	rec_frame[1] = 0 ;
	play_now[0] = 0 ;
	play_now[1] = 0 ;
	rec_sw_clear() ;
	play_key[0].now = 0 ;
	play_key[1].now = 0 ;
	rnd_lo = replay_file.seed >> 8 ;
	rnd_hi = replay_file.seed ;
	Sys->cpu_difficulty = replay_file.cpu_difficulty ;
	nando_init() ;
	Sys->handicap[0] = replay_file.handicap[0] ;
	Sys->handicap[1] = replay_file.handicap[1] ;
	rec_skip = 1 ;
}

/****************************************************************/
/*			The match's settings from the replay's, as its		*/
/*			playback starts										*/
/****************************************************************/
void replay_conf_set( void )
{
	PLAYER_WORK *pl ;
	int side, i ;

	play_cnt[0] = 0 ;
	play_cnt[1] = 0 ;
	rec_frame[0] = 0 ;
	rec_frame[1] = 0 ;
	play_now[0] = 0 ;
	play_now[1] = 0 ;
	Sys->battle_type = replay_file.head.flag & 15 ;
	Sys->round_win_max = 0 ;
	if( Sys->battle_type == BATTLE_SINGLE ){
		Sys->round_win_max = replay_file.round_win_max ;
		Sys->member_num = 1 ;
	}
	if( Sys->battle_type == BATTLE_3ON3 ){
		Sys->round_win_max = 0 ;
		Sys->member_num = 3 ;
	}
	stage_no = replay_file.stage & 127 ;
	Sys->play_side = replay_file.side ;
	Sys->round_time_no = replay_file.round_time_no ;
	Sys->damage_level = replay_file.damage_level ;
	Sys->game_speed = replay_file.speed ;
	Sys->no_disp_flag = replay_file.stage >> 7 & 1 ;
	Sys->vital_mode[0] = replay_file.train_mode[0] & 15 ;
	Sys->vital_mode[1] = replay_file.train_mode[0] >> 4 ;
	Sys->dummy_guard[0] = replay_file.train_mode[1] & 15 ;
	Sys->dummy_guard[1] = replay_file.train_mode[1] >> 4 ;
	Sys->gauge_mode[0] = replay_file.train_mode[2] & 15 ;
	Sys->gauge_mode[1] = replay_file.train_mode[2] >> 4 ;
	Sys->guard_gauge_mode[0] = replay_file.train_mode[3] & 15 ;
	Sys->guard_gauge_mode[1] = replay_file.train_mode[3] >> 4 ;
	Sys->ed_ability[0][0] = ( replay_file.ed_block & 15 ) | ( replay_file.ed_just & 15 ) << 1
	  | ( replay_file.ed_chain & 15 ) << 2 | ( replay_file.ed_air_chain & 15 ) << 3
	  | ( replay_file.ed_sp_cancel & 15 ) << 4 | ( replay_file.ed_nm_cancel & 15 ) << 5
	  | ( replay_file.ed_step & 15 ) << 6 | ( replay_file.ed_run & 15 ) << 7
	  | ( replay_file.ed_roll & 15 ) << 8 | ( replay_file.ed_dodge & 15 ) << 9
	  | ( replay_file.ed_gc_attack & 15 ) << 10 | ( replay_file.ed_gc_move & 15 ) << 11
	  | ( replay_file.ed_air_guard & 15 ) << 12 | ( replay_file.ed_small_jump & 15 ) << 13
	  | ( replay_file.ed_late_up & 15 ) << 14 | ( replay_file.ed_down_recover & 15 ) << 15 ;
	Sys->ed_gauge[0][0] = replay_file.ed_gauge & 15 ;
	Sys->ed_ability[1][0] = ( replay_file.ed_block >> 4 ) | ( replay_file.ed_just >> 4 ) << 1
	  | ( replay_file.ed_chain >> 4 ) << 2 | ( replay_file.ed_air_chain >> 4 ) << 3
	  | ( replay_file.ed_sp_cancel >> 4 ) << 4 | ( replay_file.ed_nm_cancel >> 4 ) << 5
	  | ( replay_file.ed_step >> 4 ) << 6 | ( replay_file.ed_run >> 4 ) << 7
	  | ( replay_file.ed_roll >> 4 ) << 8 | ( replay_file.ed_dodge >> 4 ) << 9
	  | ( replay_file.ed_gc_attack >> 4 ) << 10 | ( replay_file.ed_gc_move >> 4 ) << 11
	  | ( replay_file.ed_air_guard >> 4 ) << 12 | ( replay_file.ed_small_jump >> 4 ) << 13
	  | ( replay_file.ed_late_up >> 4 ) << 14 | ( replay_file.ed_down_recover >> 4 ) << 15 ;
	Sys->ed_gauge[1][0] = replay_file.ed_gauge >> 4 ;
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->ed_ability[i][1] = Sys->ed_ability[i][0] ;
		Sys->ed_gauge[i][1] = Sys->ed_gauge[i][0] ;
	}
	for( side = 0 ; side < 2 ; side ++ ){
		memset( &pl_work[side], 0, sizeof( PLAYER_WORK ) ) ;
		pl_work[side].team_cnt = replay_file.head.member[side] ;
		pl_work[side].groove = replay_file.groove[side] ;
		pl_work[side].snk_groove = groove_snk_ck( pl_work[side].pl_index, pl_work[side].groove ) ;
		pl_work[side].stage_cnt = stage_no ;
		for( i = 0 ; i < 3 ; i ++ ){
			pl_work[side].team_pl_type[i] = replay_file.head.chr[side][i] ;
			pl_work[side].team_color[i] = replay_file.col[side][i] ;
			pl_work[side].team_ratio[i] = replay_file.ratio[side][i] ;
			pl_work[side].team_order[i] = replay_file.team_order[side][i] ;
		}
	}
	Sys->replay_mode = REPLAY_END ;
}

/*==============================================================*/
/*			The side's next keys played back, as the game's		*/
/*			keys, with the newly pressed and released			*/
/*==============================================================*/
static void play_key_get( int side )
{
	int key ;

	if( pl_work[side].cpu_flag ) return ;
	play_key[side].old = play_key[side].now ;
	if( play_cnt[side] > replay_file.len[side] ) play_key[side].now = 0 ;
	else if( rec_frame[side] == 0 ){
		key = 0 ;
		if( replay_file.key[side][play_cnt[side]] & 0x8000 ) key |= KEY_UP ;
		if( replay_file.key[side][play_cnt[side]] & 0x4000 ) key |= KEY_DOWN ;
		if( replay_file.key[side][play_cnt[side]] & 0x1000 ) key |= KEY_LEFT ;
		if( replay_file.key[side][play_cnt[side]] & 0x2000 ) key |= KEY_RIGHT ;
		if( replay_file.key[side][play_cnt[side]] & 0x800 ) key |= KEY_LP ;
		if( replay_file.key[side][play_cnt[side]] & 0x400 ) key |= KEY_MP ;
		if( replay_file.key[side][play_cnt[side]] & 0x200 ) key |= KEY_HP ;
		if( replay_file.key[side][play_cnt[side]] & 0x100 ) key |= KEY_LK ;
		if( replay_file.key[side][play_cnt[side]] & 0x80 ) key |= KEY_MK ;
		if( replay_file.key[side][play_cnt[side]] & 0x40 ) key |= KEY_HK ;
		if( replay_file.key[side][play_cnt[side]] & 0x20 ) key |= KEY_START ;
		play_key[side].now = play_now[side] = key ;
		if( replay_file.key[side][play_cnt[side]] & 16 ){
			rec_frame[side] = replay_file.key[side][play_cnt[side] + 1] ;
			play_cnt[side] += 2 ;
		}
		else {
			rec_frame[side] = replay_file.key[side][play_cnt[side]] & 15 ;
			play_cnt[side] ++ ;
		}
	}
	else {
		rec_frame[side] -- ;
		play_key[side].now = play_now[side] ;
	}
	play_key[side].on = play_key[side].now & ~play_key[side].old ;
	play_key[side].off = ~play_key[side].now & play_key[side].old ;
	sw_copy[side].now = play_key[side].now ;
	sw_copy[side].old = play_key[side].old ;
	sw_copy[side].on = play_key[side].on ;
	sw_copy[side].off = play_key[side].off ;
}

/****************************************************************/
/*			Each side's keys played back						*/
/****************************************************************/
void replay_play( void )
{
	int side ;

	for( side = 0 ; side < 2 ; side ++ ) play_key_get( side ) ;
}

/****************************************************************/
/*			The playback ended, with each side's last keys		*/
/****************************************************************/
void replay_play_end( void )
{
	int side ;

	for( side = 0 ; side < 2 ; side ++ ) play_key_get( side ) ;
	Sys->replay_mode = REPLAY_END ;
}

/****************************************************************/
/*			The playback started again							*/
/****************************************************************/
void replay_play_start( void )
{
	Sys->replay_mode = REPLAY_PLAY ;
}

/****************************************************************/
/*			Do nothing											*/
/****************************************************************/
void replay_dummy( void )
{
}

/****************************************************************/
/*			The options copied into Sys, and the screen's		*/
/*			position set										*/
/****************************************************************/
void sys_conf_set( void )
{
	Sys->stereo = option_w.stereo ;
	Sys->demo_sound = 1 ;
	Sys->cont_enable = 1 ;
	Sys->difficulty = option_w.difficulty ;
	Sys->time_speed = 1 ;
	Sys->round_time_no = option_w.round_time_no ;
	Sys->damage_level = option_w.damage_level ;
	Sys->vms_mode = 0 ;
	Sys->unk_41 = 1 ;
	Sys->game_speed = option_w.game_speed ;
	Sys->event_flag = 0 ;
	Sys->no_challenge_flag = 0 ;
	Sys->battle_type = BATTLE_RATIO ;
	Sys->pass_lv = 0 ;
	Sys->pass_open = 0 ;
	Sys->unk_47 = option_w.unk_1d ;
	disp_adjust_set() ;
}

/****************************************************************/
/*			The match's settings as a game starts: the teams'	*/
/*			sizes by its kind, the options, the characters that	*/
/*			may be chosen and the edited grooves				*/
/****************************************************************/
void match_conf_set( void )
{
	int i ;

	Sys->round_win_max = 0 ;
	if( Sys->battle_type == BATTLE_SINGLE ){
		Sys->round_win_max = 2 ;
		Sys->member_num = 1 ;
		Sys->member_ratio = 2 ;
	}
	if( Sys->battle_type == BATTLE_3ON3 ){
		Sys->round_win_max = 0 ;
		Sys->member_num = 3 ;
		Sys->member_ratio = 2 ;
	}
	Sys->home_select = option_w.home_select ;
	Sys->cont_select = option_w.cont_select ;
	Sys->unk_134 = 0 ;
	Sys->no_disp_flag = option_w.no_disp_flag ;
	Sys->same_char = option_w.same_char ;
	Sys->edit_groove_flag = option_w.edit_groove_flag ;
	Sys->ex_col_flag = 1 ;
	Sys->quick_msg_flag = 0 ;
	Sys->net_next_game = 0 ;
	Sys->stage_enable = option_w.stage_open ;
	Sys->vs_cnt = 0 ;
	Sys->net_single = 0 ;
	Sys->net_no_record = 0 ;
	Sys->cpu_difficulty = Sys->difficulty ;
	Sys->speed_level = 0 ;
	if( Sys->game_speed == 1 ) Sys->speed_level = 3 ;
	if( Sys->game_speed == 2 ) Sys->speed_level = 5 ;
	if( Sys->game_speed == 3 ) Sys->speed_level = 6 ;
	if( Sys->game_speed == 4 ) Sys->speed_level = 7 ;
	Sys->no_death_flag = 0 ;
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->pl_kind[i] = 0 ;
		Sys->dummy_guard[i] = 0 ;
		Sys->gauge_mode[i] = 0 ;
		Sys->vital_mode[i] = 0 ;
		Sys->safe_fall[i] = 0 ;
		Sys->guard_gauge_mode[i] = 0 ;
	}
	if( Sys->home_mode != HOME_NETWORK ){
		Sys->vital_mode[0] = option_w.vital_mode_1p ;
		Sys->vital_mode[1] = option_w.vital_mode_2p ;
		Sys->dummy_guard[0] = option_w.dummy_guard_1p ;
		Sys->dummy_guard[1] = option_w.dummy_guard_2p ;
		Sys->gauge_mode[0] = option_w.gauge_mode_1p ;
		Sys->gauge_mode[1] = option_w.gauge_mode_2p ;
		Sys->guard_gauge_mode[0] = option_w.guard_gauge_mode_1p ;
		Sys->guard_gauge_mode[1] = option_w.guard_gauge_mode_2p ;
	}
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->char_enable[i] = chr_open_bit[i] ;
		Sys->ex_col_enable[i] = col_open_bit[i] ;
	}
#ifdef HOST_PORT
	if( host_unlock ){	/* both bosses and the hidden stages, and every secret of the options (home_menu.c) */
		secret_all_open() ;
		Sys->char_enable[0] = 0xffffffff ;
		Sys->char_enable[1] = 0xffff ;
		Sys->stage_enable = 3 ;
	}
#endif
	if( Sys->edit_groove_flag ){
		for( i = 0 ; i < 2 ; i ++ ){
			Sys->ed_ability[0][i] = edit_groove[i].block | edit_groove[i].just << 1 | edit_groove[i].chain << 2 | edit_groove[i].air_chain << 3
			  | edit_groove[i].sp_cancel << 4 | edit_groove[i].nm_cancel << 5 | edit_groove[i].step << 6 | edit_groove[i].run << 7 | edit_groove[i].roll << 8
			  | edit_groove[i].dodge << 9 | edit_groove[i].gc_attack << 10 | edit_groove[i].gc_move << 11 | edit_groove[i].air_guard << 12 | edit_groove[i].small_jump << 13
			  | edit_groove[i].late_up << 14 | edit_groove[i].down_recover << 15 ;
			Sys->ed_gauge[0][i] = edit_groove[i].gauge ;
		}
	}
	else {
		for( i = 0 ; i < 2 ; i ++ ){
			Sys->ed_ability[0][i] = 0 ;
			Sys->ed_gauge[0][i] = 0 ;
		}
	}
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->ed_ability[1][i] = Sys->ed_ability[0][i] ;
		Sys->ed_gauge[1][i] = Sys->ed_gauge[0][i] ;
	}
	if( Sys->home_mode == HOME_SURVIVAL ) Sys->round_time_no = 2 ;
	else if( Sys->home_mode == HOME_TRAINING ) Sys->round_time_no = 3 ;
	else Sys->round_time_no = option_w.round_time_no ;
	patch_data_set() ;
	if( Sys->home_mode == HOME_NETWORK ) net_rule_set( &net_rule_w ) ;
}

/****************************************************************/
/*			Every secret of the options opened					*/
/****************************************************************/
void secret_all_open( void )
{
	chr_open_bit[0] = 0xffffffff ;
	chr_open_bit[1] = 0xffff ;
	option_w.side_open = 1 ;
	option_w.point_free = 1 ;
	option_w.code_open = 1 ;
	option_w.edit_open = 3 ;
	option_w.stage_open = 3 ;
}

/****************************************************************/
/*			In a network game, a member's colours to send: its	*/
/*			character's edited ones, or none					*/
/****************************************************************/
void net_col_set( int side, int no, int col )
{
	PLAYER_WORK *pl ;
	Uint16 *d, *s ;
	int i ;

	if( Sys->home_mode != HOME_NETWORK ) return ;
	d = &member_col[side * 3 + no][0] ;
	pl = &pl_work[side] ;
	if( col < 8 ){
		for( i = 0 ; i < 16 ; i ++ ) *d++ = 0x8000 ;
	}
	else {
		s = col_edit_pal[pl->pl_type] ;
		for( i = 0 ; i < 16 ; i ++ ) *d++ = *s++ ;
	}
}

/****************************************************************/
/*			In a network game of single matches, the first		*/
/*			member's colours given to the others				*/
/****************************************************************/
void net_col_copy( Sint32 side )
{
	Uint16 *d, *s ;
	int i ;

	if( Sys->home_mode != HOME_NETWORK || Sys->battle_type != BATTLE_SINGLE ) return ;
	d = member_col[side * 3 + 1] ;
	s = member_col[side * 3] ;
	for( i = 0 ; i < 16 ; i ++ ) *d++ = *s++ ;
	s = member_col[side * 3] ;
	for( i = 0 ; i < 16 ; i ++ ) *d++ = *s++ ;
}

/****************************************************************/
/*			In a network game, this side's members' colours		*/
/*			sent with the keys, and the other's received		*/
/****************************************************************/
void net_col_send( void )
{
	if( Sys->home_mode != HOME_NETWORK ) return ;
	if( net_my_side == 0 ){
		net_word_left = 96 ;
		net_word_send_p = member_col[0] ;
		net_word_recv_p = member_col[3] ;
	}
	else {
		net_word_left = 96 ;
		net_word_send_p = member_col[3] ;
		net_word_recv_p = member_col[0] ;
	}
}

/****************************************************************/
/*			A file's data taken: 0 every secret opened, 1 a		*/
/*			replay												*/
/****************************************************************/
void file_data_set( int kind, void *data )
{
	switch( kind ){
	case 0 :
		secret_all_open() ;
		break ;
	case 1 :
		memcpy( &replay_file, data, sizeof( replay_file ) ) ;
		break ;
	}
}

/****************************************************************/
/*			This side's data for a network game: its messages,	*/
/*			names, characters, buttons and grooves				*/
/****************************************************************/
void net_my_set( void *data )
{
	NET_DATA *p = data ;

	net_data_p = p ;
	memcpy( p->msg, quick_msg, sizeof( p->msg ) ) ;
	memcpy( p->name, col_edit_name, sizeof( p->name ) ) ;
	p->col_open[0] = col_open_bit[0] ;
	p->col_open[1] = col_open_bit[1] ;
	p->chr_open[0] = chr_open_bit[0] ;
	p->chr_open[1] = chr_open_bit[1] ;
	p->key = option_w.key_config[0] ;
	p->edit_groove[0] = edit_groove[0] ;
	p->edit_groove[1] = edit_groove[1] ;
	if( option_w.edit_groove_flag ){
		p->edit_groove[0].point_free = 2 ;
		p->edit_groove[1].point_free = 2 ;
	}
	p->stage_open = option_w.stage_open ;
}

/****************************************************************/
/*			The other side's data in a network game				*/
/****************************************************************/
void net_other_set( void *data )
{
	net_data_p = data ;
}

/****************************************************************/
/*			The network game's rules at first, played			*/
/****************************************************************/
void net_rule_init( void *data )
{
	NET_RULE *rule = data, *p ;

	p = &net_rule_w ;
	net_rule_adrs = p ;
	rule->damage_level = 1 ;
	rule->time_speed = 1 ;
	rule->round_time_no = 2 ;
	rule->game_speed = 2 ;
	rule->gauge_mode = 0 ;
	rule->same_char = 0 ;
	rule->ex_col_flag = 0 ;
	rule->edit_groove_flag = 0 ;
	rule->quick_msg_flag = 0 ;
	rule->member_num = 0 ;
	rule->round_win_max = 0 ;
	rule->groove_enable = 0 ;
	rule->member_ratio = 0 ;
	rule->game_max = 0 ;
	rule->net_single = 0 ;
	rule->net_no_record = 0 ;
	rule->unk_1a[0] = 0 ;
	rule->unk_1a[1] = 11 ;
	rule->unk_1a[2] = 7 ;
	rule->unk_1a[3] = 16 ;
	rule->unk_1a[4] = 28 ;
	rule->unk_1a[5] = 40 ;
	rule->char_enable[0] = 0xffffffff ;
	rule->char_enable[1] = 0x9fff ;
	rule->char_open[0] = 0xffffffff ;
	rule->char_open[1] = 0x9fff ;
	*p = *rule ;
}

/****************************************************************/
/*			The network game's rules played, and copied into	*/
/*			Sys, with the other side's edited grooves			*/
/****************************************************************/
void net_rule_set( void *data )
{
	NET_RULE *rule, *p ;
	int i ;

	p = &net_rule_w ;
	rule = data ;
	*p = *rule ;
	net_rule_adrs = p ;
	Sys->damage_level = rule->damage_level ;
	Sys->time_speed = rule->time_speed ;
	Sys->round_time_no = rule->round_time_no ;
	Sys->game_speed = rule->game_speed ;
	Sys->same_char = rule->same_char ;
	Sys->ex_col_flag = rule->ex_col_flag ;
	Sys->edit_groove_flag = rule->edit_groove_flag ;
	Sys->quick_msg_flag = rule->quick_msg_flag ;
	Sys->no_disp_flag = 0 ;
	Sys->member_num = rule->member_num ;
	Sys->round_win_max = rule->round_win_max ;
	Sys->groove_enable = rule->groove_enable ;
	Sys->member_ratio = rule->member_ratio ;
	Sys->vs_cnt = rule->game_max ;
	Sys->net_single = rule->net_single ;
	Sys->net_no_record = rule->net_no_record ;
	Sys->cpu_difficulty = 2 ;
	Sys->battle_type = BATTLE_RATIO ;
	if( Sys->member_num == 1 && Sys->round_win_max != 0 ) Sys->battle_type = BATTLE_SINGLE ;
	if( Sys->member_num != 0 && Sys->round_win_max == 0 ) Sys->battle_type = BATTLE_3ON3 ;
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->pl_kind[i] = 0 ;
		Sys->dummy_guard[i] = 0 ;
		Sys->gauge_mode[i] = rule->gauge_mode ;
		Sys->vital_mode[i] = 0 ;
		Sys->safe_fall[i] = 0 ;
		Sys->guard_gauge_mode[i] = 0 ;
	}
	Sys->stage_enable = option_w.stage_open | net_data_p->stage_open ;
	for( i = 0 ; i < 2 ; i ++ ) Sys->char_enable[i] = ( chr_open_bit[i] | net_data_p->chr_open[i] | rule->char_open[i] ) & rule->char_enable[i] ;
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->ed_ability[1 - net_my_side][i] = net_data_p->edit_groove[i].block | net_data_p->edit_groove[i].just << 1
		  | net_data_p->edit_groove[i].chain << 2 | net_data_p->edit_groove[i].air_chain << 3
		  | net_data_p->edit_groove[i].sp_cancel << 4 | net_data_p->edit_groove[i].nm_cancel << 5
		  | net_data_p->edit_groove[i].step << 6 | net_data_p->edit_groove[i].run << 7
		  | net_data_p->edit_groove[i].roll << 8 | net_data_p->edit_groove[i].dodge << 9
		  | net_data_p->edit_groove[i].gc_attack << 10 | net_data_p->edit_groove[i].gc_move << 11
		  | net_data_p->edit_groove[i].air_guard << 12 | net_data_p->edit_groove[i].small_jump << 13
		  | net_data_p->edit_groove[i].late_up << 14 | net_data_p->edit_groove[i].down_recover << 15 ;
		Sys->ed_gauge[1 - net_my_side][i] = net_data_p->edit_groove[i].gauge ;
	}
}

/****************************************************************/
/*			The downloaded patches' version kept, and their		*/
/*			changes to memory made								*/
/****************************************************************/
void patch_mem_set( void )
{
	Uint8 *p ;
	int n ;
	Uint32 adr, dat ;

	p = patch_buf ;
	Sys->patch_ver[0] = p[2] ;
	Sys->patch_ver[1] = p[3] ;
	p += ( p[0] << 8 ) + p[1] ;
	n = ( p[0] << 8 ) + p[1] ;
	if( !n ) return ;
	p += 2 ;
	for( n -= 2 ; n > 0 ; n -= 8 ){
		if( p[0] == 2 ){
#ifdef HOST_PORT
			adr = RAM_ADRS( 0x0C000000 ) + ( p[1] << 16 ) + ( p[2] << 8 ) + p[3] ;
#else
			adr = 0x8C000000 + ( p[1] << 16 ) + ( p[2] << 8 ) + p[3] ;
#endif
			dat = ( p[4] << 24 ) + ( p[5] << 16 ) + ( p[6] << 8 ) + p[7] ;
			*( Uint8 * )adr = dat ;
		}
	}
}

/****************************************************************/
/*			The patches the game uses: a replay's own while one	*/
/*			plays, else the downloaded ones						*/
/****************************************************************/
void patch_data_set( void )
{
	if( Sys->home_mode == HOME_REPLAY ){
		memcpy( patch_data, replay_file.patch_data, sizeof( patch_data ) ) ;
		Sys->patch_ver_use[0] = patch_data[2] ;
		Sys->patch_ver_use[1] = patch_data[3] ;
	}
	else {
		memcpy( patch_data, patch_buf, sizeof( patch_data ) ) ;
		Sys->patch_ver_use[0] = Sys->patch_ver[0] ;
		Sys->patch_ver_use[1] = Sys->patch_ver[1] ;
	}
}

/****************************************************************/
/*			The patches' changes to character no's data			*/
/****************************************************************/
void pl_data_patch( void *dat, Sint8 no )
{
	Uint8 *p ;
	int n ;
	Uint8 *dst ;

	p = patch_data ;
	n = ( p[0] << 8 ) + p[1] ;
	if( !n ) return ;
	p += 4 ;
	for( n -= 4 ; n > 0 ; n -= 6, p += 6 ){
		if( p[0] == 1 && p[1] == no ){
			dst = ( Uint8 * )dat + ( p[3] << 16 ) + ( p[4] << 8 ) + p[5] ;
			*dst = p[2] ;
		}
	}
}
#else
/****************************************************************/
/*			The settings copied into Sys						*/
/****************************************************************/
void sys_conf_set( void )
{
	Sys->stereo = conf_stereo ;
	Sys->demo_sound = sys_flag->SoundFlag ;
	if( Sys->demo_sound && conf_demo_sound_half ) Sys->demo_sound = 2 ;
	Sys->cont_enable = conf_cont_enable ;
	Sys->difficulty = conf_difficulty ;
	Sys->round_time_no = 2 ;
	Sys->time_speed = conf_time_speed ;
	Sys->damage_level = conf_damage_level ;
	Sys->vms_mode = conf_vms_mode ;
	Sys->unk_41 = 0 ;
	Sys->game_speed = conf_game_speed ;
	Sys->event_flag = conf_event_flag ;
	Sys->no_challenge_flag = conf_no_challenge_flag ;
	switch( conf_battle_type ){
	case 0 :
		Sys->battle_type = BATTLE_RATIO ;
		break ;
	case 1 :
		Sys->battle_type = BATTLE_3ON3 ;
		break ;
	case 2 :
		Sys->battle_type = BATTLE_SINGLE ;
		break ;
	}
	Sys->pass_lv = conf_pass_lv ;
	Sys->pass_open = conf_unk_get( Sys->pass_lv ) ;
	if( !Sys->pass_open ) Sys->battle_type = BATTLE_RATIO ;
	Sys->unk_47 = 0 ;
}

/****************************************************************/
/*			The match's settings as a game starts: the teams'	*/
/*			sizes by its kind, and the speed					*/
/****************************************************************/
void match_conf_set( void )
{
	int i ;

#ifdef TARGET_US
	Sys->member_ratio = 0 ;
#endif
	if( Sys->battle_type == BATTLE_SINGLE ){
		Sys->round_win_max = 2 ;
		Sys->member_num = 1 ;
#ifdef TARGET_US
		Sys->member_ratio = 2 ;
#endif
	}
	if( Sys->battle_type == BATTLE_3ON3 ){
		Sys->round_win_max = 0 ;
		Sys->member_num = 3 ;
#ifdef TARGET_US
		Sys->member_ratio = 2 ;
#endif
	}
	Sys->home_select = 0 ;
	Sys->cont_select = 0 ;
	Sys->unk_134 = 0 ;
	Sys->no_disp_flag = 0 ;
	Sys->same_char = 0 ;
	Sys->edit_groove_flag = 0 ;
	Sys->ex_col_flag = 0 ;
	Sys->quick_msg_flag = 0 ;
	Sys->net_next_game = 0 ;
#ifdef TARGET_US
	Sys->stage_enable = 0 ;
#endif
	Sys->cpu_difficulty = Sys->difficulty ;
	Sys->speed_level = 0 ;
	if( Sys->game_speed == 1 ) Sys->speed_level = 3 ;
	if( Sys->game_speed == 2 ) Sys->speed_level = 5 ;
	if( Sys->game_speed == 3 ) Sys->speed_level = 6 ;
	if( Sys->game_speed == 4 ) Sys->speed_level = 7 ;
	Sys->no_death_flag = 0 ;
	for( i = 0 ; i < 2 ; i ++ ){
		Sys->pl_kind[i] = 0 ;
		Sys->dummy_guard[i] = 0 ;
		Sys->gauge_mode[i] = 0 ;
		Sys->vital_mode[i] = 0 ;
	}
	Sys->char_enable[0] = 0x7fff7fff ;
	Sys->char_enable[1] = 0x9fff ;
	Sys->ex_col_enable[0] = 0 ;
	Sys->ex_col_enable[1] = 0 ;
}

void sys_conf_dummy_0( void ) {}
void sys_conf_dummy_1( void ) {}
void sys_conf_dummy_2( void ) {}
void sys_conf_dummy_3( void ) {}
void sys_conf_dummy_4( void ) {}
void sys_conf_dummy_5( void ) {}
void sys_conf_dummy_6( void ) {}
void sys_conf_dummy_7( void ) {}
#ifdef TARGET_US
void sys_conf_dummy_8( void ) {}
void sys_conf_dummy_9( void ) {}
void pl_data_patch( void *dat, Sint8 no ) {}	/* the Dreamcast's patches: none here */
#endif

#endif
