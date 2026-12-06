/*
 * dc_gd.c  The Dreamcast's disc (Shinobi's gdFs) over a folder of its files, read at once in whole 2048-byte
 * sectors; a request is complete when gdFsGetStat next looks, and the drive's door never opens. On the 3DS, the PSP
 * and the MiSTer with CVS2_GD_ASYNC=1, gdFsReqRd32's reads are done on another thread, and complete after as many
 * frames as a drive would take (CVS2_GD_SEEK, GD_RATE), waited for then if need be: the same frames on every run,
 * whatever the card does. With CVS2_GD_AHEAD=1 too, a ...POL.BIN file so read has its ...TEX.BIN read ahead, for the
 * game's gdFsRead. With CVS2_GD_LOADS=1, the game's queued loads (ADXF) are read on that thread the same
 * way (dc_gd_load).
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "naomi_host.h"
#include "prof.h"
#include "dc_sdk.h"
#include "frame_log.h"

/* the 3DS, the PSP, the MiSTer and the Vita read the disc on a thread of their own (host_read_start and the rest) */
#if defined(__3DS__) || defined(__PSP__) || defined(CVS2_MISTER) || defined(__vita__) || defined(__XBOX360__)
#define GD_READER 1
#endif

#define GD_MAX_OPEN 16
#define GDD_DRVSTAT_PAUSE 1

struct GDS_FS_HANDLE {
    DC_FILE* f;
    Sint32 size;
    long pos;           /* where the next sector is read from */
    Sint32 stat;
#ifdef GD_READER
    char name[32];
    int small;          /* opened as the reader left it, read whole (host_small_open) */
#endif
};

static char root[1024];
#ifdef GD_READER
static void list_folder(void);
#endif
#if defined(__PSP__)
static void open_test(void);
static void open_time(void);
#endif
#ifdef GD_READER
/* CVS2_GD_NOBUF=1: the files read without stdio's buffer, each read one call to the SD card's service */
static int no_buf = -1;
#endif
static int trace;
static struct GDS_FS_HANDLE files[GD_MAX_OPEN];
static struct GDS_FS_HANDLE sys_handle = { NULL, 0, 0, GDD_STAT_COMPLETE };

/* the Japanese disc (T-1249M, 1.001) is told by its program's size and a few of its other files */
static const struct {
    const char* name;
    long size;
} disc_files[] = {
    { "1ST_READ.BIN", 2387249 }, { "FONT.BIN", 131104 }, { "SND_COMN.BIN", 712968 }, { "DM05TEX.BIN", 203200 },
    { "ASK.BIN", 646064 },
};

/* the first of those files that is missing from dir or the wrong size, or NULL when all are there, or when
   there is an image of the disc to unpack them from, or their pack */
const char* dc_disc_check(const char* dir) {
    const char* missing = dc_disc_missing(dir);
    return missing != NULL && (dc_image_find(dir) != NULL || dc_pack_there(dir)) ? NULL : missing;
}

const char* dc_disc_missing(const char* dir) {
    char path[1200];
    struct stat st;
    size_t i;
    if (dc_image_mounted()) {
        for (i = 0; i < sizeof disc_files / sizeof disc_files[0]; i++) {
            uint32_t lba, bytes;
            if (!dc_image_file(disc_files[i].name, &lba, &bytes) || (long)bytes != disc_files[i].size) {
                return disc_files[i].name;
            }
        }
        return NULL;
    }
    for (i = 0; i < sizeof disc_files / sizeof disc_files[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, disc_files[i].name);
        if (stat(path, &st) != 0 || st.st_size != disc_files[i].size) {
            return disc_files[i].name;
        }
    }
    /* an unpack that didn't end */
    snprintf(path, sizeof path, "%s/%s", dir, dc_unpack_mark);
    if (stat(path, &st) == 0) {
        return dc_unpack_mark;
    }
    return NULL;
}

int dc_gd_open(const char* disc_path) {
    snprintf(root, sizeof root, "%s", disc_path);
#ifdef GD_READER
    trace = getenv("CVS2_TRACE_GD") != NULL;
#endif
#ifdef GD_READER
    if (!dc_image_mounted() && (getenv("CVS2_GD_LATER") == NULL || atoi(getenv("CVS2_GD_LATER")) != 0)) {
        list_folder();
    }
#endif
#if defined(__PSP__)
    if (getenv("CVS2_GD_OPEN_TEST") != NULL && atoi(getenv("CVS2_GD_OPEN_TEST")) != 0) {
        open_test();
    }
    if (getenv("CVS2_GD_OPEN_TIME") != NULL && atoi(getenv("CVS2_GD_OPEN_TIME")) != 0) {
        open_time();
    }
#endif
    return 1;
}

#ifdef GD_READER
#ifdef __3DS__
#include <3ds.h>
#define ticks_now() svcGetSystemTick()
#define TICKS_MS (SYSCLOCK_ARM11 / 1000.0)
#elif defined(__PSP__)
#include <pspkernel.h>
#define ticks_now() ((uint64_t)sceKernelGetSystemTimeWide())
#define TICKS_MS 1000.0
#else
#include <time.h>
static uint64_t ticks_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
#define TICKS_MS 1000.0
#endif


static uint64_t read_begin(void) {
    return ticks_now();
}

/* with CVS2_TRACE_GD: a read's time */
static void read_end(const char* what, uint64_t t0, size_t bytes) {
    if (trace) {
        host_log("gd %s %u KB in %.1f ms (frame %u)", what, (unsigned)(bytes >> 10),
                 (double)(ticks_now() - t0) / TICKS_MS, host_frame());
    }
}

/* CVS2_GD_ASYNC=1: gdFsReqRd32's reads done on ctr_stream.c's reader, the handle READ for the frames a drive of
   GD_RATE bytes a second would take, so that the game's loader (am_load.c) keeps its frames going as a file is read */
#define GD_RATE (4u << 20)
static unsigned gd_seek;    /* frames before a read's first byte, CVS2_GD_SEEK (5) */
static int async_on = -1;
static GDFS async_gd;       /* the handle whose read is on the reader */
static unsigned async_due;  /* the game's frame it is complete in */
static int async_job;       /* 0: taken from the read-ahead at once */
static int async_sync;      /* a load waited for in the frame it was asked for: read as gdFsRead would */
static unsigned async_asked;   /* the frame it was asked for */
static long async_pos;      /* the read on the reader: from where, into what, how many bytes */
static void* async_buf;
static uint32_t async_bytes;

static int gd_async(void) {
    if (async_on < 0) {
        const char* e = getenv("CVS2_GD_SEEK");
        async_on = getenv("CVS2_GD_ASYNC") != NULL && atoi(getenv("CVS2_GD_ASYNC")) != 0;
        gd_seek = e != NULL && atoi(e) >= 0 ? (unsigned)atoi(e) : 5;
        if (async_on) {
            host_log("gd: the game's requested reads done on another thread (CVS2_GD_ASYNC), a read's first byte "
                     "%u frames after it is asked for (CVS2_GD_SEEK), the rest at %u KB a second", gd_seek, GD_RATE >> 10);
        }
    }
    return async_on;
}

static void ahead_after(const char* name);
static void next_after(const char* name, int sync);
static void team_after_read(const char* name, Sint32 nsct);

