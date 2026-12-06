/*
 * program.c  The one name a program's relocatable keeps (PROGRAM: arc_program, test_program or dc_program): what the
 * host takes from it, the program's main() and the relocations of its data, and how the boot ROM loads it
 * (PROGRAM_TABLE, PROGRAM_BSS, PROGRAM_BSS_END), and the arcade's other program (PROGRAM_OTHER; PROGRAM_TEST: this
 * one is the test program); the Dreamcast's teams (PROGRAM_TEAM)
 */

#include "naomi_host.h"

extern void naomi_main(void);       /* the program's main(), renamed */
extern char span_data_begin[], span_data_end[], span_bss_begin[], span_bss_end[];

#ifdef PROGRAM_OTHER
extern const HOST_PROGRAM PROGRAM_OTHER;
#define OTHER (&PROGRAM_OTHER)
#else
#define OTHER NULL
#endif

#ifdef PROGRAM_TEAM
extern int PROGRAM_TEAM(int side, int after);
#define TEAM PROGRAM_TEAM
#else
#define TEAM NULL
#endif

const HOST_PROGRAM PROGRAM = { naomi_main, host_reloc,
                               { span_data_begin, span_data_end, span_bss_begin, span_bss_end },
                               PROGRAM_TABLE, PROGRAM_BSS, PROGRAM_BSS_END, OTHER, PROGRAM_TEST, TEAM, host_place };
