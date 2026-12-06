/*
 * start.c  Which version to run, from the data found (the arcade's GD-ROM and PIC from MAME's set, or its image
 * decrypted; the Japanese Dreamcast disc), and cvs2.cfg
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef CVS2_MISTER
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

#if defined(__3DS__)
#include "ctr_front.h"
#elif defined(__PSP__)
#include "psp_front.h"
#elif defined(CVS2_MISTER)
#include "mister_front.h"
#elif defined(__XBOX360__)
#include "x360_front.h"
#else
#include "sdl_front.h"
#endif

#include "aica.h"
#include "naomi_host.h"

#define CONFIG "cvs2.cfg"

#ifdef __vita__
#include "vita_front.h"     /* VITA_DATA_DIR */
#endif
/* the consoles that read the disc's files loose from a data folder of their own, never an image (cvs2-extract,
   tools/extract, takes them from one on a PC) */
#if defined(__vita__)
#define DATA_DIR VITA_DATA_DIR
#define LOOSE_ONLY 1
#define LOOSE_COPY "Copy that folder into ux0:data/."
#elif defined(__XBOX360__)
#define DATA_DIR X360_DATA_DIR
#define LOOSE_ONLY 1
#define LOOSE_COPY "Copy the disc folder inside it beside default.xex."
#endif

/* the sound's limiter (aica.c) by default: on the handhelds and the MiSTer; not on the PC, whose sound stays the
   board's mix exactly, clipping and all */
#if defined(__3DS__) || defined(__PSP__) || defined(CVS2_MISTER) || defined(__vita__) || defined(__XBOX360__)
#define SOUND_LIMIT 1
#else
#define SOUND_LIMIT 0
#endif

enum { ARCADE, DC, MODES };

static const struct {
    const char* name;
    const char* env;
    const char* folder;
    const char* needs;
} modes[MODES] = {
    { "arcade", "CVS2_ROM", "roms/cvs2",
      "the arcade's GD-ROM and its PIC (MAME's gdl-0007a.chd, or the US disc's gdl-0008.chd, and cvs2gd.zip or "
      "cvs2.zip), or the game's image decrypted (SNKGD_SL.BIN)" },
    { "dc", "CVS2_DC_DISC", "disc",
      "the Japanese Dreamcast disc (T-1249M): an image of it (.chd, .gdi, .cue or .iso), or its files (1ST_READ.BIN and "
      "the rest)" },
};

static const int built[MODES] = {
#ifdef CVS2_ARCADE
    1,
#else
    0,
#endif
#ifdef CVS2_DC
    1,
#else
    0,
#endif
};

#define CONFIG_KEYS 64
static struct {
    char key[32];
    char value[1024];
} config[CONFIG_KEYS];
static int config_n;
static char config_path[1100];
static char folder[MODES][1100];

/* path, or when it is relative, path in the executable's folder */
static const char* beside_exe(const char* path, char* buf, size_t size) {
    static char base[1024];
    if (path[0] == '/' || path[0] == '\\' || (path[0] != 0 && path[1] == ':')) {
        return path;
    }
#if defined(LOOSE_ONLY)
    /* a device's path (ux0:data/..., game:\...) is whole; anything else is in the data folder (the Vita's app0: is
       read-only) */
    (void)base;
    if (strchr(path, ':') != NULL) {
        return path;
    }
    snprintf(buf, size, "%s%s", DATA_DIR, path);
    return buf;
#elif defined(__3DS__) || defined(__PSP__) || defined(CVS2_MISTER)
    (void)base;
    /* each starts in its data folder, sdmc:/3ds/cvs2, ms0:/PSP/GAME/CVS2 or /media/fat/games/cvs2 */
    snprintf(buf, size, "%s", path);
    return buf;
#else
    if (base[0] == 0) {
        const char* appimage = getenv("APPIMAGE");
        const char* slash = appimage != NULL ? strrchr(appimage, '/') : NULL;
        if (slash != NULL) {
            /* an AppImage runs from a mount of its own: the folder that holds it */
            snprintf(base, sizeof base, "%.*s", (int)(slash + 1 - appimage), appimage);
        } else {
#ifdef CVS2_SDL3
            const char* b = SDL_GetBasePath();
#else
            char* b = SDL_GetBasePath();
#endif
            snprintf(base, sizeof base, "%s", b != NULL ? b : "");
#ifndef CVS2_SDL3
            SDL_free(b);
#endif
        }
    }
    snprintf(buf, size, "%s%s", base, path);
    return buf;
#endif
}

const char* host_save_path(const char* name) {
    static char buf[1100];
    return beside_exe(name, buf, sizeof buf);
}