/* the reader's read finished, waited for if need be */
static void async_end(void) {
    uint64_t fe = fl_now();
    PROF_START(t0);
    float ms = 0.0f;
    int waited = async_job == 1 && host_read_busy();
    size_t got = async_job == 1 ? host_read_end(&ms) : 0;
    if (async_job == 2) {
        /* a load read ahead: taken now, else read here */
        size_t want = (async_bytes + GDD_SCT_SIZE - 1) / GDD_SCT_SIZE * GDD_SCT_SIZE;
        const char* path = dc_gd_path(async_gd->name);
        if (!(host_ahead_has(path) && host_ahead_take((size_t)async_pos, async_buf, want, &ms)) &&
            !host_small_take(path, (size_t)async_pos, async_buf, want)) {
            size_t n = dc_file_read(async_gd->f, async_pos, async_buf, async_bytes);
            memset((char*)async_buf + n, 0, want - n);
        }
        async_gd->pos = async_pos + (long)want;
    }
    if (async_job == 1 && got < async_bytes) {
        /* never the game's data cleared for a read that failed: it is read here instead */
        size_t again = dc_file_read(async_gd->f, async_pos, async_buf, async_bytes);
        host_log("gd %s: the reader read %u of %u bytes at %ld; read here instead: %u (frame %u)", async_gd->name,
                 (unsigned)got, (unsigned)async_bytes, async_pos, (unsigned)again, host_frame());
    }
    host_fills++;
    async_gd->stat = GDD_STAT_COMPLETE;
    if (trace) {
        if (async_job == 1) {
            host_log("gd read %u KB in %.1f ms on the reader (frame %u%s)", (unsigned)(got >> 10), (double)ms,
                     host_frame(), waited ? ", waited for" : "");
        } else if (async_job == 2) {
            host_log("gd %s taken as read ahead at its end (frame %u)", async_gd->name, host_frame());
        }
    }
    if (async_sync) {
        next_after(async_gd->name, async_job == 1);   /* what gdFsRead reads ahead after it */
    } else {
        ahead_after(async_gd->name);
        next_after(async_gd->name, 0);
    }
    team_after_read(async_gd->name, (Sint32)(async_bytes / GDD_SCT_SIZE));
    async_gd = NULL;
    PROF_STOP(PZ_GD_READ, t0);
    fl.end_ns += fl_now() - fe;
}

#define async_wait(gd) ((gd) == async_gd && (gd) != NULL ? async_end() : (void)0)

/* CVS2_GD_AHEAD=1: the files opened lately, and the texture file read ahead after its models' */
#define AHEAD_MOST 0x1A4000      /* the select's faces, DM01FAC.BIN, are 1680 KB */
static int ahead_on = -1;
static char opened[16][32];
static unsigned opened_n;

static int gd_ahead(void) {
    if (ahead_on < 0) {
        ahead_on = getenv("CVS2_GD_AHEAD") != NULL && atoi(getenv("CVS2_GD_AHEAD")) != 0;
        if (ahead_on) {
            host_log("gd: a models file's textures read ahead (CVS2_GD_AHEAD)");
        }
    }
    return ahead_on;
}

static void ahead_after(const char* name) {
    size_t n = strlen(name);
    char tex[32];
    unsigned i;
    if (!gd_ahead() || n < 7 || n >= sizeof tex || strcmp(name + n - 7, "POL.BIN") != 0) {
        return;
    }
    memcpy(tex, name, n - 7);
    strcpy(tex + n - 7, "TEX.BIN");
    for (i = 0; i < 16; i++) {
        if (strcmp(opened[i], tex) == 0) {
            return;                     /* read lately already */
        }
    }
    if (!host_ahead_idle()) {
        return;                         /* another file read ahead, still to be taken */
    }
    if (host_ahead_start(dc_gd_path(tex), AHEAD_MOST) && trace) {
        host_log("gd %s read ahead (frame %u)", tex, host_frame());
    }
}

/* CVS2_GD_NEXT=1: the textures the menus read whole with gdFsRead, in the frame they are wanted, read ahead after
   the file the game reads before them, when that one came from the reader or the read-ahead (there is time then)
   and nothing else is read ahead: the main menu's after the title's sounds, the mode select's after the main menu's.
   And the main menu's again once the opening's music is read, in place of anything read ahead: the title follows.
   On the PSP, the small files read in the same frame as those are read whole on the reader after any read (the main
   menu's sounds, read at the title and again at the menu, its models, the select's models and memory card screen),
   and the select's faces (1680 KB) are read ahead after the mode select's textures, in place of anything read ahead,
   with the files the select reads at once as it starts (its models, textures, small faces and sounds) read whole;
   the opening's sounds after the ranking's last textures. A small one only with NEXT_SPARE free in the heap besides */
static const struct {
    const char *after, *next;
    int first;          /* in place of what is read ahead, after a read here too */
    int small;          /* a small file, read whole */
} next_files[] = {
    { "SE_SYUK.BIN", "DM07TEX.BIN", 0, 0 }, { "DM07TEX.BIN", "DM0CTEX.BIN", 0, 0 },
    { "ADX_OPEN.BIN", "DM07TEX.BIN", 1, 0 },
#if defined(__PSP__)
    { "SE_SYUK.BIN", "SE_SYUK.BIN", 0, 1 }, { "SE_SYUK.BIN", "DM07POL.BIN", 0, 1 },
    { "DM07TEX.BIN", "DM0CPOL.BIN", 0, 1 }, { "DM01POL.BIN", "SELVMU.BIN", 0, 1 },
    { "DC10TEX.BIN", "DM01FAC.BIN", 1, 0 },
    { "DC10TEX.BIN", "DM00POL.BIN", 0, 1 }, { "DC10TEX.BIN", "DM00TEX.BIN", 0, 1 },
    { "DC10TEX.BIN", "DM00FAC.BIN", 0, 1 }, { "DC10TEX.BIN", "SND_SELE.BIN", 0, 1 },
    { "DM14TEX.BIN", "SND_OPEN.BIN", 0, 1 },
#endif
};
#define NEXT_SMALL_MOST (256 << 10)
#define NEXT_SPARE (5u << 20)       /* what the heap keeps free for the game besides a small one */
static int next_on = -1;

/* after name is read: on the reader or from the read-ahead, else here (sync) */
static void next_after(const char* name, int sync) {
    unsigned i;
    if (next_on < 0) {
        next_on = gd_ahead() && getenv("CVS2_GD_NEXT") != NULL && atoi(getenv("CVS2_GD_NEXT")) != 0;
        if (next_on) {
            host_log("gd: the menus' textures read ahead after the files before them (CVS2_GD_NEXT)");
        }
    }
    if (!next_on) {
        return;
    }
    for (i = 0; i < sizeof next_files / sizeof next_files[0]; i++) {
        if (next_files[i].small) {
            if (strcmp(name, next_files[i].after) != 0) {
                continue;
            }
#if defined(__PSP__)
            if (psp_mem_free() < host_small_pending() + NEXT_SMALL_MOST + NEXT_SPARE) {
                if (trace) {
                    host_log("gd %s not read whole after %s: %u KB free (frame %u)", next_files[i].next, name,
                             (unsigned)(psp_mem_free() >> 10), host_frame());
                }
                continue;
            }
#endif
            if (host_small_start(dc_gd_path(next_files[i].next), NEXT_SMALL_MOST) && trace) {
                host_log("gd %s read whole after %s (frame %u)", next_files[i].next, name, host_frame());
            }
            continue;
        }
        if (strcmp(name, next_files[i].after) != 0 || (sync && !next_files[i].first) ||
            (!next_files[i].first && !host_ahead_idle()) || host_ahead_has(dc_gd_path(next_files[i].next))) {
            continue;
        }
        if (host_ahead_start(dc_gd_path(next_files[i].next), AHEAD_MOST) && trace) {
            host_log("gd %s read ahead after %s (frame %u)", next_files[i].next, name, host_frame());
        }
    }
#if defined(__PSP__)
    /* the stage the select shows (STGxxTEX) is the one fought on: its sounds (SND_STxx), read as the VS screen
       starts, read whole */
    if (strlen(name) == 12 && strncmp(name, "STG", 3) == 0 && name[3] != 'E' && strcmp(name + 5, "TEX.BIN") == 0 &&
        psp_mem_free() >= host_small_pending() + NEXT_SMALL_MOST + NEXT_SPARE) {
        char snd[16];
        snprintf(snd, sizeof snd, "SND_ST%.2s.BIN", name + 3);
        if (host_small_start(dc_gd_path(snd), NEXT_SMALL_MOST) && trace) {
            host_log("gd %s read whole after %s (frame %u)", snd, name, host_frame());
        }
    }
#endif
}

