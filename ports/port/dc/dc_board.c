/*
 * dc_board.c  The Dreamcast as the game sees it: its program from the disc, and the NAOMI library's
 * Dreamcast entries
 *
 * The console's boot ROM reads 1ST_READ.BIN to 8C010000. The program is linked there, in the P1
 * mirror of main RAM, and the port maps main RAM at NAOMI_RAM_BASE, so the image goes 0x10000 into it,
 * and gen_host moves the addresses in its data the same way. The rest of the board (the frame, the
 * interrupts, the timer) is the NAOMI's, which is the same chip set.
 */

#include <stdio.h>
#include <stdlib.h>

#include "naomi_host.h"

void ADXT_Finish(void);

#define DC_PROGRAM_ADDRESS 0x0C010000u     /* in main RAM, as the SH-4 sees it */
#define DC_PROGRAM_MAX 0x00400000

/* the board's stop: the music's player stopped, its stream's reads ended and its file closed, before the files and
   before a restart clears the player */
static void dc_stop(void) {
    ADXT_Finish();
    dc_gd_stop();
    dc_eng_unmount();       /* mounted again by the next start, if it is in English */
}

int dc_init(const HOST_PROGRAM* program, const char* disc_path) {
    long size;
    if (!dc_gd_open(disc_path)) {
        return 0;
    }
    HOST_CRUMB("reading 1ST_READ.BIN");
    size = dc_gd_read_file("1ST_READ.BIN", HOST_RAM(DC_PROGRAM_ADDRESS), DC_PROGRAM_MAX);
    HOST_CRUMB("1ST_READ.BIN read");
    if (size <= 0) {
        host_log("no 1ST_READ.BIN in %s", disc_path);
        return 0;
    }
    /* the English program's tables put in the game's before board_start relocates the image's words */
    if (host_english && !dc_eng_program(program)) {
        host_log("english: the program's English text could not be put in; Japanese");
        host_english = 0;
        dc_eng_unmount();
        size = dc_gd_read_file("1ST_READ.BIN", HOST_RAM(DC_PROGRAM_ADDRESS), DC_PROGRAM_MAX);
    }
    board_at_stop(dc_stop);
    board_start(program);
    return 1;
}

/* ---- the NAOMI library's Dreamcast entries ---- */

void nlInitLibrary(void);
void nlInitInterrupt(void);

/* the library's start for a video mode (VGA, NTSC or PAL): the port's screen is VGA's */
void nlInitLibraryDC(int tvmode, int fbmode, int vwait) {
    (void)tvmode;
    (void)fbmode;
    (void)vwait;
    HOST_CRUMB("nlInitLibraryDC");
    nlInitLibrary();
}

void nlInitInterruptDC(void) {
    nlInitInterrupt();
}

/* the interrupts' own stack: the host's interrupts run on the game's */
void nlSetIntrStack(void* stack) {
    (void)stack;
}

/* the way out of the game, back to the console's menu */
void nlExitSystem(void) {
}