static char* parse_line(char* line, char** value) {
    char* eq = strchr(line, '=');
    char *k, *v, *end;
    if (line[0] == '#' || eq == NULL) {
        return NULL;
    }
    *eq = 0;
    for (k = line; *k == ' ' || *k == '\t'; k++) {
    }
    for (end = eq; end > k && (end[-1] == ' ' || end[-1] == '\t'); end--) {
    }
    *end = 0;
    for (v = eq + 1; *v == ' ' || *v == '\t'; v++) {
    }
    for (end = v + strcspn(v, "\r\n"); end > v && (end[-1] == ' ' || end[-1] == '\t'); end--) {
    }
    *end = 0;
    *value = v;
    return k;
}

static void keep(const char* key, const char* value) {
    int i;
    for (i = 0; i < config_n && strcmp(config[i].key, key) != 0; i++) {
    }
    if (i == CONFIG_KEYS) {
        return;
    }
    if (i == config_n) {
        config_n++;
        snprintf(config[i].key, sizeof config[i].key, "%s", key);
    }
    snprintf(config[i].value, sizeof config[i].value, "%s", value);
}

static void read_config(void) {
    char line[1100];
    FILE* f;
    beside_exe(CONFIG, config_path, sizeof config_path);
    f = fopen(config_path, "r");
    while (f != NULL && fgets(line, sizeof line, f) != NULL) {
        char* v;
        char* k = parse_line(line, &v);
        if (k != NULL) {
            keep(k, v);
        }
    }
    if (f != NULL) {
        fclose(f);
    }
}

#ifdef _WIN32
/* for main_sdl.c's console = yes, before the data is looked for */
void config_read(void) {
    read_config();
}
#endif

const char* config_get(const char* key) {
    int i;
    for (i = 0; i < config_n; i++) {
        if (strcmp(config[i].key, key) == 0) {
            return config[i].value[0] != 0 ? config[i].value : NULL;
        }
    }
    return NULL;
}

/* the key's line is changed in place, or added */
void config_set(const char* key, const char* value) {
    char* text = NULL;
    size_t len = 0;
    char line[1100], copy[1100], tmp[1110];
    int done = 0;
    FILE* f;
    keep(key, value);
    f = fopen(config_path, "r");
    while (f != NULL && fgets(line, sizeof line, f) != NULL) {
        char* v;
        char* k;
        char* grown;
        size_t n;
        snprintf(copy, sizeof copy, "%s", line);
        k = parse_line(copy, &v);
        if (k != NULL && strcmp(k, key) == 0) {
            if (done) {
                continue;
            }
            snprintf(line, sizeof line, "%s = %s\n", key, value);
            done = 1;
        }
        n = strlen(line);
        grown = realloc(text, len + n + 2);
        if (grown == NULL) {
            break;
        }
        text = grown;
        memcpy(text + len, line, n + 1);
        len += n;
        if (text[len - 1] != '\n') {
            text[len++] = '\n';
            text[len] = 0;
        }
    }
    if (f != NULL) {
        fclose(f);
    }
    snprintf(tmp, sizeof tmp, "%s.new", config_path);
    f = fopen(tmp, "w");
    if (f != NULL) {
        int whole;
        if (len == 0) {
            whole = fputs("# where each mode's data is (arcade=, dc=), the mode to start in when both are found, and the settings\n", f) >= 0;
        } else {
            whole = fputs(text, f) >= 0;
        }
        if (!done) {
            whole = fprintf(f, "%s = %s\n", key, value) >= 0 && whole;
        }
        if (fclose(f) == 0 && whole) {
            remove(config_path);
            rename(tmp, config_path);
        } else {
            remove(tmp);    /* a full disk: the old settings kept */
        }
    }
    free(text);
}

/* the first file missing or of the wrong size, or NULL */
static const char* check(int mode, const char* dir) {
    if (!built[mode]) {
        return "(not built in)";
    }
#ifdef CVS2_ARCADE
    if (mode == ARCADE) {
        return naomi_rom_check(dir);
    }
#endif
#ifdef CVS2_DC
    if (mode == DC) {
#ifdef LOOSE_ONLY
        return dc_disc_missing(dir);    /* the files alone: an image is not read (loose files load fastest) */
#else
        return dc_disc_check(dir);
#endif
    }
#endif
    return "(not built in)";
}

static char told[4000];
static int why;

int pick_why(void) {
    return why;
}

static void front_tell(const char* title, const char* text) {
    fprintf(stderr, "%s\n%s\n", title, text);
    snprintf(told, sizeof told, "%s", text);
#ifdef __3DS__
    if (getenv("CVS2_FRAMES") == NULL) {   /* a test run shows no boxes */
        ctr_tell(title, text);
    }
#elif defined(__PSP__)
    psp_tell(title, text);
#endif
}

const char* pick_message(void) {
    return told;
}