/* a file read on the music's reader, as if read here: what is read ahead after it */
void dc_gd_read_elsewhere(const char* name) {
    next_after(name, 1);
}

/* the file's sectors from the read-ahead, if they are there (and read already, when done) */
static int ahead_take(GDFS gd, Sint32 nsct, void* buf, int done) {
    size_t want = (size_t)nsct * GDD_SCT_SIZE;
    float ms;
    uint64_t t0;
    if (ahead_on <= 0 || host_ahead_has(dc_gd_path(gd->name)) < 1 + done) {
        return 0;
    }
    t0 = ticks_now();
    if (!host_ahead_take((size_t)gd->pos, buf, want, &ms)) {
        PROF_ADD(PZ_GD_READ, ticks_now() - t0);
        return 0;
    }
    host_fills++;
    gd->pos += (long)want;
    gd->stat = GDD_STAT_COMPLETE;
    if (trace) {
        host_log("gd %u KB taken from the read-ahead (read in %.1f ms), %.1f ms here (frame %u)",
                 (unsigned)(want >> 10), (double)ms, (double)(ticks_now() - t0) / TICKS_MS,
                 host_frame());
    }
    next_after(gd->name, 0);
    PROF_ADD(PZ_GD_READ, ticks_now() - t0);
    return 1;
}

/* CVS2_GD_KEEP=n: the files the game closes kept open, the last n (1: KEEP_MOST), for when it opens one again; the
   one pushed out closed on the reader. A file read ahead is opened as the reader left it */
#define KEEP_MOST 8
#define GD_HANDLES 6            /* the PSP: the most of the folder's files kept open with KEEP */
static int keep_on = -1, keep_most = KEEP_MOST;
static struct {
    char name[32];
    DC_FILE* f;
    Sint32 size;
    unsigned used;
} kept[KEEP_MOST];
static unsigned keep_clock, keep_hits, keep_opens;

static DC_FILE* keep_take(const char* name, Sint32* size) {
    unsigned i;
    if (keep_on < 0) {
        keep_on = getenv("CVS2_GD_KEEP") != NULL && atoi(getenv("CVS2_GD_KEEP")) != 0;
        keep_most = keep_on && atoi(getenv("CVS2_GD_KEEP")) > 1 && atoi(getenv("CVS2_GD_KEEP")) < KEEP_MOST
                        ? atoi(getenv("CVS2_GD_KEEP"))
                        : KEEP_MOST;
        if (keep_on) {
            host_log("gd: the last %d files closed kept open for the game's next opens (CVS2_GD_KEEP)", keep_most);
        }
    }
    if (!keep_on) {
        return NULL;
    }
    keep_opens++;
    for (i = 0; i < (unsigned)keep_most; i++) {
        if (kept[i].f != NULL && strcmp(kept[i].name, name) == 0) {
            DC_FILE* f = kept[i].f;
            kept[i].f = NULL;
            *size = kept[i].size;
            keep_hits++;
            if (trace) {
                host_log("gd %s open still (%u of %u opens so)", name, keep_hits, keep_opens);
            }
            return f;
        }
    }
    return NULL;
}

#if defined(__PSP__)
/* CVS2_GD_HANDLES=n: with more than n of the folder's files open, the kept files' handles let go of, the oldest
   first (they are opened again at their next read): the memory stick lets few files be open at once */
static void keep_handles_cap(void) {
    static int most = -1;
    if (most < 0) {
        most = getenv("CVS2_GD_HANDLES") != NULL ? atoi(getenv("CVS2_GD_HANDLES")) : GD_HANDLES;
        host_log("gd: at most %d of the disc's files kept open (CVS2_GD_HANDLES)", most);
    }
    while (dc_files_open() > most) {
        unsigned i, at = KEEP_MOST;
        for (i = 0; i < (unsigned)keep_most; i++) {
            if (kept[i].f != NULL && dc_file_has_handle(kept[i].f) && (at == KEEP_MOST || kept[i].used < kept[at].used)) {
                at = i;
            }
        }
        if (at == KEEP_MOST) {
            return;
        }
        dc_file_let_go(kept[at].f);
    }
}
#endif

#if defined(__PSP__)
/* every kept file's handle let go of; how many */
static int keep_handles_let_go(void) {
    unsigned i;
    int n = 0;
    for (i = 0; i < (unsigned)keep_most; i++) {
        if (kept[i].f != NULL && dc_file_has_handle(kept[i].f)) {
            dc_file_let_go(kept[i].f);
            n++;
        }
    }
    return n;
}
#endif

/* 1 when gd's file is kept */
static int keep_put(GDFS gd) {
    unsigned i, at = 0;
    if (keep_on <= 0) {
        return 0;
    }
    for (i = 0; i < (unsigned)keep_most; i++) {
        if (kept[i].f == NULL) {
            at = i;
            break;
        }
        if (kept[i].used < kept[at].used) {
            at = i;
        }
    }
    if (kept[at].f != NULL) {
        host_close_later(kept[at].f);
    }
    snprintf(kept[at].name, sizeof kept[at].name, "%s", gd->name);
    kept[at].f = gd->f;
    kept[at].size = gd->size;
    kept[at].used = ++keep_clock;
#if defined(__PSP__)
    keep_handles_cap();
#endif
    return 1;
}

/* CVS2_GD_PROGS=1: the six players' programs (S_PLxxA to S_PLxxF), read at once as a fight begins, opened and read on
   the reader once their names are known. The players' voices (PLxx_VOI) come just before, a character's once, in the
   programs' order; the faces (PLxx_FAC) before those, each team's three in turn, and the programs take a character
   from each team in turn. So the faces name all six once the voices have named every character among them */
static int progs_on = -1;
static char voices[6][3], faces[6][3];
static unsigned nvoices, nfaces;

static int in_names(char (*names)[3], unsigned n, const char* who) {
    unsigned i;
    for (i = 0; i < n; i++) {
        if (memcmp(names[i], who, 2) == 0) {
            return 1;
        }
    }
    return 0;
}

static int is_pl(const char* name, const char* end) {
    return strncmp(name, "PL", 2) == 0 && strlen(name) == 12 && strcmp(name + 4, end) == 0;
}

static void progs_start(char (*who)[3]) {
    unsigned k;
    for (k = 0; k < 6; k++) {
        char prog[32];
        snprintf(prog, sizeof prog, "S_PL%s%c.BIN", who[k], (char)('A' + k));
        if (host_small_start(dc_gd_path(prog), 64 << 10) && trace) {
            host_log("gd %s read ahead (frame %u)", prog, host_frame());
        }
    }
}