/* -1 to quit */
static int ask(const char* const path[MODES]) {
    char text[3000];
    snprintf(text, sizeof text,
             "Both are here: the arcade's GD-ROM in %s and the Dreamcast's disc in %s.\n\n"
             "Which do you want to play? " CONFIG " keeps the choice (mode=); --arcade or --dc picks one for a run.",
             path[ARCADE], path[DC]);
    if (getenv("CVS2_FRAMES") != NULL) {
        fprintf(stderr, "%s\n", text);
        return -1;
    }
#if defined(__3DS__)
    return ctr_ask(text);
#elif defined(__PSP__)
    return psp_ask(text);
#elif defined(CVS2_MISTER)
    return DC;      /* no menu yet: mode = arcade in cvs2.cfg for the other */
#else
    return sdl_ask(text);  /* 0 ARCADE, 1 DC, -1 */
#endif
}

static int mode = -1;
static const char* path[MODES];
static const char* arg_version;     /* --version: the arcade disc, over cvs2.cfg's */
static int found[MODES];

int pick_game(int argc, char** argv) {
    const char* missing[MODES];
    const char* arg = NULL;
    int flag = -1, i;
    mode = -1;
    told[0] = 0;
    why = PICK_QUIT;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--arcade") == 0) {
            flag = ARCADE;
        } else if (strcmp(argv[i], "--dc") == 0) {
            flag = DC;
        } else if (strcmp(argv[i], "--version") == 0 && i + 1 < argc) {
            arg_version = argv[++i];
        } else {
            arg = argv[i];
        }
    }
    read_config();
    for (i = 0; i < MODES; i++) {
        path[i] = getenv(modes[i].env) != NULL ? getenv(modes[i].env)
                  : beside_exe(config_get(modes[i].name) != NULL ? config_get(modes[i].name) : modes[i].folder, folder[i],
                                               sizeof folder[i]);
        if (arg != NULL && (flag == i || flag < 0)) {
            path[i] = arg;
        }
        missing[i] = check(i, path[i]);
        found[i] = missing[i] == NULL;
    }
    if (flag >= 0 && !built[flag]) {
        front_tell("Capcom vs. SNK 2", "This build has no such mode.");
        return 0;
    }
    /* main RAM too small for the arcade's program: the Dreamcast's */
    if (host_ram_size < SH4_RAM_SIZE && built[ARCADE] && flag != DC) {
        if (flag == ARCADE || missing[DC] != NULL) {
            front_tell("Capcom vs. SNK 2", "Arcade mode needs more memory than this build has: play the Dreamcast "
                                           "version.");
            return 0;
        }
        flag = DC;
    }
    if (flag >= 0) {
        mode = flag;
    } else if (missing[ARCADE] == NULL && missing[DC] == NULL && getenv("CVS2_FRAMES") != NULL) {
        mode = ARCADE;
    } else if (missing[ARCADE] == NULL && missing[DC] == NULL) {
        for (i = 0; i < MODES; i++) {
            if (config_get("mode") != NULL && strcmp(config_get("mode"), modes[i].name) == 0) {
                mode = i;
            }
        }
        if (mode < 0) {
            mode = ask(path);
            if (mode < 0) {
                return 0;
            }
            config_set("mode", modes[mode].name);
        }
    } else {
        mode = missing[ARCADE] == NULL ? ARCADE : missing[DC] == NULL ? DC : -1;
    }
    if (mode < 0 || missing[mode] != NULL) {
        char text[4000];
        why = mode < 0 ? PICK_NO_DATA : mode == ARCADE ? PICK_NO_ARCADE : PICK_NO_DC;
#ifdef LOOSE_ONLY
        if (built[DC]) {
            /* the disc's files loose in the folder, as cvs2-extract (port/tools/extract) writes them from an image */
            const char* image = dc_image_find(path[DC]);
            snprintf(text, sizeof text,
                     "The game's files were not found.\n\n"
                     "Capcom vs. SNK 2 needs the files of the Japanese Dreamcast disc (T-1249M), loose, in %s "
                     "(%s/1ST_READ.BIN and the rest).\n\n"
                     "On a PC, run cvs2-extract.exe and give it your disc's BIN/CUE (or GDI): it writes a cvs2 folder. "
                     LOOSE_COPY "\n\n"
                     "Disc images (CUE, BIN, GDI, ISO, CHD) are not read directly: loose files keep the loads fast.%s%s%s"
                     "\n\n(%s is missing, or the wrong size.)",
                     path[DC], path[DC], image != NULL ? "\n\nAn image is in the folder (" : "",
                     image != NULL ? image : "", image != NULL ? "): extract its files with cvs2-extract." : "",
                     missing[DC] != NULL ? missing[DC] : "1ST_READ.BIN");
            front_tell("Capcom vs. SNK 2", text);
            return 0;
        }
#endif
        int n = snprintf(text, sizeof text, "%s", mode < 0 ? "No game data was found.\n" : "");
        for (i = 0; i < MODES; i++) {
            if (built[i] && (mode < 0 || mode == i) && n < (int)sizeof text) {
                n += snprintf(text + n, sizeof text - n,
                              "\n%s mode needs %s, in %s (or set %s= in " CONFIG ", or %s). %s is missing there, "
                              "or the wrong size.\n",
                              i == ARCADE ? "Arcade" : "Dreamcast", modes[i].needs, path[i], modes[i].name,
                              modes[i].env, missing[i]);
            }
        }
        front_tell("Capcom vs. SNK 2", text);
        return 0;
    }
    host_log("%s mode, from %s", modes[mode].name, path[mode]);
    return 1;
}

#ifdef CVS2_DC
#ifdef CVS2_MISTER
static const char* unpacking;

static void unpack_progress(uint32_t done, uint32_t total) {
    static uint32_t shown = ~0u;
    uint32_t pct = total > 0 ? (uint32_t)((uint64_t)done * 100 / total) : 0;
    if (pct / 10 != shown) {
        shown = pct / 10;
        host_log("unpacking the disc's files: %u%%", (unsigned)pct);
    }
    mister_unpacking(unpacking, done, total);
}
#elif !defined(__3DS__) && !defined(__PSP__) && !defined(__XBOX360__)
/* the window's title says how far it is, and the window keeps answering */
static void unpack_progress(uint32_t done, uint32_t total) {
    static uint32_t shown = ~0u;
    uint32_t pct = total > 0 ? (uint32_t)((uint64_t)done * 100 / total) : 0;
    SDL_Window* w = SDL_GetKeyboardFocus();
    char title[100];
    SDL_PumpEvents();
    if (pct != shown && w != NULL) {
        shown = pct;
        snprintf(title, sizeof title, "Capcom vs. SNK 2: unpacking the disc's files, %u%%", (unsigned)pct);
        SDL_SetWindowTitle(w, title);
    }
}
#endif

#if defined(__PSP__) || defined(__3DS__)
#ifdef __3DS__
#define CARD "SD card"
#define unpack_screen ctr_unpack_screen
#define unpack_progress ctr_unpack_progress
#define card_free_mb ctr_card_free_mb
#define card_pause ctr_pause
#define CARD_ON_IMAGE 1
#else
#define CARD_ON_IMAGE 0
#define CARD "memory stick"
#define unpack_screen psp_unpack_screen
#define unpack_progress psp_unpack_progress
#define card_free_mb psp_card_free_mb
#define card_pause psp_pause
#endif

/* the disc's files packed into one file when the card has the room for it, but with CVS2_DISC_PACK=0, in a test run
   (CVS2_FRAMES) without CVS2_DISC_PACK=1, or once a pack has failed there (PACK_NO, deleted to try again). Without
   the room it is said for a few seconds, and tried again at the next start; from an image (from_image) it is left
   to the caller, as there are no files to read meanwhile */
#define PACK_MB 230
#define PACK_NO "CVS2DISC.NO"
static int pack_room_mb = -1;       /* the card's free MB where the pack had no room, else -1 */
static int pack_on(const char* dir, int from_image) {
    const char* e = getenv("CVS2_DISC_PACK");
    char no[1100];
    FILE* f;
    int free_mb;
    snprintf(no, sizeof no, "%s/%s", dir, PACK_NO);
    if (e != NULL ? atoi(e) == 0 : getenv("CVS2_FRAMES") != NULL) {
        return 0;
    }
    if ((f = fopen(no, "rb")) != NULL) {
        fclose(f);
        host_log("disc: no pack made: one failed before (%s)", no);
        return 0;
    }
    dc_pack_clear(dir);     /* its room is the new pack's */
    if ((free_mb = card_free_mb()) >= 0 && free_mb < PACK_MB) {
        static char text[600];
        host_log("disc: no pack made: %d MB free on the " CARD ", %d MB wanted", free_mb, PACK_MB);
        pack_room_mb = free_mb;
        if (getenv("CVS2_FRAMES") == NULL && !from_image) {
            snprintf(text, sizeof text,
                     "Capcom vs. SNK 2\n\nNO ROOM FOR THE DISC PACK\n\nThe disc's files are packed into one\nfile, "
                     "%s, so the game can\nopen them quickly. That needs %d MB\nfree on the " CARD ", and it "
                     "has %d MB.\n\nThis start reads the files as they\nare. The pack is made at a later start\nonce "
                     "there is room.\n",
                     dc_pack_name, PACK_MB, free_mb);
            unpack_screen(text);
            card_pause(6000);
            unpack_screen(NULL);
        }
        return 0;
    }
    return 1;
}