static void progs_after_open(const char* name) {
    unsigned k, distinct = 0;
    if (progs_on < 0) {
        progs_on = getenv("CVS2_GD_PROGS") != NULL && atoi(getenv("CVS2_GD_PROGS")) != 0;
        if (progs_on) {
            host_log("gd: the players' programs read ahead once their voices are read (CVS2_GD_PROGS)");
        }
    }
    if (!progs_on) {
        return;
    }
    if (is_pl(name, "_FAC.BIN")) {
        if (nfaces == 6) {
            memmove(faces[0], faces[1], sizeof faces - sizeof faces[0]);
            nfaces = 5;
        }
        memcpy(faces[nfaces], name + 2, 2);
        faces[nfaces++][2] = 0;
        nvoices = 0;
        return;
    }
    if (!is_pl(name, "_VOI.BIN")) {
        nvoices = 0;
        return;
    }
    if (nvoices == 0) {
        host_small_drop();
    }
    if (nvoices < 6) {
        memcpy(voices[nvoices], name + 2, 2);
        voices[nvoices++][2] = 0;
    }
    for (k = 0; nfaces == 6 && k < 6; k++) {
        distinct += !in_names(faces, k, faces[k]);
        if (!in_names(voices, nvoices, faces[k])) {
            distinct = 99;
        }
    }
    if (nfaces == 6 && distinct == nvoices) {
        char who[6][3];
        for (k = 0; k < 6; k++) {
            memcpy(who[k], faces[k / 2 + (k & 1) * 3], 3);
        }
        progs_start(who);
        nvoices = nfaces = 0;
    } else if (nvoices == 6) {
        progs_start(voices);
        nvoices = 0;
    }
}

/* CVS2_GD_TEAM=1: the fighters' files that the game reads whole as they come in, its frames stopped for them on the
   memory stick or SD card, read ahead on the reader in the team's order, which the game gives (dc_team.c): their packs
   (PLxxPAK.BIN, about 1 MB) and their sounds (SND_PLxx.BIN, about 450 KB, both sides' read again as each round
   starts). Once the stage's sounds (SND_STxx) are read, each side's first pack; once a pack is read, the other
   side's, if it is still to be read, and both sides' sounds; once the round has started, each side's next member's
   pack, the one that comes in after a KO. A big read of another file (a menu's, a stage's, but the effects' that the
   attract's fights read after the packs) lets them go, as the fight
   is over. Only how long a read takes changes, not what the game finds.
   The heap is what limits them: on a 64 MB PSP the game's own use rises by 4.7 MB at a match's first round start
   (the fighters' textures, 2.2 MB of it for a moment) and hardly moves after. So one is started only when the heap
   has its size free besides what those queued will take and what the game may still want while it is held:
   ROUND_SPARE for the sounds held over a match's first round start, TEAM_SPARE for the rest. None is started in a
   match after an allocation of the game's has failed and let them all go (psp_mem.c). One that didn't fit is tried
   again each half second (dc_gd_frame). The 3DS's heap is what it has never taken and the free space at its top
   (ctr_heap_free); the MiSTer's Linux has room for them all */
#if defined(__PSP__)
#define heap_free() psp_mem_free()
#define heap_lets_go() psp_mem_lets_go()
#elif defined(__3DS__)
#define heap_free() ctr_heap_free()
#define heap_lets_go() 0u
#else
#define heap_free() (64u << 20)
#define heap_lets_go() 0u
#endif
#define TEAM_MOST 4
#define PAK_MOST 0x140000           /* the biggest pack is 1210 KB */
#define SND_MOST 0x80000            /* the biggest sounds 507 KB */
#define TEAM_SPARE (2u << 20)       /* what the heap keeps free for the game besides them */
#define ROUND_SPARE (5u << 20)      /* and while a match's first round start is to come */
#define TEAM_BIG (256u << 10)
static int team_on = -1;
static char team_have[TEAM_MOST][16];   /* those read ahead */
static char side_read[2][16];           /* each side's pack the game read last */
static char side_snd[2][16];            /* and its sounds since */
static int round_first;                 /* the match's first round start still to come */
static unsigned team_lets;              /* heap_lets_go() as the match began */
static int team_retry;                  /* one wanted didn't fit, in a match */

static int is_pak(const char* name) {
    return strlen(name) == 11 && strncmp(name, "PL", 2) == 0 && strcmp(name + 4, "PAK.BIN") == 0;
}

static int is_snd(const char* name) {
    return strlen(name) == 12 && strncmp(name, "SND_PL", 6) == 0 && strcmp(name + 8, ".BIN") == 0;
}

static int team_wanted(char (*want)[16], int n, const char* name) {
    int k;
    for (k = 0; k < n; k++) {
        if (strcmp(want[k], name) == 0) {
            return 1;
        }
    }
    return 0;
}

/* side's member's pack (snd 0) or sounds (1), after places on, into name; 0 when there is none */
static int team_file(int side, int after, int snd, char* name) {
    int c = dc_program.team(side, after);
    if (c < 0 || c > 0xFF) {
        return 0;
    }
    snprintf(name, 16, snd ? "SND_PL%02X.BIN" : "PL%02XPAK.BIN", (unsigned char)c);
    return 1;
}

/* name wanted; started, if it isn't held, only with spare bytes free for the game besides it (0: kept, not started) */
static void team_want(char (*want)[16], uint32_t* spare, int* n, const char* name, uint32_t keep) {
    if (*n < TEAM_MOST && !team_wanted(want, *n, name)) {
        spare[*n] = keep;
        strcpy(want[(*n)++], name);
    }
}

static void team_let_go(int k, const char* why) {
    host_small_forget(dc_gd_path(team_have[k]));
    if (trace) {
        host_log("gd %s let go of%s%s (frame %u)", team_have[k], why[0] ? " after " : "", why, host_frame());
    }
    team_have[k][0] = 0;
}

/* quiet: a try again, its refusals not logged */
static void team_ahead(int quiet) {
    char want[TEAM_MOST][16], name[16];
    uint32_t spare[TEAM_MOST];
    int n = 0, side, k, started = side_snd[0][0] != 0 && side_snd[1][0] != 0;
    for (side = 0; side < 2; side++) {
        if (team_file(side, 0, 0, name) && strcmp(side_read[side], name) != 0) {
            team_want(want, spare, &n, name, TEAM_SPARE);      /* taken before the round starts */
        }
    }
    for (side = 0; side < 2; side++) {
        if (side_read[side][0] != 0 && team_file(side, 0, 1, name) && strcmp(side_snd[side], name) != 0) {
            team_want(want, spare, &n, name, round_first ? ROUND_SPARE : TEAM_SPARE);
        }
    }
    for (side = 0; side < 2; side++) {
        if (team_file(side, 1, 0, name)) {
            team_want(want, spare, &n, name, started ? TEAM_SPARE : 0);
        }
    }
    for (k = 0; k < TEAM_MOST; k++) {
        if (team_have[k][0] != 0 && !team_wanted(want, n, team_have[k])) {
            team_let_go(k, "");
        }
    }
    if (heap_lets_go() != team_lets) {
        static unsigned told = ~0u;
        if (told != team_lets) {
            told = team_lets;
            host_log("gd: the fighters' files not read ahead until the next match: the game was short of memory "
                     "(frame %u)", host_frame());
        }
        return;
    }
    for (k = 0; k < n; k++) {
        size_t most = is_snd(want[k]) ? SND_MOST : PAK_MOST;
        uint32_t free_now = heap_free(), to_come = (uint32_t)host_small_pending();
        int at;
        if (spare[k] == 0 || team_wanted(team_have, TEAM_MOST, want[k])) {
            continue;
        }
        for (at = 0; at < TEAM_MOST && team_have[at][0] != 0; at++) {
        }
        if (at == TEAM_MOST || free_now < to_come + most + spare[k] || !host_small_start(dc_gd_path(want[k]), most)) {
            team_retry = 1;
            if (trace && !quiet) {
                host_log("gd %s not read ahead: %u KB free, %u KB to come, %u KB kept (frame %u)", want[k],
                         (unsigned)(free_now >> 10), (unsigned)(to_come >> 10), (unsigned)(spare[k] >> 10),
                         host_frame());
            }
            continue;
        }
        strcpy(team_have[at], want[k]);
        if (trace) {
            host_log("gd %s read ahead for the team: %u KB free, %u KB to come, %u KB kept (frame %u)", want[k],
                     (unsigned)(free_now >> 10), (unsigned)(to_come >> 10), (unsigned)(spare[k] >> 10), host_frame());
        }
    }
}