/* a pack that failed, and why, in PACK_NO; not one that failed writing, as the card may only have been full */
static void pack_failed(const char* dir, const char* why) {
    char no[1100];
    FILE* f;
    if (dc_pack_full) {
        host_log("disc: the pack is tried again at the next start");
        return;
    }
    snprintf(no, sizeof no, "%s/%s", dir, PACK_NO);
    if ((f = fopen(no, "w")) != NULL) {
        fprintf(f, "The disc's pack could not be made: %s\nDelete this file to try again.\n", why);
        fclose(f);
    }
}

/* the folder's files packed once into one file, which is opened once: the PSP's memory stick takes about 23 ms to
   open each of them, an Old 3DS's SD card 50-130 ms. The folder's files are kept, and read as before if the pack
   can't be made; once it is made, the player is told they can be deleted */
static void pack_disc(const char* dir) {
    static char text[1500];
    const char* err;
#ifdef __3DS__
    snprintf(text, sizeof text,
             "Capcom vs. SNK 2\n\nONE-TIME DISC PACK\n\nThe disc's files in\n%.36s\nare copied into one file there,\n"
             "%s (220 MB), so the game\ncan open them quickly, and checked.\n\nIt takes a few minutes, and happens\n"
             "only once. Please don't turn off the\n3DS or take out the SD card.\n",
             dir, dc_pack_name);
#else
    snprintf(text, sizeof text,
             "ONE-TIME DISC PACK\n\nThe disc's files in %.50s are copied\ninto one file there, %s (220 MB),\n"
             "so the game can open them quickly, and checked.\n\nIt takes a few minutes and happens only once. Please\n"
             "don't turn off the PSP or take out the Memory Stick.\n",
             dir, dc_pack_name);
#endif
    unpack_screen(text);
    err = dc_image_pack(dir, unpack_progress);
    unpack_screen(NULL);
    if (err != NULL || !dc_gd_mount(dir)) {
        err = err != NULL ? err : "it could not be read";
        host_log("disc: no pack made (%s): the folder's files read as they are", err);
        pack_failed(dir, err);
        return;
    }
    host_log("disc: the files in %s but %s may now be deleted", dir, dc_pack_name);
    if (getenv("CVS2_FRAMES") == NULL) {
        snprintf(text, sizeof text,
                 "The disc's files are now in one file,\n%s/%s.\n\nThe game reads only that file now. To\nfree "
                 "210 MB, delete everything else\nin %s (all but %s).",
                 dir, dc_pack_name, dir, dc_pack_name);
#ifdef __3DS__
        ctr_tell("Capcom vs. SNK 2", text);
#else
        psp_tell("Capcom vs. SNK 2", text);
#endif
    }
}
#endif

#if defined(__3DS__) || defined(__PSP__)
/* no room for the pack, nor so for the image's files unpacked: said, and the start ends */
static int no_room(const char* dir, int free_mb) {
    static char text[600];
#ifdef __3DS__
    snprintf(text, sizeof text,
             "NO ROOM FOR THE DISC'S FILES\n\nThe disc's image is unpacked once\ninto one file, %.22s/%s,\n"
             "which needs about %d MB free on the\nSD card. It has %d MB.\n\nPlease free some space and start\nagain.",
             dir, dc_pack_name, PACK_MB, free_mb);
#else
    snprintf(text, sizeof text,
             "NO ROOM FOR THE DISC'S FILES\n\nThe disc's image is unpacked once into one file,\n%.40s/%s, which needs "
             "about %d MB free\non the memory stick, and it has %d MB.\n\nPlease free some space and start again.",
             dir, dc_pack_name, PACK_MB, free_mb);
#endif
    host_log("disc: no room for the image's files either (%d MB free, about %d MB wanted): the start ends", free_mb,
             PACK_MB);
    why = PICK_NO_ROOM;
#ifdef __3DS__
    ctr_rom_error = text;
#else
    psp_tell("Capcom vs. SNK 2", text);
#endif
    return 0;
}
#endif

/* the disc's files from the image in dir, once; 0 when they could not be had */
#ifdef LOOSE_ONLY
__attribute__((unused))     /* the files are read loose only */
#endif
static int unpack_disc(const char* dir) {
    const char* image = dc_image_find(dir);
    const char* err;
    const char* missing;
    static char text[1500];
#ifdef __3DS__
    if (pack_on(dir, 1)) {
        /* into one file, which the 3DS opens once (dc_image.c) */
        snprintf(text, sizeof text,
                 "Capcom vs. SNK 2\n\nONE-TIME DISC UNPACK\n\nThe disc's files are unpacked from\n%.36s\ninto %.22s/%s\n"
                 "(220 MB), so the game can read them\nquickly.\n\nIt takes a few minutes, and happens\n"
                 "only once. Please don't turn off the\n3DS or take out the SD card.\n",
                 image != NULL ? image : "", dir, dc_pack_name);
        ctr_unpack_screen(text);
        err = dc_image_pack(dir, ctr_unpack_progress);
        ctr_unpack_screen(NULL);
        if (err == NULL && dc_gd_mount(dir)) {
            return 1;
        }
        err = err != NULL ? err : "it could not be read";
        host_log("disc: no pack made (%s): its files unpacked instead", err);
        pack_failed(dir, err);
    } else if (pack_room_mb >= 0) {
        return no_room(dir, pack_room_mb);
    }
    snprintf(text, sizeof text,
             "Capcom vs. SNK 2\n\nONE-TIME DISC UNPACK\n\nThe disc's files are unpacked from\n%.36s\ninto %.30s\n"
             "(220 MB), so the game can read them\nquickly.\n\nThis happens only once. Please don't\nturn off the 3DS "
             "or take out the\nSD card.\n",
             image != NULL ? image : "", dir);
    ctr_unpack_screen(text);
    err = dc_image_unpack(dir, ctr_unpack_progress);
    ctr_unpack_screen(NULL);
#elif defined(__PSP__)
    if (pack_on(dir, 1)) {
        /* into one file, which the PSP opens once (dc_image.c) */
        snprintf(text, sizeof text,
                 "ONE-TIME DISC UNPACK\n\nThe disc's files are unpacked from %.40s\ninto %.50s/%s (220 MB),\n"
                 "so the game can read them quickly.\n\nIt takes a few minutes and happens only once. Please\n"
                 "don't turn off the PSP or take out the Memory Stick.\n",
                 image != NULL ? image : "", dir, dc_pack_name);
        psp_unpack_screen(text);
        err = dc_image_pack(dir, psp_unpack_progress);
        psp_unpack_screen(NULL);
        if (err == NULL && dc_gd_mount(dir)) {
            return 1;
        }
        err = err != NULL ? err : "it could not be read";
        host_log("disc: no pack made (%s): its files unpacked instead", err);
        pack_failed(dir, err);
    } else if (pack_room_mb >= 0) {
        return no_room(dir, pack_room_mb);
    }
    snprintf(text, sizeof text,
             "ONE-TIME DISC UNPACK\n\nThe disc's files are unpacked from %.40s\ninto %.50s (220 MB),\n"
             "so the game can read them quickly.\n\nThis happens only once. Please don't turn off the PSP\n"
             "or take out the Memory Stick.\n",
             image != NULL ? image : "", dir);
    psp_unpack_screen(text);
    err = dc_image_unpack(dir, psp_unpack_progress);
    psp_unpack_screen(NULL);
#elif defined(CVS2_MISTER)
    unpacking = image != NULL ? image : "";
    err = dc_image_unpack(dir, unpack_progress);
#elif defined(__XBOX360__)
    (void)image;
    err = "an image is not read on the Xbox 360";
#else
    (void)image;
    err = dc_image_unpack(dir, unpack_progress);
    if (SDL_GetKeyboardFocus() != NULL) {
        SDL_SetWindowTitle(SDL_GetKeyboardFocus(), "Capcom vs. SNK 2");
    }
#endif
    missing = err == NULL ? dc_disc_missing(dir) : NULL;
    if (err == NULL && missing == NULL) {
        return 1;
    }
    if (err != NULL) {
        snprintf(text, sizeof text, "The disc image in %s could not be unpacked: %s.", dir, err);
    } else {
        snprintf(text, sizeof text,
                 "The disc image in %s is not the Japanese Dreamcast disc: %s is missing from it, or the wrong size.", dir,
                 missing);
    }
    host_log("%s", text);
    why = PICK_BAD_DISC;
#if defined(__3DS__)
    ctr_rom_error = text;
#elif defined(__PSP__)
    psp_tell("Capcom vs. SNK 2", text);
#elif !defined(CVS2_MISTER)
    sdl_stop(text);     /* in the window */
#endif
    return 0;
}
#endif

#if defined(CVS2_DC) && defined(__vita__)
/* Derek Pascarella's English translation patch, release 1.2 (port/dc/dc_eng.c): its .dcp in the disc folder or in
   ux0:data/cvs2 is applied once to the disc's files, into CVS2ENG.PAK beside them, and the game plays in English.
   env.txt's CVS2_LANG, else cvs2.cfg's language: ja plays in Japanese; en, or nothing set, in English when the patch
   is there */
static const char* eng_doing;

static void eng_progress(uint32_t done, uint32_t total) {
    vita_progress(eng_doing, done, total);
}