/* the side whose member's file name is, the first without it when both sides have the character; else -1 */
static int team_side(const char* name, char (*got)[16], int snd) {
    char mine[16];
    int side, at = -1;
    for (side = 1; side >= 0; side--) {
        if (team_file(side, 0, snd, mine) && strcmp(mine, name) == 0 && (at < 0 || strcmp(got[side], name) != 0)) {
            at = side;
        }
    }
    return at;
}

/* after the game reads nsct sectors of name */
static void team_after_read(const char* name, Sint32 nsct) {
    int k;
    if (team_on < 0) {
        team_on = dc_program.team != NULL && getenv("CVS2_GD_TEAM") != NULL && atoi(getenv("CVS2_GD_TEAM")) != 0;
        if (team_on) {
            host_log("gd: the fighters' packs and sounds read ahead in the team's order (CVS2_GD_TEAM)");
        }
    }
    if (!team_on) {
        return;
    }
    if (is_pak(name) || is_snd(name)) {
        int snd = is_snd(name), side = team_side(name, snd ? side_snd : side_read, snd);
        if (side >= 0) {
            strcpy(snd ? side_snd[side] : side_read[side], name);
        }
        if (!snd) {
            side_snd[0][0] = side_snd[1][0] = 0;    /* both read again at the next round */
        } else if (side_snd[0][0] != 0 && side_snd[1][0] != 0) {
            round_first = 0;
        }
        for (k = 0; k < TEAM_MOST; k++) {
            if (strcmp(team_have[k], name) == 0) {
                team_have[k][0] = 0;        /* taken */
            }
        }
        team_ahead(0);
    } else if (strncmp(name, "SND_ST", 6) == 0) {
        /* the stage's sounds, read as the match's VS screen starts: both sides' first packs then */
        side_read[0][0] = side_read[1][0] = side_snd[0][0] = side_snd[1][0] = 0;
        round_first = 1;
        team_lets = heap_lets_go();
        team_ahead(0);
    } else if ((uint32_t)nsct * GDD_SCT_SIZE >= TEAM_BIG && strncmp(name, "PL", 2) != 0 &&
               strncmp(name, "EM", 2) != 0 && strncmp(name, "S_PL", 4) != 0 && strncmp(name, "EFCT", 4) != 0) {
        for (k = 0; k < TEAM_MOST; k++) {
            if (team_have[k][0] != 0) {
                team_let_go(k, name);
            }
        }
        side_read[0][0] = side_read[1][0] = side_snd[0][0] = side_snd[1][0] = 0;
        team_retry = 0;     /* the match over */
    }
}

static void keep_close_all(void) {
    unsigned i;
    for (i = 0; i < KEEP_MOST; i++) {
        if (kept[i].f != NULL) {
            dc_file_close(kept[i].f);
            kept[i].f = NULL;
        }
    }
}
#else
#define read_begin() 0
#define read_end(what, t0, bytes) ((void)(t0))
#define async_wait(gd) ((void)0)
#define team_after_read(name, nsct) ((void)0)
#endif

/* once a frame (pdExecPeripheralServer) */
void dc_gd_frame(void) {
#ifdef GD_READER
    static unsigned n;
    if (team_on > 0 && team_retry && ++n % 30 == 0) {
        team_retry = 0;
        team_ahead(1);
    }
#endif
}

/* the disc read in place from its pack (dc_image.c) or its image, when there is one that can be. The 3DS reads the
   folder's files, unpacked from an image at the first start, unless CVS2_DISC_IN_PLACE=1 (an image but a CHD) or
   CVS2_DISC_CHD=1 (a CHD too); the PSP reads an image but a CHD in place unless CVS2_DISC_IN_PLACE=0, as its memory
   stick takes about 23 ms to open each of a folder's files. CVS2_DISC_CHD=0 refuses a CHD elsewhere, and
   CVS2_DISC_FILES=1 takes the folder's files */
int dc_gd_mount(const char* disc_path) {
    const char* files = getenv("CVS2_DISC_FILES");
    const char* chd = getenv("CVS2_DISC_CHD");
#if defined(__3DS__) || defined(__PSP__)
    const char* in_place = getenv("CVS2_DISC_IN_PLACE");
    int chd_ok = chd != NULL && atoi(chd) != 0;
#ifdef __PSP__
    int place = in_place == NULL || atoi(in_place) != 0;
#else
    int place = in_place != NULL && atoi(in_place) != 0;
#endif
    if (!chd_ok && !place && !dc_pack_there(disc_path)) {
        files = "1";
    }
#else
    int chd_ok = chd == NULL || atoi(chd) != 0;
#endif
    if (files != NULL && atoi(files) != 0) {
        dc_image_unmount();
        return 0;
    }
    snprintf(root, sizeof root, "%s", disc_path);
    if (!dc_image_mount(disc_path, chd_ok)) {
        return 0;
    }
    if (dc_disc_missing(disc_path) != NULL) {
        dc_image_unmount();
        return 0;
    }
    return 1;
}

struct DC_FILE {
    FILE* f;                    /* the folder's file, or NULL: the image's, or one not opened yet */
    uint32_t lba, size;
    char later[32];             /* a folder's file opened at its first read, on whichever thread reads it */
};

#ifdef GD_READER
#include <strings.h>
/* the folder's files and their sizes, listed once: a file opened is opened at its first read, so that a read on the
   reader leaves the game's thread nothing to wait for (an open costs the memory stick 15-20 ms, and the 3DS's SD card
   up to 150 ms in a folder of 760 files) */
typedef struct {
    char name[32];
    long size;
} LISTED;
static LISTED* listed;
static int n_listed, max_listed;

static void list_add(const char* name, long size) {
    if (n_listed == max_listed) {
        LISTED* more = realloc(listed, (size_t)(max_listed + 256) * sizeof *listed);
        if (more == NULL) {
            return;
        }
        listed = more;
        max_listed += 256;
    }
    if (strlen(name) < sizeof listed[0].name) {
        strcpy(listed[n_listed].name, name);
        listed[n_listed++].size = size;
    }
}

static int by_listed_name(const void* a, const void* b) {
    return strcasecmp(((const LISTED*)a)->name, ((const LISTED*)b)->name);
}

static void list_forget(void) {
    free(listed);
    listed = NULL;
    n_listed = max_listed = 0;
}

static void list_folder(void) {
    list_forget();
    if (host_dir_list(root, list_add)) {
        qsort(listed, n_listed, sizeof *listed, by_listed_name);
        host_log("gd: %d files listed in %s, each opened at its first read", n_listed, root);
    } else {
        n_listed = 0;
    }
}