static void english(const char* dir) {
    const char* env = getenv("CVS2_LANG");
    const char* lang = env != NULL ? env : config_get("language");
    const char* err;
    static char text[1200];
    host_english = 0;
    dc_eng_unmount();
    if (lang != NULL && strcmp(lang, "en") != 0) {
        host_log("english: language = %s: Japanese", lang);
        return;
    }
    if (!dc_eng_ready(dir)) {
        const char* dcp = dc_eng_find(dir);
        if (dcp == NULL) {
            host_log("english: no English patch 1.2 (.dcp) in %s or %s: Japanese", dir, DATA_DIR);
            return;
        }
        host_log("english: %s found: installing it", dcp);
        snprintf(text, sizeof text,
                 "INSTALLING THE ENGLISH PATCH\n\nDerek Pascarella's English translation (1.2) is applied to the "
                 "disc's files, once, into %s (about 5 MB). The disc's own files are not changed.",
                 dc_eng_pack_name);
        eng_doing = text;
        vita_progress(eng_doing, 0, 1);
        if ((err = dc_eng_install(dir, dcp, eng_progress)) != NULL) {
            snprintf(text, sizeof text,
                     "The English patch could not be installed: %s.\n\nThe game plays in Japanese. It needs the .dcp of "
                     "release 1.2 and the files of the Japanese disc (T-1249M) as cvs2-extract writes them. Remove the .dcp to "
                     "stop this message.",
                     err);
            vita_tell(text);
            return;
        }
    }
    if ((err = dc_eng_start(dir)) != NULL) {
        host_log("english: %s; Japanese", err);
        return;
    }
    host_log("english: Derek Pascarella's English patch 1.2, from %s", dc_eng_pack_name);
}

static int english_done;

/* once, for the Dreamcast, before the drawing's thread starts (main_vita.c) */
void start_english(void) {
    if (mode == DC && path[DC] != NULL && !english_done) {
        english_done = 1;
        english(path[DC]);
    }
}
#endif

#if defined(CVS2_ARCADE) && defined(CVS2_MISTER)
/* The CHD decrypted once into SNKGD_SL.BIN, so the game's reads are a file's, with no decompression or DES: beside
   the CHD, else on the SD card in the game's own folder (the CHD's drive read-only or full), with a bar on the OSD. CVS2_ARC_CHD=1 reads the CHD in place instead, even with the
   image beside it. */
#define SD_IMAGE_DIR "roms/cvs2"
static char arc_image[1100], sd_image[sizeof SD_IMAGE_DIR "/" + sizeof arc_image];

static int is_file(const char* name) {
    struct stat st;
    return stat(name, &st) == 0 && S_ISREG(st.st_mode);
}

static void image_progress(uint32_t done, uint32_t total) {
    mister_unpacking("SNKGD_SL.BIN", done * 64, total * 64);     /* 64 KB blocks */
}

/* the image read into the kernel's cache on a thread of its own while the game starts, so a load later reads memory,
   not the card (the stage's load in a fight: 458 ms from a cold cache, 54 ms from a warm one, at 1000 MHz; the
   152 MB take about 7 s) */
static void* warm_thread(void* name) {
    static char buf[256 << 10];
    struct timespec t0, t1;
    long long got = 0;
    ssize_t n;
    int fd = open(name, O_RDONLY);
    if (fd < 0) {
        return NULL;
    }
    nice(19);
    sleep(2);       /* after the boot's own reads */
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        got += n;
    }
    close(fd);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    host_log("%s read ahead: %lld MB in %ld ms", (const char*)name, got >> 20,
             (long)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000));
    return NULL;
}

static const char* warm(const char* name) {
    pthread_t t;
    if (pthread_create(&t, NULL, warm_thread, (void*)name) == 0) {
        pthread_detach(t);
    }
    return name;
}

/* 0 when the image could be made nowhere */
static int unpack_arcade(void) {
    const char* name;
    if (getenv("CVS2_ARC_CHD") != NULL && atoi(getenv("CVS2_ARC_CHD")) != 0) {
        snprintf(arc_image, sizeof arc_image, "%s/%s", path[ARCADE],
                 host_arcade.version == NAOMI_0008 ? "gdl-0008.chd" : "gdl-0007a.chd");
        if (is_file(arc_image)) {
            path[ARCADE] = arc_image;
        }
        return 1;
    }
    /* no data (naomi_init says so), or the image is what was found */
    if (!naomi_rom_image_path(path[ARCADE], arc_image, sizeof arc_image)) {
        return 1;
    }
    if (is_file(arc_image)) {
        warm(arc_image);
        return 1;
    }
    /* else on the SD card, by the disc's name */
    name = strrchr(arc_image, '/') != NULL ? strrchr(arc_image, '/') + 1 : arc_image;
    snprintf(sd_image, sizeof sd_image, "%s/%s", SD_IMAGE_DIR, name);
    if (!is_file(sd_image)) {
        host_log("unpacking the CHD into %s", arc_image);
        if (naomi_rom_make_image(path[ARCADE], arc_image, image_progress)) {
            path[ARCADE] = warm(arc_image);
            return 1;
        }
        host_log("unpacking the CHD into %s", sd_image);
        mkdir("roms", 0755);
        mkdir(SD_IMAGE_DIR, 0755);
        if (!naomi_rom_make_image(path[ARCADE], sd_image, image_progress)) {
            why = PICK_NO_ROOM;
            return 0;
        }
    }
    host_log("the image from %s", sd_image);
    path[ARCADE] = warm(sd_image);
    return 1;
}
#endif

const char* game_title(void) {
    return mode == DC ? "Capcom vs. SNK 2 (Dreamcast)" : "Capcom vs. SNK 2 (Arcade)";
}

int start_game(void) {
    const char* unlock = getenv("CVS2_UNLOCK");
    int limit = SOUND_LIMIT;
    /* again at each start: a switch clears it */
    if (unlock != NULL) {
        host_unlock = atoi(unlock) != 0;
    } else {
        unlock = getenv("CVS2_FRAMES") == NULL ? config_get("unlock") : NULL;
        host_unlock = unlock != NULL && strcmp(unlock, "all") == 0;
    }
    if (getenv("CVS2_FREEPLAY") != NULL) {
        host_freeplay = atoi(getenv("CVS2_FREEPLAY")) != 0;
    } else {
        host_freeplay = getenv("CVS2_FRAMES") == NULL && config_get("freeplay") != NULL &&
                        strcmp(config_get("freeplay"), "on") == 0;
    }
    /* the limiter: CVS2_SNDLIMIT, or cvs2.cfg's sound_limit = on or off (not in a test run), or the host's default */
    if (getenv("CVS2_SNDLIMIT") != NULL) {
        limit = atoi(getenv("CVS2_SNDLIMIT")) != 0;
    } else if (getenv("CVS2_FRAMES") == NULL && config_get("sound_limit") != NULL) {
        limit = strcmp(config_get("sound_limit"), "on") == 0;
    }
    aica_set_limit(limit);
    host_log("sound: %s",
             limit ? "the mix limited, not clipped (sound_limit = on)" : "the board's mix, clipped (sound_limit = off)");
#ifdef CVS2_ARCADE
    if (mode == ARCADE) {
        /* the disc: CVS2_ARC_VERSION, --version or cvs2.cfg's version (auto, 0007a, 0008) */
        const char* v = getenv("CVS2_ARC_VERSION") != NULL ? getenv("CVS2_ARC_VERSION")
                        : arg_version != NULL              ? arg_version
                                                           : config_get("version");
        host_arcade.version = naomi_version_parse(v);
        if (host_arcade.version < 0) {
            host_log("version: %s is none of auto, 0007a and 0008; auto", v);
            host_arcade.version = NAOMI_AUTO;
        }
#ifdef CVS2_MISTER
        if (!unpack_arcade()) {
            return 0;
        }
#endif
#ifdef CVS2_US
        host_arcade.us = &us_program;
#endif
        host_keep_program(&arc_program);
        return naomi_init(&arc_program, path[mode]);
    }
#endif
#ifdef CVS2_DC
    if (mode == DC) {
        HOST_CRUMB("checking the disc's files");
        /* CVS2_UNPACK_AGAIN=1 (tests): the image unpacked even over its files */
        int again = getenv("CVS2_UNPACK_AGAIN") != NULL && atoi(getenv("CVS2_UNPACK_AGAIN")) != 0 &&
                    dc_image_find(path[mode]) != NULL;
#ifdef LOOSE_ONLY
        (void)again;
        if (dc_disc_missing(path[mode]) != NULL) {     /* loose files only (pick_game said so) */
            return 0;
        }
#else
        if (!dc_gd_mount(path[mode]) && (again || dc_disc_missing(path[mode]) != NULL) && !unpack_disc(path[mode])) {
            return 0;
        }
#endif
#if defined(__PSP__) || defined(__3DS__)
        /* the folder's files packed, from them or from an image beside them (which the PSP reads in place) */
        if (!dc_image_mounted() && (CARD_ON_IMAGE || dc_image_find(path[mode]) == NULL) && pack_on(path[mode], 0)) {
            pack_disc(path[mode]);
        }
#endif
#ifdef __vita__
        start_english();    /* done already, as main_vita.c asks first */
#endif
        HOST_CRUMB("host_keep_program");
        host_keep_program(&dc_program);
        HOST_CRUMB("dc_init");
        return dc_init(&dc_program, path[mode]);
    }
#endif
    return 0;
}

int switch_game(void) {
    int other = mode == ARCADE ? DC : ARCADE;
    if (!found[other]) {
        host_log("no %s data in %s to switch to", modes[other].name, path[other]);
        return 1;
    }
    host_restart();
    mode = other;
    host_log("%s mode, from %s", modes[mode].name, path[mode]);
    return start_game();
}

/* where the running version's data is */
const char* game_path(void) {
    return mode >= 0 ? path[mode] : "";
}

/* the arcade discs found */
int game_discs(void) {
#ifdef CVS2_ARCADE
    return found[ARCADE] ? naomi_rom_discs(path[ARCADE]) : 0;
#else
    return 0;
#endif
}