#if defined(__PSP__)
/* CVS2_GD_OPEN_TEST=1 (tests): how many of the folder's files can be open at once */
static void open_test(void) {
    static FILE* f[256];
    char path[1100];
    int n = 0, i, err = 0;
    for (n = 0; n < 256 && n < n_listed; n++) {
        snprintf(path, sizeof path, "%s/%s", root, listed[n].name);
        if ((f[n] = fopen(path, "rb")) == NULL) {
            err = errno;
            break;
        }
    }
    for (i = 0; i < n; i++) {
        fclose(f[i]);
    }
    host_log("gd: %d files opened at once%s (errno %d)", n, n < 256 && n < n_listed ? ", then no more" : "", err);
}

/* one open and close of path, in ms, whether or not it opens */
static double open_ms(const char* path, int* opened) {
    uint64_t t = fl_now();
    FILE* f = fopen(path, "rb");
    *opened = f != NULL;
    if (f != NULL) {
        fclose(f);
    }
    return (double)(fl_now() - t) / 1e6;
}

/* CVS2_GD_OPEN_TIME=1 (tests): what an open of the folder's files costs, against one beside it in a smaller folder,
   and a name not there (the whole folder looked through) */
static void open_time(void) {
    static const char* others[] = { "EBOOT.PBP", "cvs2.cfg", "PARAM.SFO" };
    char path[1100], up[1024];
    int i, k, ok;
    double ms;
    char* cut;
    if (n_listed == 0) {
        return;
    }
    for (k = 0; k < 2; k++) {
        for (i = 0; i < 3; i++) {
            const char* name = listed[i == 0 ? 0 : i == 1 ? n_listed / 2 : n_listed - 1].name;
            snprintf(path, sizeof path, "%s/%s", root, name);
            ms = open_ms(path, &ok);
            host_log("gd: opening %s took %.1f ms%s", name, ms, ok ? "" : " (not opened)");
        }
        snprintf(path, sizeof path, "%s/NOT_THERE.BIN", root);
        ms = open_ms(path, &ok);
        host_log("gd: looking for a file not in the folder took %.1f ms", ms);
    }
    snprintf(up, sizeof up, "%s", root);
    if ((cut = strrchr(up, '/')) != NULL) {
        *cut = 0;
        for (i = 0; i < 3; i++) {
            snprintf(path, sizeof path, "%s/%s", up, others[i]);
            ms = open_ms(path, &ok);
            host_log("gd: opening %s beside the folder took %.1f ms%s", path, ms, ok ? "" : " (not there)");
        }
    }
}
#endif

static const LISTED* list_find(const char* path) {
    size_t n = strlen(root);
    LISTED key;
    if (n_listed == 0 || strncmp(path, root, n) != 0 || path[n] != '/' || strchr(path + n + 1, '/') != NULL ||
        strlen(path + n + 1) >= sizeof key.name) {
        return NULL;
    }
    strcpy(key.name, path + n + 1);
    return bsearch(&key, listed, n_listed, sizeof *listed, by_listed_name);
}
#endif

static int file_now(DC_FILE* d, const char* path);

const char* dc_gd_path(const char* name) {
    static char path[1200];
    snprintf(path, sizeof path, "%s/%s", root, name);
    return path;
}

DC_FILE* dc_file_open(const char* path, long* size) {
    DC_FILE* d = malloc(sizeof *d);
    size_t n = strlen(root);
    if (d == NULL) {
        return NULL;
    }
    d->f = NULL;
    d->later[0] = 0;
    /* the English patch's files first, when they are read */
    if (strncmp(path, root, n) == 0 && path[n] == '/' && dc_eng_file(path + n + 1, &d->lba, &d->size)) {
        *size = (long)d->size;
        return d;
    }
    if (dc_image_mounted()) {
        if (strncmp(path, root, n) == 0 && path[n] == '/' && dc_image_file(path + n + 1, &d->lba, &d->size)) {
            *size = (long)d->size;
            return d;
        }
        free(d);
        return NULL;
    }
#ifdef GD_READER
    {
        const LISTED* l = list_find(path);
        if (l != NULL) {
            strcpy(d->later, l->name);
            *size = l->size;
            return d;
        }
    }
#endif
    if (!file_now(d, path)) {
        free(d);
        return NULL;
    }
    fseek(d->f, 0, SEEK_END);
    *size = ftell(d->f);
    return d;
}

static int files_open;      /* the folder's files open now, on any thread */

int dc_files_open(void) {
    return __atomic_load_n(&files_open, __ATOMIC_RELAXED);
}

/* the folder's file opened */
static int file_now(DC_FILE* d, const char* path) {
    uint64_t fo = fl_now();
    d->f = fopen(path, "rb");
    fl.fopen_ns += fl_now() - fo;
#if defined(__PSP__)
    if (trace) {
        host_log("gd fopen %s in %.1f ms on %s (frame %u)", d->later, (double)(fl_now() - fo) / 1e6,
                 host_on_reader() ? "the reader" : "the game's thread", host_frame());
    }
#endif
#if defined(__PSP__)
    if (d->f == NULL && !host_on_reader()) {
        /* the memory stick lets few files be open: the kept ones' handles let go of, and tried again */
        int err = errno, n = keep_handles_let_go();
        if (n > 0) {
            d->f = fopen(path, "rb");
            host_log("gd: %s could not be opened (errno %d), then %s with %d kept files let go of", path, err,
                     d->f != NULL ? "could" : "still not", n);
        }
    }
#endif
    if (d->f == NULL) {
        if (trace) {
            host_log("gd: %s could not be opened (errno %d, %d files open)", path, errno, dc_files_open());
        }
        return 0;
    }
    __atomic_add_fetch(&files_open, 1, __ATOMIC_RELAXED);
#ifdef GD_READER
    if (no_buf < 0) {
        no_buf = getenv("CVS2_GD_NOBUF") != NULL && atoi(getenv("CVS2_GD_NOBUF")) != 0;
        if (no_buf) {
            host_log("gd: the files read without stdio's buffer (CVS2_GD_NOBUF)");
        }
    }
    if (no_buf) {
        setvbuf(d->f, NULL, _IONBF, 0);
    }
#endif
    return 1;
}

size_t dc_file_read(DC_FILE* d, long off, void* to, size_t want) {
    if (d->f == NULL && d->later[0] == 0) {
        return dc_image_read(d->lba, d->size, (uint32_t)off, to, want);
    }
    if (d->f == NULL) {
        char path[1100];
        snprintf(path, sizeof path, "%s/%s", root, d->later);
#if defined(__PSP__)
        file_now(d, path);      /* if it fails, opened again below once the memory stick is back */
#else
        if (!file_now(d, path)) {
            return 0;
        }
#endif
    }
#if defined(__PSP__)
    {
        /* a handle gone bad (the PSP's sleep ends every open file's) opened again; while the memory stick is away for
           the sleep, again each 0.2 s until it is back */
        size_t got = d->f != NULL && fseek(d->f, off, SEEK_SET) == 0 ? fread(to, 1, want, d->f) : 0;
        if (got < want && (got == 0 || d->f == NULL || ferror(d->f)) && d->later[0] != 0) {
            char path[1100];
            int err = errno, tries = 0;
            snprintf(path, sizeof path, "%s/%s", root, d->later);
            do {
                dc_file_let_go(d);
                got = file_now(d, path) && fseek(d->f, off, SEEK_SET) == 0 ? fread(to, 1, want, d->f) : 0;
            } while (got == 0 && tries < 100 && host_stick_wait() && ++tries);
            host_log("gd: %s read %u of %u bytes after opening it again (errno %d before; %d waits for the memory "
                     "stick)", d->later, (unsigned)got, (unsigned)want, err, tries);
        }
        return got;
    }
#else
    if (fseek(d->f, off, SEEK_SET) != 0) {
        return 0;
    }
    return fread(to, 1, want, d->f);
#endif
}

#if defined(__PSP__)
int dc_file_has_handle(const DC_FILE* d) {
    return d->f != NULL && d->later[0] != 0;     /* one that can be let go of */
}

/* a listed file's handle closed, to be opened again at its next read: the memory stick lets few be open at once */
void dc_file_let_go(DC_FILE* d) {
    if (d != NULL && d->f != NULL && d->later[0] != 0) {
        fclose(d->f);
        d->f = NULL;
        __atomic_sub_fetch(&files_open, 1, __ATOMIC_RELAXED);
    }
}
#elif defined(CVS2_MISTER) || defined(__vita__) || defined(__XBOX360__)
/* the MiSTer and the Vita keep any number of files open */
int dc_file_has_handle(const DC_FILE* d) {
    (void)d;
    return 0;
}

void dc_file_let_go(DC_FILE* d) {
    (void)d;
}
#endif

void dc_file_close(DC_FILE* d) {
    if (d != NULL) {
        if (d->f != NULL) {
            uint64_t fc = fl_now();
            fclose(d->f);
            fl.fclose_ns += fl_now() - fc;
            __atomic_sub_fetch(&files_open, 1, __ATOMIC_RELAXED);
        }
        free(d);
    }
}

static DC_FILE* open_file(const char* name, Sint32* size) {
    long n = 0;
    DC_FILE* d = dc_file_open(dc_gd_path(name), &n);
    *size = (Sint32)n;
    return d;
}

long dc_gd_read_file(const char* name, void* buf, long max) {
    Sint32 size;
    DC_FILE* f = open_file(name, &size);
    uint64_t t0 = read_begin();
    long n;
    if (f == NULL) {
        return -1;
    }
    n = (long)dc_file_read(f, 0, buf, (size_t)max);
    read_end(name, t0, (size_t)n);
    dc_file_close(f);
    return n;
}

Sint32 gdFsInit(Sint32 max_open, void* work, Sint32 max_dirent, void* dirbuf) {
    (void)max_open;
    (void)work;
    (void)max_dirent;
    (void)dirbuf;
    return GDD_ERR_OK;
}

void gdFsFinish(void) {
    int i;
    async_wait(async_gd);
#ifdef GD_READER
    host_ahead_drop(1);
    host_small_drop();
    keep_close_all();
#endif
    for (i = 0; i < GD_MAX_OPEN; i++) {
        if (files[i].f != NULL) {
            dc_file_close(files[i].f);
            files[i].f = NULL;
        }
    }
}

/* the board's stop, before a restart forgets what the layer holds; the game's own gdFsFinish keeps the list */
void dc_gd_stop(void) {
    gdFsFinish();
#ifdef GD_READER
    list_forget();
#endif
}

static GDFS gdFsOpen_body(const char* fname, void* dirrec);
GDFS gdFsOpen(const char* fname, void* dirrec) {
    uint64_t t = fl_now();
    GDFS r = gdFsOpen_body(fname, dirrec);
    fl.open_ns += fl_now() - t;
    return r;
}

static GDFS gdFsOpen_body(const char* fname, void* dirrec) {
    int i;
    (void)dirrec;
    fl.gd_open++;
#if defined(__PSP__)
    if (trace) {
        const char* why = host_reader_why();
        if (why != NULL) {
            host_log("%s (frame %u)", why, host_frame());
        }
    }
#endif
#ifndef __3DS__
    if (getenv("CVS2_FRAMELOG")) {
        host_log("fl open %s (frame %u)", fname, host_frame());
    }
#endif
    for (i = 0; i < GD_MAX_OPEN; i++) {
        if (files[i].f == NULL) {
            GDFS gd = &files[i];
#ifdef GD_READER
            PROF_START(t0);
            long n = 0;
            gd->small = (gd->f = host_small_open(dc_gd_path(fname), &n)) != NULL;
            if (gd->f != NULL || (keep_on > 0 && (gd->f = host_ahead_file(dc_gd_path(fname), &n)) != NULL)) {
                gd->size = (Sint32)n;
            } else if ((gd->f = keep_take(fname, &gd->size)) == NULL) {
                gd->f = open_file(fname, &gd->size);
            }
            PROF_STOP(PZ_GD_OPEN, t0);
            progs_after_open(fname);
            snprintf(gd->name, sizeof gd->name, "%s", fname);
            snprintf(opened[opened_n++ % 16], sizeof opened[0], "%s", fname);
#else
            gd->f = open_file(fname, &gd->size);
#endif
            if (gd->f == NULL) {
                host_log("gdFsOpen: no %s on the disc", fname);
                return NULL;
            }
            if (getenv("CVS2_TRACE_GD")) {
                host_log("gd %s %X (frame %u, %d files open)", fname, gd->size, host_frame(), dc_files_open());
            }
            gd->pos = 0;
            gd->stat = GDD_STAT_IDLE;
            return gd;
        }
    }
    host_log("gdFsOpen: more than %d files open", GD_MAX_OPEN);
    return NULL;
}

static void gdFsClose_body(GDFS gd);
void gdFsClose(GDFS gd) {
    uint64_t t = fl_now();
    gdFsClose_body(gd);
    fl.open_ns += fl_now() - t;
}

static void gdFsClose_body(GDFS gd) {
    async_wait(gd);
    if (gd != NULL && gd->f != NULL) {
        PROF_START(t0);
#ifdef GD_READER
        if (!keep_put(gd)) {
            dc_file_close(gd->f);
        }
#else
        dc_file_close(gd->f);
#endif
        gd->f = NULL;
        PROF_STOP(PZ_GD_OPEN, t0);
    }
}

Sint32 gdFsGetFileSize(GDFS gd, Sint32* fsize) {
    if (gd == NULL || gd->f == NULL) {
        return 0;
    }
    *fsize = gd->size;
    return 1;
}

static void read_sectors(GDFS gd, Sint32 nsct, void* buf) {
    size_t want = (size_t)nsct * GDD_SCT_SIZE, got = 0;
    uint64_t fl0 = fl_now();
    PROF_START(t1);
    host_fills++;
    if (gd->pos < gd->size) {
        uint64_t t0 = read_begin();
#ifdef GD_READER
        /* not past the file's end: a read that reaches it costs the SD card another access */
        size_t n = (size_t)(gd->size - gd->pos) < want ? (size_t)(gd->size - gd->pos) : want;
#else
        size_t n = want;
#endif
        got = dc_file_read(gd->f, gd->pos, buf, n);
        read_end("read", t0, got);
    }
    memset((char*)buf + got, 0, want - got);
    gd->pos += (long)want;
    gd->stat = GDD_STAT_COMPLETE;
    fl.gd_ns += fl_now() - fl0;
    PROF_STOP(PZ_GD_READ, t1);
}

static Sint32 gdFsRead_body(GDFS gd, Sint32 nsct, void* buf) {
    if (gd == NULL || gd->f == NULL) {
        return -1;
    }
    fl.gd_sync++;
    async_wait(gd);
#ifdef GD_READER
    if (ahead_take(gd, nsct, buf, 0)) {
        team_after_read(gd->name, nsct);
        return GDD_ERR_OK;
    }
    {
        PROF_START(t0);
        if (host_small_take(dc_gd_path(gd->name), (size_t)gd->pos, buf, (size_t)nsct * GDD_SCT_SIZE)) {
            host_fills++;
            gd->pos += (long)nsct * GDD_SCT_SIZE;
            gd->stat = GDD_STAT_COMPLETE;
            PROF_STOP(PZ_GD_READ, t0);
            if (trace) {
                host_log("gd %s taken as read ahead (frame %u)", gd->name, host_frame());
            }
#if defined(__PSP__)
            next_after(gd->name, 0);
#endif
            team_after_read(gd->name, nsct);
            return GDD_ERR_OK;
        }
    }
    read_sectors(gd, nsct, buf);
    next_after(gd->name, 1);
    team_after_read(gd->name, nsct);
#else
    read_sectors(gd, nsct, buf);
#endif
    return GDD_ERR_OK;
}

Sint32 gdFsRead(GDFS gd, Sint32 nsct, void* buf) {
    uint64_t t = fl_now();
    Sint32 r = gdFsRead_body(gd, nsct, buf);
    fl.sync_ns += fl_now() - t;
    if (gd != NULL) {
        fl.gd_bytes += (uint32_t)nsct * GDD_SCT_SIZE;
    }
    return r;
}

Sint32 gdFsReqRd32(GDFS gd, Sint32 nsct, void* buf) {
    if (gd == NULL || gd->f == NULL) {
        return -1;
    }
    fl.gd_req++;
    if (gd != NULL) {
        fl.gd_bytes += (uint32_t)nsct * GDD_SCT_SIZE;
    }
#ifdef GD_READER
    if (gd_async() && gd->pos < gd->size) {
        size_t want = (size_t)nsct * GDD_SCT_SIZE;
        if (async_gd != NULL) {
            return 0;                   /* the drive busy: asked again */
        }
        uint32_t bytes = (uint32_t)(gd->size - gd->pos) < want ? (uint32_t)(gd->size - gd->pos) : (uint32_t)want;
        unsigned due = host_frame() + gd_seek + (unsigned)((bytes * 60ull + GD_RATE - 1) / GD_RATE);
        if (ahead_take(gd, nsct, buf, 1)) {
            async_job = 0;              /* in already, but complete when the drive would be */
        } else {
            if (host_ahead_has(dc_gd_path(gd->name))) {
                host_ahead_drop(0);      /* still being read: read here instead */
            }
            memset((char*)buf + bytes, 0, want - bytes);
            async_pos = gd->pos;
            async_buf = buf;
            async_bytes = bytes;
            if (!host_read_start(gd->f, gd->pos, buf, bytes)) {
                read_sectors(gd, nsct, buf);
                return nsct;
            }
            async_job = 1;
            gd->pos += (long)want;
        }
        async_due = due;
        async_sync = 0;
        gd->stat = GDD_STAT_READ;
        async_gd = gd;
        return nsct;
    }
#endif
    read_sectors(gd, nsct, buf);
    return nsct;
}

/* CVS2_GD_LOADS=1 (with CVS2_GD_ASYNC): the game's queued loads (dc_adx.c's ADXF_ReadNw32, which system.c's
   load_main looks at once a frame) read on the reader straight into the game's memory, its frames going on; complete
   LOAD_SEEK frames after they are asked for and the rest at CVS2_GD_LOAD_KB a second (GD_RATE), as gdFsReqRd32's, so
   on the same frames on every run, whether the file was read ahead or not. One read ahead, or still being read
   ahead, is taken at the end. 1 when the read is on its way, 0 when it can't be (the caller reads it itself) */
#define LOAD_SEEK 1
int dc_gd_load(GDFS gd, Sint32 nsct, void* buf) {
#ifdef GD_READER
    static int loads_on = -1;
    static uint32_t rate = GD_RATE;
    size_t want = (size_t)nsct * GDD_SCT_SIZE;
    uint32_t bytes;
    if (loads_on < 0) {
        const char* e = getenv("CVS2_GD_LOAD_KB");
        loads_on = gd_async() && getenv("CVS2_GD_LOADS") != NULL && atoi(getenv("CVS2_GD_LOADS")) != 0;
        rate = e != NULL && atoi(e) >= 64 ? (uint32_t)atoi(e) << 10 : GD_RATE;
        if (loads_on) {
            host_log("gd: the game's queued loads read on another thread, complete %u frames after they are asked for "
                     "and the rest at %u KB a second (CVS2_GD_LOADS, CVS2_GD_LOAD_KB)", LOAD_SEEK,
                     (unsigned)(rate >> 10));
        }
    }
    if (!loads_on || gd == NULL || gd->f == NULL || gd->pos >= gd->size) {
        return 0;
    }
    if (async_gd != NULL) {
        async_end();                    /* one read at a time: the one before is in now */
    }
    bytes = (uint32_t)(gd->size - gd->pos) < want ? (uint32_t)(gd->size - gd->pos) : (uint32_t)want;
    async_sync = 0;
    async_asked = host_frame();
    async_due = host_frame() + LOAD_SEEK + (unsigned)((bytes * 60ull + rate - 1) / rate);
    async_pos = gd->pos;
    async_buf = buf;
    async_bytes = bytes;
    memset((char*)buf + bytes, 0, want - bytes);
    if (gd->small || host_ahead_has(dc_gd_path(gd->name))) {
        async_job = 2;                  /* taken at the end */
    } else {
        if (!host_read_start(gd->f, gd->pos, buf, bytes)) {
            return 0;
        }
        async_job = 1;
        gd->pos += (long)want;
    }
    gd->stat = GDD_STAT_READ;
    async_gd = gd;
    fl.gd_req++;
    fl.gd_bytes += (uint32_t)want;
    if (trace) {
        host_log("gd %s loaded on the reader%s, %u KB, complete in frame %u (frame %u)", gd->name,
                 async_job == 2 ? " from the read-ahead" : "", (unsigned)(bytes >> 10), async_due, host_frame());
    }
    return 1;
#else
    (void)gd, (void)nsct, (void)buf;
    return 0;
#endif
}

/* the load on its way waited for, now */
void dc_gd_load_wait(GDFS gd) {
#ifdef GD_READER
    if (gd == async_gd && host_frame() == async_asked) {
        async_sync = 1;
    }
#endif
    async_wait(gd);
}

/* the handle's file and its size, for a read on another thread (the ADX player's read-ahead) */
DC_FILE* dc_gd_file(GDFS gd, long* size) {
    if (gd == NULL || gd->f == NULL) {
        return NULL;
    }
    async_wait(gd);
    *size = gd->size;
    return gd->f;
}

/* moves to a sector: from the file's start (origin 0), from where it is (1) or from its end (2) (the ADX player) */
Sint32 gdFsSeek(GDFS gd, Sint32 offset, Sint32 origin) {
    long base;
    if (gd == NULL || gd->f == NULL) {
        return -1;
    }
    async_wait(gd);
    base = origin == 1 ? gd->pos : origin == 2 ? (gd->size + GDD_SCT_SIZE - 1) / GDD_SCT_SIZE * GDD_SCT_SIZE : 0;
    gd->pos = base + (long)offset * GDD_SCT_SIZE;
    return GDD_ERR_OK;
}

Sint32 gdFsGetStat(GDFS gd) {
#ifdef GD_READER
    if (gd != NULL && gd == async_gd && (int)(host_frame() - async_due) >= 0) {
        async_end();
    }
#endif
    if (gd != NULL && gd->stat == GDD_STAT_READ) {
        fl.gd_wait++;
    }
    return gd != NULL ? gd->stat : GDD_STAT_IDLE;
}

GDFS gdFsGetSysHn(void) {
    return &sys_handle;
}

Sint32 gdFsGetDrvStat(void) {
    return GDD_DRVSTAT_PAUSE;
}

Sint32 gdFsReqDrvStat(void) {
    return GDD_ERR_OK;
}

void gdFsEntryErrFuncAll(GDFS_ERRFUNC func, void* obj) {
    (void)func;
    (void)obj;
}
