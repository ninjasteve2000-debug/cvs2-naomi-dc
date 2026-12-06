/*
 * dc_image.c  The disc's files, unpacked once from an image of the disc into the disc's folder: a CHD, a .gdi
 * with its tracks, a .cue with its .bins (Redump's), or an .iso of track 3; or packed into one file there, read in
 * place as the image is
 *
 * The files are those of track 3, the GD-ROM's high-density area, which starts at sector 45000 and holds an
 * ISO 9660 file system whose sectors count from the disc's start.
 */

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <strings.h>
#endif
#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#define make_dir(p) mkdir((p), 0777)
#endif

#include "../ext/libchdr/include/libchdr/chd.h"
#include "../ext/libchdr/include/libchdr/cdrom.h"

#include "naomi_host.h"

#define HD_FIRST 45000          /* track 3's first sector */
#define SECTOR 2048
#define CHUNK 128               /* sectors a read */
#define KEPT 8                  /* a CHD's hunks kept */
#define CHD_BUF (32 << 10)      /* the CHD file's buffer: its hunks are read a few KB at a time */

typedef struct {
    FILE* f;
    long long at;               /* the file offset of the track's first sector */
    chd_file* chd;
    FILE* chd_f;
    uint32_t frame0;            /* the CHD frame of the track's first sector */
    uint32_t per_hunk;          /* frames a hunk */
    uint32_t hunk_bytes;
    uint8_t* hunks;             /* KEPT hunks, the least recently used read over */
    uint32_t hunk_no[KEPT];     /* each one's number, or ~0 */
    uint32_t hunk_used[KEPT], uses;
    int size;                   /* bytes a sector in the image */
    int data;                   /* where in a sector its 2048 bytes start */
    uint8_t* raw;               /* CHUNK sectors of the image */
} TRACK;

static char why[300];

static const char* fail(const char* fmt, const char* what) {
    snprintf(why, sizeof why, fmt, what);
    host_log("disc image: %s", why);
    return why;
}

static int ends_with(const char* name, const char* end) {
    size_t n = strlen(name), e = strlen(end);
    size_t i;
    if (n < e) {
        return 0;
    }
    for (i = 0; i < e; i++) {
        if (tolower((unsigned char)name[n - e + i]) != end[i]) {
            return 0;
        }
    }
    return 1;
}

static int seek(FILE* f, long long at) {
#ifdef _WIN32
    return _fseeki64(f, at, SEEK_SET);
#elif defined(__vita__)
    return fseek(f, (long)at, SEEK_SET);   /* the disc folder's files are vita_io.c's, which wraps fseek alone */
#else
    return fseeko(f, (off_t)at, SEEK_SET);
#endif
}

/* hunk h of the CHD, kept or read; NULL when it can't be */
static const uint8_t* chd_hunk(TRACK* t, uint32_t h) {
    int i, at = 0;
    for (i = 0; i < KEPT; i++) {
        if (t->hunk_no[i] == h) {
            t->hunk_used[i] = ++t->uses;
            return t->hunks + (size_t)i * t->hunk_bytes;
        }
        if (t->hunk_used[i] < t->hunk_used[at]) {
            at = i;
        }
    }
    t->hunk_no[at] = ~0u;
    if (chd_read(t->chd, h, t->hunks + (size_t)at * t->hunk_bytes) != CHDERR_NONE) {
        return NULL;
    }
    t->hunk_no[at] = h;
    t->hunk_used[at] = ++t->uses;
    return t->hunks + (size_t)at * t->hunk_bytes;
}

/* n sectors of track 3 from sector lba on, their 2048 bytes each */
static int read_sectors(TRACK* t, uint32_t lba, uint32_t n, uint8_t* out) {
    uint32_t i;
    if (lba < HD_FIRST) {
        return 0;
    }
    if (t->chd != NULL) {
        for (i = 0; i < n; i++) {
            uint32_t frame = t->frame0 + lba - HD_FIRST + i;
            const uint8_t* hunk = chd_hunk(t, frame / t->per_hunk);
            if (hunk == NULL) {
                return 0;
            }
            memcpy(out + i * SECTOR, hunk + (frame % t->per_hunk) * CD_FRAME_SIZE + t->data, SECTOR);
        }
        return 1;
    }
    if (t->size == SECTOR) {
        return seek(t->f, t->at + (long long)(lba - HD_FIRST) * SECTOR) == 0 && fread(out, SECTOR, n, t->f) == n;
    }
    while (n > 0) {
        uint32_t k = n < CHUNK ? n : CHUNK;
        if (seek(t->f, t->at + (long long)(lba - HD_FIRST) * t->size) != 0 || fread(t->raw, t->size, k, t->f) != k) {
            return 0;
        }
        for (i = 0; i < k; i++) {
            memcpy(out + i * SECTOR, t->raw + i * t->size + t->data, SECTOR);
        }
        out += k * SECTOR;
        lba += k;
        n -= k;
    }
    return 1;
}

static int has_volume(TRACK* t) {
    uint8_t s[SECTOR];
    return read_sectors(t, HD_FIRST + 16, 1, s) && s[0] == 1 && memcmp(s + 1, "CD001", 5) == 0;
}

/* the track's start in the file at, or 150 sectors (a pregap) on */
static int file_track(TRACK* t, const char* path, long long at, int size) {
    static const int gaps[] = { 0, 150, -150 };
    size_t i;
    t->f = fopen(path, "rb");
    t->size = size;
    t->data = size == 2352 ? 16 : 0;
    if (t->f == NULL || (size != SECTOR && size != 2352)) {
        return 0;
    }
    for (i = 0; i < sizeof gaps / sizeof gaps[0]; i++) {
        t->at = at + (long long)gaps[i] * size;
        if (t->at >= 0 && has_volume(t)) {
            return 1;
        }
    }
    return 0;
}

/* the next field of a line of a .gdi or .cue: a word, or a quoted name */
static const char* field(const char** p, char* out, size_t size) {
    const char* s = *p;
    size_t n = 0;
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    if (*s == 0 || *s == '\r' || *s == '\n') {
        return NULL;
    }
    if (*s == '"') {
        for (s++; *s != 0 && *s != '"'; s++) {
            if (n + 1 < size) {
                out[n++] = *s;
            }
        }
        if (*s == '"') {
            s++;
        }
    } else {
        for (; *s != 0 && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n'; s++) {
            if (n + 1 < size) {
                out[n++] = *s;
            }
        }
    }
    out[n] = 0;
    *p = s;
    return out;
}

/* track 3 as a .gdi names it: "3 45000 4 2352 track03.bin 0" */
static int gdi_track(TRACK* t, const char* dir, const char* sheet) {
    char line[1200], f[5][1100], path[2400];
    FILE* s;
    int ok = 0;
    snprintf(path, sizeof path, "%s/%s", dir, sheet);
    if ((s = fopen(path, "r")) == NULL) {
        return 0;
    }
    while (!ok && fgets(line, sizeof line, s) != NULL) {
        const char* p = line;
        int i;
        for (i = 0; i < 5 && field(&p, f[i], sizeof f[i]) != NULL; i++) {
        }
        if (i == 5 && atol(f[1]) == HD_FIRST) {
            snprintf(path, sizeof path, "%s/%s", dir, f[4]);
            ok = file_track(t, path, 0, atoi(f[3]));
        }
    }
    fclose(s);
    return ok;
}

/* track 3 as a .cue names it: its FILE, and INDEX 01's place in it */
static int cue_track(TRACK* t, const char* dir, const char* sheet) {
    char line[1200], word[1100], file[1100] = "", path[2400];
    FILE* s;
    int track = 0, size = 2352, ok = 0;
    snprintf(path, sizeof path, "%s/%s", dir, sheet);
    if ((s = fopen(path, "r")) == NULL) {
        return 0;
    }
    while (!ok && fgets(line, sizeof line, s) != NULL) {
        const char* p = line;
        if (field(&p, word, sizeof word) == NULL) {
            continue;
        }
        if (strcmp(word, "FILE") == 0 && field(&p, word, sizeof word) != NULL) {
            snprintf(file, sizeof file, "%s", word);
        } else if (strcmp(word, "TRACK") == 0 && field(&p, word, sizeof word) != NULL) {
            track = atoi(word);
            if (field(&p, word, sizeof word) != NULL) {
                size = strstr(word, "2048") != NULL ? SECTOR : 2352;
            }
        } else if (strcmp(word, "INDEX") == 0 && track == 3 && field(&p, word, sizeof word) != NULL &&
                   atoi(word) == 1 && field(&p, word, sizeof word) != NULL) {
            int m = 0, sec = 0, fr = 0;
            sscanf(word, "%d:%d:%d", &m, &sec, &fr);
            snprintf(path, sizeof path, "%s/%s", dir, file);
            ok = file_track(t, path, (long long)((m * 60 + sec) * 75 + fr) * size, size);
        }
    }
    fclose(s);
    return ok;
}

/* track 3 of a CHD: its frames follow the earlier tracks' */
static int chd_track(TRACK* t, const char* path, const char** err) {
    char meta[512], type[64], sub[64], pgtype[64], pgsub[64];
    const chd_header* h;
    uint32_t phys = 0, i;
    if ((t->chd_f = fopen(path, "rb")) != NULL) {
        setvbuf(t->chd_f, NULL, _IOFBF, CHD_BUF);
    }
    if (t->chd_f == NULL || chd_open_file(t->chd_f, CHD_OPEN_READ, NULL, &t->chd) != CHDERR_NONE) {
        *err = "the CHD could not be opened";
        return 0;
    }
    h = chd_get_header(t->chd);
    t->per_hunk = h->hunkbytes / CD_FRAME_SIZE;
    t->hunk_bytes = h->hunkbytes;
    memset(t->hunk_no, 0xFF, sizeof t->hunk_no);
    if (h->unitbytes != CD_FRAME_SIZE || t->per_hunk == 0 || (t->hunks = malloc((size_t)KEPT * h->hunkbytes)) == NULL) {
        *err = "the CHD is not of a CD or GD-ROM";
        return 0;
    }
    for (i = 0; i < 99; i++) {
        int track = 0, frames = 0, pad = 0, pregap = 0, postgap = 0, n = 0;
        uint32_t len = 0;
        if (chd_get_metadata(t->chd, GDROM_TRACK_METADATA_TAG, i, meta, sizeof meta - 1, &len, NULL, NULL) ==
            CHDERR_NONE) {
            meta[len] = 0;
            n = sscanf(meta, GDROM_TRACK_METADATA_FORMAT, &track, type, sub, &frames, &pad, &pregap, pgtype, pgsub,
                       &postgap);
        } else if (chd_get_metadata(t->chd, CDROM_TRACK_METADATA2_TAG, i, meta, sizeof meta - 1, &len, NULL, NULL) ==
                   CHDERR_NONE) {
            meta[len] = 0;
            n = sscanf(meta, CDROM_TRACK_METADATA2_FORMAT, &track, type, sub, &frames, &pregap, pgtype, pgsub, &postgap);
        } else {
            break;
        }
        if (n < 4) {
            break;
        }
        if (track == 3) {
            static const int gaps[] = { 0, 150 };
            size_t g;
            t->data = strstr(type, "RAW") != NULL ? 16 : 0;
            if (strncmp(type, "MODE1", 5) != 0) {
                *err = "track 3 of the CHD is not a data track";
                return 0;
            }
            for (g = 0; g < sizeof gaps / sizeof gaps[0] + 1; g++) {
                t->frame0 = phys + (g < sizeof gaps / sizeof gaps[0] ? (uint32_t)gaps[g] : (uint32_t)pregap);
                if (has_volume(t)) {
                    return 1;
                }
            }
            break;
        }
        /* a GD-ROM's FRAMES take in PAD, the gap to the next track; every track is stored padded to 4 frames */
        phys += ((frames + CD_TRACK_PADDING - 1) / CD_TRACK_PADDING) * CD_TRACK_PADDING;
    }
    *err = "no ISO 9660 track 3 in the CHD (is it the Dreamcast disc?)";
    return 0;
}

static void track_close(TRACK* t) {
    if (t->f != NULL) {
        fclose(t->f);
    }
    if (t->chd != NULL) {
        chd_close(t->chd);
    }
    if (t->chd_f != NULL) {
        fclose(t->chd_f);
    }
    free(t->hunks);
    free(t->raw);
    memset(t, 0, sizeof *t);
}

/* a file in dir whose name ends so */
static int find_kind(const char* dir, const char* end, char* name, size_t size) {
    DIR* d = opendir(dir);
    struct dirent* e;
    int found = 0;
    while (d != NULL && !found && (e = readdir(d)) != NULL) {
        if (ends_with(e->d_name, end)) {
            snprintf(name, size, "%s", e->d_name);
            found = 1;
        }
    }
    if (d != NULL) {
        closedir(d);
    }
    return found;
}

/* the image in dir, the first of these kinds there */
const char* dc_image_find(const char* dir) {
    static const char* const kinds[] = { ".chd", ".gdi", ".cue", ".iso", "(track 3).bin", "track03.bin" };
    static char name[1100];
    size_t k;
    for (k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
        if (find_kind(dir, kinds[k], name, sizeof name)) {
            return name;
        }
    }
    return NULL;
}

typedef struct {
    char name[256];             /* its path in the disc, as A/B */
    uint32_t lba, bytes;
} ENTRY;

static ENTRY* entries;
static int n_entries, max_entries;

static int add_entry(const char* name, uint32_t lba, uint32_t bytes) {
    if (n_entries == max_entries) {
        int more = max_entries ? max_entries * 2 : 1024;
        ENTRY* e = realloc(entries, (size_t)more * sizeof *e);
        if (e == NULL) {
            return 0;
        }
        entries = e;
        max_entries = more;
    }
    snprintf(entries[n_entries].name, sizeof entries[n_entries].name, "%s", name);
    entries[n_entries].lba = lba;
    entries[n_entries].bytes = bytes;
    n_entries++;
    return 1;
}

/* a folder's files and those below it, as entries */
static int walk(TRACK* t, uint32_t lba, uint32_t bytes, const char* path, int depth) {
    uint32_t n = (bytes + SECTOR - 1) / SECTOR, i = 0;
    uint8_t* d;
    int ok = 1;
    if (depth > 8 || n == 0 || n > 4096 || (d = malloc((size_t)n * SECTOR)) == NULL) {
        return 0;
    }
    if (!read_sectors(t, lba, n, d)) {
        free(d);
        return 0;
    }
    while (ok && i + 33 < n * SECTOR) {
        uint8_t len = d[i], name_len = d[i + 32];
        char name[256], full[256];
        uint32_t at = d[i + 2] | d[i + 3] << 8 | d[i + 4] << 16 | (uint32_t)d[i + 5] << 24;
        uint32_t size = d[i + 10] | d[i + 11] << 8 | d[i + 12] << 16 | (uint32_t)d[i + 13] << 24;
        int k;
        if (len == 0) {
            i = (i / SECTOR + 1) * SECTOR;     /* records do not cross sectors */
            continue;
        }
        if (len < 34 || i + len > n * SECTOR || name_len == 0 || 33u + name_len > len) {
            break;
        }
        for (k = 0; k < name_len && d[i + 33 + k] != ';'; k++) {
            name[k] = (char)d[i + 33 + k];
        }
        name[k] = 0;
        if (name_len == 1 && (d[i + 33] == 0 || d[i + 33] == 1)) {
            /* the folder itself, and its parent */
        } else if (strchr(name, '/') != NULL || strchr(name, '\\') != NULL || strcmp(name, "..") == 0 ||
                   strlen(path) + strlen(name) + 2 > sizeof full) {
            ok = 0;
        } else {
            size_t p = strlen(path);
            memcpy(full, path, p);
            if (p > 0) {
                full[p++] = '/';
            }
            memcpy(full + p, name, strlen(name) + 1);
            ok = (d[i + 25] & 2) ? walk(t, at, size, full, depth + 1) : add_entry(full, at, size);
        }
        i += len;
    }
    free(d);
    return ok;
}

static int by_lba(const void* a, const void* b) {
    const ENTRY* x = a;
    const ENTRY* y = b;
    /* 1ST_READ.BIN last: until it is there, the folder is not taken for a whole disc */
    int fx = strcmp(x->name, "1ST_READ.BIN") == 0, fy = strcmp(y->name, "1ST_READ.BIN") == 0;
    if (fx != fy) {
        return fx - fy;
    }
    return x->lba < y->lba ? -1 : x->lba > y->lba;
}

/* the folders a file's path needs, under dir */
static void make_dirs(const char* dir, const char* name) {
    char path[1400];
    const char* s;
    for (s = strchr(name, '/'); s != NULL; s = strchr(s + 1, '/')) {
        snprintf(path, sizeof path, "%s/%.*s", dir, (int)(s - name), name);
        make_dir(path);
    }
}

#if defined(__PSP__)
#include <pspkernel.h>
#define unpack_us() ((uint64_t)sceKernelGetSystemTimeWide())
#elif defined(__3DS__)
#include <3ds.h>
#define unpack_us() (svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000))
#else
#include <time.h>
#define unpack_us() ((uint64_t)clock() * 1000000u / CLOCKS_PER_SEC)
#endif

/* the unpacked files made and written: on the PSP by a thread of their own while the next chunks are unpacked */
static uint64_t us_write, us_files;
static int w_failed;
static const char* w_dir;

#if defined(__PSP__)
#include <malloc.h>
#define WBUFS 4
#define WJOBS 32
enum { W_OPEN, W_WRITE, W_CLOSE, W_END };
static struct {
    int kind;
    const char* name;
    uint8_t* buf;
    uint32_t bytes;
} wjob[WJOBS];
static uint8_t* wbuf[WBUFS];
static unsigned w_put, w_next;
static SceUID w_jobs = -1, w_slots = -1, w_free = -1, w_thread = -1;

static int writer(SceSize n, void* p) {
    FILE* out = NULL;
    unsigned got = 0;
    (void)n;
    (void)p;
    for (;;) {
        char path[1400];
        int kind;
        uint64_t t0;
        sceKernelWaitSema(w_jobs, 1, NULL);
        t0 = unpack_us();
        kind = wjob[got % WJOBS].kind;
        if (kind == W_OPEN) {
            make_dirs(w_dir, wjob[got % WJOBS].name);
            snprintf(path, sizeof path, "%s/%s", w_dir, wjob[got % WJOBS].name);
            out = w_failed ? NULL : fopen(path, "wb");
            w_failed |= out == NULL;
            us_files += unpack_us() - t0;
        } else if (kind == W_WRITE) {
            w_failed |= out == NULL || fwrite(wjob[got % WJOBS].buf, 1, wjob[got % WJOBS].bytes, out) !=
                                           wjob[got % WJOBS].bytes;
            us_write += unpack_us() - t0;
            sceKernelSignalSema(w_free, 1);
        } else if (kind == W_CLOSE) {
            w_failed |= out != NULL && fclose(out) != 0;
            out = NULL;
            us_files += unpack_us() - t0;
        }
        got++;
        sceKernelSignalSema(w_slots, 1);
        if (kind == W_END) {
            return 0;
        }
    }
}

static void w_job(int kind, const char* name, uint8_t* buf, uint32_t bytes) {
    sceKernelWaitSema(w_slots, 1, NULL);
    wjob[w_put % WJOBS].kind = kind;
    wjob[w_put % WJOBS].name = name;
    wjob[w_put % WJOBS].buf = buf;
    wjob[w_put % WJOBS].bytes = bytes;
    w_put++;
    sceKernelSignalSema(w_jobs, 1);
}

static int w_start(const char* dir) {
    int i;
    w_dir = dir;
    w_failed = 0;
    w_put = w_next = 0;
    us_write = us_files = 0;
    for (i = 0; i < WBUFS; i++) {
        if ((wbuf[i] = memalign(64, (size_t)CHUNK * SECTOR)) == NULL) {
            return 0;
        }
    }
    w_jobs = sceKernelCreateSema("unpack jobs", 0, 0, WJOBS, NULL);
    w_slots = sceKernelCreateSema("unpack slots", 0, WJOBS, WJOBS, NULL);
    w_free = sceKernelCreateSema("unpack buffers", 0, WBUFS, WBUFS, NULL);
    w_thread = sceKernelCreateThread("unpack writer", writer, sceKernelGetThreadCurrentPriority() - 1, 0x4000,
                                     PSP_THREAD_ATTR_USER, NULL);
    if (w_thread >= 0 && sceKernelStartThread(w_thread, 0, NULL) < 0) {
        sceKernelDeleteThread(w_thread);
        w_thread = -1;
    }
    return w_jobs >= 0 && w_slots >= 0 && w_free >= 0 && w_thread >= 0;
}

/* a buffer to unpack the next chunk into, once the writer is done with it */
static uint8_t* w_buffer(void) {
    sceKernelWaitSema(w_free, 1, NULL);
    return wbuf[w_next++ % WBUFS];
}

static void w_open(const char* name) {
    w_job(W_OPEN, name, NULL, 0);
}

static void w_write(uint8_t* buf, uint32_t bytes) {
    w_job(W_WRITE, NULL, buf, bytes);
}

static void w_unused(uint8_t* buf) {
    (void)buf;
    sceKernelSignalSema(w_free, 1);
}

static void w_close(void) {
    w_job(W_CLOSE, NULL, NULL, 0);
}

/* all written, and the writer ended; 1 when all went well */
static int w_end(void) {
    int i;
    if (w_thread >= 0) {
        w_job(W_END, NULL, NULL, 0);
        sceKernelWaitThreadEnd(w_thread, NULL);
        sceKernelDeleteThread(w_thread);
    }
    if (w_jobs >= 0) {
        sceKernelDeleteSema(w_jobs);
    }
    if (w_slots >= 0) {
        sceKernelDeleteSema(w_slots);
    }
    if (w_free >= 0) {
        sceKernelDeleteSema(w_free);
    }
    w_thread = w_jobs = w_slots = w_free = -1;
    for (i = 0; i < WBUFS; i++) {
        free(wbuf[i]);
        wbuf[i] = NULL;
    }
    return !w_failed;
}
#else
static FILE* w_out;
static uint8_t* w_buf;

static int w_start(const char* dir) {
    w_dir = dir;
    w_failed = 0;
    us_write = us_files = 0;
    return (w_buf = malloc((size_t)CHUNK * SECTOR)) != NULL;
}

static uint8_t* w_buffer(void) {
    return w_buf;
}

static void w_open(const char* name) {
    char path[1400];
    uint64_t t0 = unpack_us();
    make_dirs(w_dir, name);
    snprintf(path, sizeof path, "%s/%s", w_dir, name);
    w_out = w_failed ? NULL : fopen(path, "wb");
    w_failed |= w_out == NULL;
    us_files += unpack_us() - t0;
}

static void w_write(uint8_t* buf, uint32_t bytes) {
    uint64_t t0 = unpack_us();
    w_failed |= w_out == NULL || fwrite(buf, 1, bytes, w_out) != bytes;
    us_write += unpack_us() - t0;
}

static void w_unused(uint8_t* buf) {
    (void)buf;
}

static void w_close(void) {
    uint64_t t0 = unpack_us();
    w_failed |= w_out != NULL && fclose(w_out) != 0;
    w_out = NULL;
    us_files += unpack_us() - t0;
}

static int w_end(void) {
    free(w_buf);
    w_buf = NULL;
    return !w_failed;
}
#endif

/* each file written under its own name, a mark beside them until the last is done (no name made and changed for
   each one: a FAT folder of 700 files is searched through at every create, remove and rename) */
const char* const dc_unpack_mark = "UNPACK.TMP";

const char* dc_image_unpack(const char* dir, void (*progress)(uint32_t done, uint32_t total)) {
    const char* image = dc_image_find(dir);
    const char* err = NULL;
    char path[1400], mark[1400];
    uint8_t vol[SECTOR];
    uint64_t total = 0, done = 0, us_read = 0, wall, t0;
    TRACK t;
    int ok = 0, i;
    memset(&t, 0, sizeof t);
    if (image == NULL) {
        return fail("no disc image in %s", dir);
    }
    host_log("disc image: unpacking %s/%s", dir, image);
    snprintf(path, sizeof path, "%s/%s", dir, image);
    t.raw = malloc((size_t)CHUNK * 2352);
    if (t.raw == NULL) {
        return fail("%s", "out of memory");
    }
    if (ends_with(image, ".chd")) {
        ok = chd_track(&t, path, &err);
    } else if (ends_with(image, ".gdi")) {
        ok = gdi_track(&t, dir, image);
    } else if (ends_with(image, ".cue")) {
        ok = cue_track(&t, dir, image);
    } else {
        ok = file_track(&t, path, 0, ends_with(image, ".iso") ? SECTOR : 2352);
    }
    if (!ok) {
        track_close(&t);
        return fail("%s", err != NULL ? err : "no ISO 9660 track 3 found in the image (is it the Dreamcast disc?)");
    }
    n_entries = 0;
    if (!read_sectors(&t, HD_FIRST + 16, 1, vol) ||
        !walk(&t, vol[158] | vol[159] << 8 | vol[160] << 16 | (uint32_t)vol[161] << 24,
              vol[166] | vol[167] << 8 | vol[168] << 16 | (uint32_t)vol[169] << 24, "", 0) ||
        n_entries == 0) {
        track_close(&t);
        return fail("%s", "the image's file system could not be read");
    }
    qsort(entries, n_entries, sizeof *entries, by_lba);
    for (i = 0; i < n_entries; i++) {
        total += entries[i].bytes;
    }
    snprintf(mark, sizeof mark, "%s/%s", dir, dc_unpack_mark);
    {
        FILE* m = fopen(mark, "wb");
        ok = m != NULL;
        if (m != NULL) {
            fclose(m);
        }
    }
    ok = w_start(dir) && ok;
    wall = unpack_us();
    for (i = 0; ok && i < n_entries; i++) {
        const ENTRY* e = &entries[i];
        uint32_t left = e->bytes, lba = e->lba;
        w_open(e->name);
        while (ok && left > 0 && !w_failed) {
            uint32_t k = (left + SECTOR - 1) / SECTOR, bytes;
            uint8_t* buf = w_buffer();
            k = k < CHUNK ? k : CHUNK;
            bytes = k * SECTOR < left ? k * SECTOR : left;
            t0 = unpack_us();
            if (!read_sectors(&t, lba, k, buf)) {
                err = "the image could not be read";
                ok = 0;
                w_unused(buf);
            } else {
                w_write(buf, bytes);
            }
            us_read += unpack_us() - t0;
            lba += k;
            left -= bytes;
            done += bytes;
            if (progress != NULL) {
                progress((uint32_t)(done >> 10), (uint32_t)(total >> 10));
            }
        }
        w_close();
    }
    if (!w_end() && ok) {
        err = "a file could not be written (is the card full?)";
        ok = 0;
    }
    track_close(&t);
    if (!ok) {
        return fail("%s", err != NULL ? err : "the disc's files could not be written");
    }
    remove(mark);
    host_log("disc image: %d files, %lu KB in %.1f s; reading and unpacking %.1f s, writing %.1f s, making and closing "
             "the files %.1f s", n_entries, (unsigned long)(total >> 10), (unpack_us() - wall) / 1e6, us_read / 1e6,
             us_write / 1e6, us_files / 1e6);
    return NULL;
}

/* ---- the pack: the disc's files in one file beside them, CVS2DISC.PAK, made once on the PSP (start.c),
   as its memory stick takes about 20 ms to open each of a folder's files. Sector 0 says what it is, an index of the
   files follows, and each file starts at a 2048-byte sector of its own; it is read in place as an image of 2048-byte
   sectors is, through one handle ---- */

const char* const dc_pack_name = "CVS2DISC.PAK";
int dc_pack_full;
#define PACK_TMP "CVS2DISC.TMP"
#define ENG_TMP "CVS2ENG.TMP"
#define PACK_STEP 128           /* sectors copied at a time */
static const char pack_magic[12] = "CVS2 PACK 1";

typedef struct {
    char magic[12];
    uint32_t files, index_sectors;
} PACK_HEAD;

typedef struct {
    char name[120];             /* its path in the disc, as A/B */
    uint32_t sector, bytes;
} PACK_ENTRY;

int dc_pack_there(const char* dir) {
    char path[1400];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", dir, dc_pack_name);
    return stat(path, &st) == 0;
}

/* where a pack's files are read from: the folder's files, an image's track, or memory (an entry's own buffer) */
typedef struct {
    const char* dir;
    TRACK* t;
    FILE* f;
    const uint8_t* const* mem;
} PACK_SOURCE;

/* bytes off to off + n of e (off a multiple of PACK_STEP sectors), in order */
static int pack_take(PACK_SOURCE* s, const ENTRY* e, uint32_t off, uint8_t* buf, uint32_t n) {
    char path[1400];
    if (s->mem != NULL) {
        memcpy(buf, s->mem[e - entries] + off, n);
        return 1;
    }
    if (s->t != NULL) {
        return read_sectors(s->t, e->lba + off / SECTOR, (n + SECTOR - 1) / SECTOR, buf);
    }
    if (off == 0) {
        snprintf(path, sizeof path, "%s/%s", s->dir, e->name);
        if ((s->f = fopen(path, "rb")) == NULL) {
            return 0;
        }
        setvbuf(s->f, NULL, _IONBF, 0);
    }
    if (s->f == NULL || fread(buf, 1, n, s->f) != n) {
        return 0;
    }
    if (off + n == e->bytes) {
        fclose(s->f);
        s->f = NULL;
    }
    return 1;
}

static int pack_name_order(const void* a, const void* b) {
    return strcmp(((const ENTRY*)a)->name, ((const ENTRY*)b)->name);
}

/* the CRC-32 of n bytes, carried on from crc (0 to begin) */
static uint32_t crc32_of(uint32_t crc, const uint8_t* p, size_t n) {
    static uint32_t table[256];
    uint32_t i, k;
    if (table[1] == 0) {
        for (i = 0; i < 256; i++) {
            uint32_t c = i;
            for (k = 0; k < 8; k++) {
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
    }
    crc = ~crc;
    while (n-- > 0) {
        crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

/* the write and the read back shown as one bar: the read back, about a ninth of the write's time on the PSP, counted
   as an eighth of its bytes */
#define PACK_BAR(total) ((total) + (total) / 8)

/* the pack at path read back, each file's bytes checked against the CRC taken as they were written */
static const char* pack_check(const char* path, const PACK_ENTRY* index, const uint32_t* crcs, uint8_t* buf,
                              uint64_t total, void (*progress)(uint32_t done, uint32_t total)) {
    FILE* f = fopen(path, "rb");
    uint64_t done = 0;
    int i;
    if (f == NULL) {
        return "it could not be read back";
    }
    setvbuf(f, NULL, _IONBF, 0);
    for (i = 0; i < n_entries; i++) {
        uint32_t off = 0, crc = 0;
        if (seek(f, (long long)index[i].sector * SECTOR) != 0) {
            fclose(f);
            return "it could not be read back";
        }
        while (off < index[i].bytes) {
            uint32_t n = index[i].bytes - off < (uint32_t)PACK_STEP * SECTOR ? index[i].bytes - off : (uint32_t)PACK_STEP * SECTOR;
            if (fread(buf, 1, n, f) != n) {
                fclose(f);
                return "it could not be read back";
            }
            crc = crc32_of(crc, buf, n);
            off += n;
            done += n;
            if (progress != NULL) {
                progress((uint32_t)((total + done / 8) >> 10), (uint32_t)(PACK_BAR(total) >> 10));
            }
        }
        if (crc != crcs[i]) {
            fclose(f);
            host_log("disc: the pack's %s read back is not what was written", index[i].name);
            return "it did not read back as written";
        }
    }
    fclose(f);
    return NULL;
}

/* entries into dir's pack name, written as tmp_name, read back and checked, and named name once whole; NULL when
   done, else why not */
static const char* pack_write(const char* dir, const char* name, const char* tmp_name, PACK_SOURCE* s,
                              void (*progress)(uint32_t done, uint32_t total)) {
    char tmp[1400], path[1400];
    uint32_t index_sectors = (uint32_t)(((size_t)n_entries * sizeof(PACK_ENTRY) + SECTOR - 1) / SECTOR), sector = 0;
    uint64_t total = 0, done = 0, wall = unpack_us();
    PACK_ENTRY* index = calloc(index_sectors, SECTOR);
    uint32_t* crcs = calloc((size_t)n_entries + 1, sizeof *crcs);
    uint8_t* buf = malloc((size_t)PACK_STEP * SECTOR);
    PACK_HEAD head;
    const char* err = NULL;
    FILE* f = NULL;
    int i;
    snprintf(tmp, sizeof tmp, "%s/%s", dir, tmp_name);
    snprintf(path, sizeof path, "%s/%s", dir, name);
    for (i = 0; i < n_entries; i++) {
        total += entries[i].bytes;
    }
    if (index == NULL || crcs == NULL || buf == NULL) {
        err = "out of memory";
    } else if ((f = fopen(tmp, "wb")) == NULL) {
        err = "it could not be made (is the card full?)";
    } else {
        setvbuf(f, NULL, _IONBF, 0);
        memset(buf, 0, SECTOR);
        for (sector = 0; sector < 1 + index_sectors && err == NULL; sector++) {
            if (fwrite(buf, SECTOR, 1, f) != 1) {
                err = "it could not be written (is the card full?)";
            }
        }
        for (i = 0; i < n_entries && err == NULL; i++) {
            const ENTRY* e = &entries[i];
            uint32_t off = 0;
            if (strlen(e->name) >= sizeof index[i].name) {
                err = "a file's name is too long for it";
                break;
            }
            memcpy(index[i].name, e->name, strlen(e->name) + 1);
            index[i].sector = sector;
            index[i].bytes = e->bytes;
            while (off < e->bytes && err == NULL) {
                uint32_t n = e->bytes - off < (uint32_t)PACK_STEP * SECTOR ? e->bytes - off : (uint32_t)PACK_STEP * SECTOR;
                uint32_t k = (n + SECTOR - 1) / SECTOR;
                memset(buf + (size_t)(k - 1) * SECTOR, 0, SECTOR);
                if (!pack_take(s, e, off, buf, n)) {
                    err = "a file could not be read";
                } else if (fwrite(buf, SECTOR, k, f) != k) {
                    err = "it could not be written (is the card full?)";
                }
                crcs[i] = crc32_of(crcs[i], buf, n);
                off += n;
                sector += k;
                done += n;
                if (progress != NULL) {
                    progress((uint32_t)(done >> 10), (uint32_t)(PACK_BAR(total) >> 10));
                }
            }
        }
        memset(&head, 0, sizeof head);
        memcpy(head.magic, pack_magic, sizeof head.magic);
        head.files = (uint32_t)n_entries;
        head.index_sectors = index_sectors;
        memset(buf, 0, SECTOR);
        memcpy(buf, &head, sizeof head);
        if (err == NULL && (seek(f, 0) != 0 || fwrite(buf, SECTOR, 1, f) != 1 ||
                            fwrite(index, SECTOR, index_sectors, f) != index_sectors)) {
            err = "it could not be written (is the card full?)";
        }
    }
    if (s->f != NULL) {
        fclose(s->f);
        s->f = NULL;
    }
    if (f != NULL && fclose(f) != 0 && err == NULL) {
        err = "it could not be written (is the card full?)";
    }
    if (err == NULL) {
        err = pack_check(tmp, index, crcs, buf, total, progress);
    }
    if (err == NULL) {
        remove(path);
        if (rename(tmp, path) != 0) {
            err = "it could not be named";
        }
    }
    if (err != NULL) {
        remove(tmp);
    }
    free(index);
    free(crcs);
    free(buf);
    dc_pack_full = err != NULL && strstr(err, "card full") != NULL;
    if (err != NULL) {
        return fail("the disc's pack: %s", err);
    }
    host_log("disc: %d files packed into %s, %lu KB in %.1f s", n_entries, path, (unsigned long)(total >> 10),
             (unpack_us() - wall) / 1e6);
    return NULL;
}

/* a name at the folder's top the pack leaves out: its own, an unpack's mark, the English patch's pack and the patch */
static int pack_skips(const char* name) {
#ifdef _WIN32
#define same_name _stricmp
#else
#define same_name strcasecmp
#endif
    return same_name(name, dc_pack_name) == 0 || same_name(name, PACK_TMP) == 0 || same_name(name, dc_unpack_mark) == 0 ||
           same_name(name, dc_eng_pack_name) == 0 || same_name(name, ENG_TMP) == 0 || ends_with(name, ".dcp");
#undef same_name
}

/* the folder's files, and those below it, as entries */
static int pack_list(const char* dir, const char* path, int depth) {
    char full[1400], name[700];
    int ok = 1;
#if defined(__PSP__)
    SceIoDirent e;
    SceUID d;
    snprintf(full, sizeof full, "%s%s%s", dir, path[0] ? "/" : "", path);
    if (depth > 8 || (d = sceIoDopen(full)) < 0) {
        return 0;
    }
    memset(&e, 0, sizeof e);
    while (ok && sceIoDread(d, &e) > 0) {
        snprintf(name, sizeof name, "%s%s%s", path, path[0] ? "/" : "", e.d_name);
        if (FIO_S_ISDIR(e.d_stat.st_mode)) {
            if (strcmp(e.d_name, ".") != 0 && strcmp(e.d_name, "..") != 0) {
                ok = pack_list(dir, name, depth + 1);
            }
        } else if (FIO_S_ISREG(e.d_stat.st_mode) && (path[0] || !pack_skips(e.d_name))) {
            ok = strlen(name) < sizeof(((PACK_ENTRY*)0)->name) && add_entry(name, 0, (uint32_t)e.d_stat.st_size);
        }
        memset(&e, 0, sizeof e);
    }
    sceIoDclose(d);
#else
    DIR* d;
    struct dirent* e;
    struct stat st;
    snprintf(full, sizeof full, "%s%s%s", dir, path[0] ? "/" : "", path);
    if (depth > 8 || (d = opendir(full)) == NULL) {
        return 0;
    }
    while (ok && (e = readdir(d)) != NULL) {
        char at[1700];
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        snprintf(name, sizeof name, "%s%s%s", path, path[0] ? "/" : "", e->d_name);
        snprintf(at, sizeof at, "%s/%s", full, e->d_name);
        if (stat(at, &st) != 0) {
            ok = 0;
        } else if (S_ISDIR(st.st_mode)) {
            ok = pack_list(dir, name, depth + 1);
        } else if (S_ISREG(st.st_mode) && (path[0] || !pack_skips(e->d_name))) {
            ok = strlen(name) < sizeof(((PACK_ENTRY*)0)->name) && add_entry(name, 0, (uint32_t)st.st_size);
        }
    }
    closedir(d);
#endif
    return ok;
}

static int open_track(TRACK* t, const char* dir, const char* image, const char** err);
static int read_directory(TRACK* t);

void dc_pack_clear(const char* dir) {
    char tmp[1400];
    FILE* f;
    snprintf(tmp, sizeof tmp, "%s/%s", dir, PACK_TMP);
    if ((f = fopen(tmp, "rb")) != NULL) {
        fclose(f);
        host_log("disc: %s, left by a pack that was stopped, %s", tmp, remove(tmp) == 0 ? "removed" : "not removed");
    }
}

const char* dc_image_pack(const char* dir, void (*progress)(uint32_t done, uint32_t total)) {
    const char* image = dc_image_find(dir);
    const char* err = NULL;
    PACK_SOURCE s;
    TRACK t;
    memset(&s, 0, sizeof s);
    memset(&t, 0, sizeof t);
    s.dir = dir;
    n_entries = 0;
    if (image != NULL) {
        host_log("disc: packing the files of %s/%s", dir, image);
        if (!open_track(&t, dir, image, &err) || !read_directory(&t)) {
            track_close(&t);
            return fail("%s", err != NULL ? err : "no ISO 9660 track 3 found in the image (is it the Dreamcast disc?)");
        }
        qsort(entries, n_entries, sizeof *entries, by_lba);
        s.t = &t;
    } else {
        host_log("disc: packing the files in %s", dir);
        if (!pack_list(dir, "", 0) || n_entries == 0) {
            return fail("%s", "the folder's files could not be listed (a folder not read, or a name of 120 characters or more)");
        }
        qsort(entries, n_entries, sizeof *entries, pack_name_order);
    }
    err = pack_write(dir, dc_pack_name, PACK_TMP, &s, progress);
    track_close(&t);
    free(entries);
    entries = NULL;
    n_entries = max_entries = 0;
    return err;
}

/* ---- the English patch's files (dc_eng.c), made in memory and packed as the disc's are, into CVS2ENG.PAK beside
   them; read before the disc's own when mounted ---- */

const char* const dc_eng_pack_name = "CVS2ENG.PAK";

const char* dc_eng_pack(const char* dir, int n, const char* const* names, const uint8_t* const* data,
                        const uint32_t* sizes) {
    PACK_SOURCE s;
    const char* err = NULL;
    int i;
    memset(&s, 0, sizeof s);
    s.mem = data;
    n_entries = 0;
    for (i = 0; i < n && err == NULL; i++) {
        if (!add_entry(names[i], 0, sizes[i])) {
            err = "out of memory";
        }
    }
    if (err == NULL) {
        err = pack_write(dir, dc_eng_pack_name, ENG_TMP, &s, NULL);
    }
    free(entries);
    entries = NULL;
    n_entries = max_entries = 0;
    return err;
}

/* ---- the disc read in place from its image: its files found in a directory kept in memory, read under a lock
   (the game's thread and the readers' share the image's one handle) ---- */

#if defined(__3DS__)
#include <3ds.h>
/* a reader that lets go and takes it again at once would keep the game's thread waiting for a whole file, so a
   reader (any thread but the one that mounted the image, the game's) that lets go while another waits stands aside
   until that one has it */
static LightLock disc_lock;
static int disc_waiting;
static u32 game_thread;
static void disc_lock_init(void) {
    LightLock_Init(&disc_lock);
    disc_waiting = 0;
    svcGetThreadId(&game_thread, CUR_THREAD_HANDLE);
}
static void disc_take(void) {
    __atomic_add_fetch(&disc_waiting, 1, __ATOMIC_ACQ_REL);
    LightLock_Lock(&disc_lock);
    __atomic_sub_fetch(&disc_waiting, 1, __ATOMIC_ACQ_REL);
}
static void disc_give(void) {
    u32 me;
    int i;
    LightLock_Unlock(&disc_lock);
    svcGetThreadId(&me, CUR_THREAD_HANDLE);
    for (i = 0; me != game_thread && i < 200 && __atomic_load_n(&disc_waiting, __ATOMIC_ACQUIRE) > 0; i++) {
        svcSleepThread(50000);
    }
}
#define DISC_LOCK() disc_take()
#define DISC_UNLOCK() disc_give()
#elif defined(__PSP__) || defined(CVS2_MISTER) || defined(__vita__) || defined(__XBOX360__)
void host_disc_lock(int on);    /* psp_reader.c, mister_reader.c (the MiSTer's and the Vita's) */
static void disc_lock_init(void) {
}
#define DISC_LOCK() host_disc_lock(1)
#define DISC_UNLOCK() host_disc_lock(0)
#else
static void disc_lock_init(void) {
}
#define DISC_LOCK()
#define DISC_UNLOCK()
#endif

#define MOUNT_STEP 32           /* sectors read under the lock at a time */

static TRACK mounted;
static ENTRY* names;            /* by name */
static int n_names;
static uint8_t* bounce;         /* MOUNT_STEP sectors */

static int by_name(const void* a, const void* b) {
    const ENTRY* x = a;
    const ENTRY* y = b;
#ifdef _WIN32
    return _stricmp(x->name, y->name);
#else
    return strcasecmp(x->name, y->name);
#endif
}

/* a track 3 found in the image named image in dir */
static int open_track(TRACK* t, const char* dir, const char* image, const char** err) {
    char path[1400];
    memset(t, 0, sizeof *t);
    snprintf(path, sizeof path, "%s/%s", dir, image);
    if ((t->raw = malloc((size_t)CHUNK * 2352)) == NULL) {
        *err = "out of memory";
        return 0;
    }
    if (ends_with(image, ".chd")) {
        return chd_track(t, path, err);
    }
    if (ends_with(image, ".gdi")) {
        return gdi_track(t, dir, image);
    }
    if (ends_with(image, ".cue")) {
        return cue_track(t, dir, image);
    }
    return file_track(t, path, 0, ends_with(image, ".iso") ? SECTOR : 2352);
}

/* the files of track 3, in entries */
static int read_directory(TRACK* t) {
    uint8_t vol[SECTOR];
    n_entries = 0;
    return read_sectors(t, HD_FIRST + 16, 1, vol) &&
           walk(t, vol[158] | vol[159] << 8 | vol[160] << 16 | (uint32_t)vol[161] << 24,
                vol[166] | vol[167] << 8 | vol[168] << 16 | (uint32_t)vol[169] << 24, "", 0) &&
           n_entries > 0;
}

/* dir's pack, read in place; 0 when there is none whole there (CVS2_DISC_PACK=0: none taken) */
static int pack_mount(const char* dir) {
    char path[1400];
    const char* on = getenv("CVS2_DISC_PACK");
    PACK_HEAD head;
    PACK_ENTRY* index = NULL;
    long long end;
    TRACK t;
    uint32_t i;
    memset(&t, 0, sizeof t);
    snprintf(path, sizeof path, "%s/%s", dir, dc_pack_name);
    if ((on != NULL && atoi(on) == 0) || (t.f = fopen(path, "rb")) == NULL) {
        return 0;
    }
    if (getenv("CVS2_GD_NOBUF") != NULL && atoi(getenv("CVS2_GD_NOBUF")) != 0) {
        /* as the loose files are (dc_gd.c): each 64 KB step one read of the SD card, not one per buffer's worth */
        setvbuf(t.f, NULL, _IONBF, 0);
    }
#ifdef _WIN32
    end = _fseeki64(t.f, 0, SEEK_END) == 0 ? _ftelli64(t.f) : -1;
#else
    end = fseeko(t.f, 0, SEEK_END) == 0 ? (long long)ftello(t.f) : -1;
#endif
    if (seek(t.f, 0) != 0 || fread(&head, sizeof head, 1, t.f) != 1 || memcmp(head.magic, pack_magic, sizeof head.magic) != 0 ||
        head.files == 0 || head.files > 65536 || head.index_sectors != (head.files * sizeof *index + SECTOR - 1) / SECTOR ||
        (index = malloc((size_t)head.index_sectors * SECTOR)) == NULL || seek(t.f, SECTOR) != 0 ||
        fread(index, SECTOR, head.index_sectors, t.f) != head.index_sectors ||
        (names = malloc((size_t)head.files * sizeof *names)) == NULL || (bounce = malloc(MOUNT_STEP * SECTOR)) == NULL) {
        host_log("disc: %s is not a whole pack, not read", path);
        goto fail;
    }
    for (i = 0; i < head.files; i++) {
        const PACK_ENTRY* e = &index[i];
        if (memchr(e->name, 0, sizeof e->name) == NULL ||
            (long long)e->sector * SECTOR + e->bytes > end) {
            host_log("disc: %s is not a whole pack, not read", path);
            goto fail;
        }
        memcpy(names[i].name, e->name, sizeof e->name);
        names[i].lba = HD_FIRST + e->sector;
        names[i].bytes = e->bytes;
    }
    free(index);
    n_names = (int)head.files;
    qsort(names, n_names, sizeof *names, by_name);
    t.size = SECTOR;
    t.at = 0;
    mounted = t;
    disc_lock_init();
    host_log("disc: %s read in place, %d files", path, n_names);
    return 1;
fail:
    free(index);
    free(names);
    free(bounce);
    names = NULL;
    bounce = NULL;
    track_close(&t);
    return 0;
}

int dc_image_mount(const char* dir, int chd_ok) {
    const char* image = dc_image_find(dir);
    const char* err = NULL;
    TRACK t;
    dc_image_unmount();
    if (pack_mount(dir)) {
        return 1;
    }
    if (image == NULL || (!chd_ok && ends_with(image, ".chd"))) {
        return 0;
    }
    if (!open_track(&t, dir, image, &err) || !read_directory(&t) || (bounce = malloc(MOUNT_STEP * SECTOR)) == NULL ||
        (names = malloc((size_t)n_entries * sizeof *names)) == NULL) {
        host_log("disc image: %s/%s not read in place: %s", dir, image,
                 err != NULL ? err : "no ISO 9660 track 3 in it, or no memory");
        track_close(&t);
        free(bounce);
        bounce = NULL;
        return 0;
    }
    memcpy(names, entries, (size_t)n_entries * sizeof *names);
    n_names = n_entries;
    qsort(names, n_names, sizeof *names, by_name);
    free(entries);
    entries = NULL;
    n_entries = max_entries = 0;
    mounted = t;
    disc_lock_init();
    host_log("disc image: %s/%s read in place, %d files", dir, image, n_names);
    return 1;
}

void dc_image_unmount(void) {
    track_close(&mounted);
    free(names);
    free(bounce);
    names = NULL;
    bounce = NULL;
    n_names = 0;
}

int dc_image_mounted(void) {
    return names != NULL;
}

int dc_image_chd(void) {
    return names != NULL && mounted.chd != NULL;
}

int dc_image_file(const char* name, uint32_t* lba, uint32_t* bytes) {
    ENTRY key;
    const ENTRY* e;
    if (names == NULL || strlen(name) >= sizeof key.name) {
        return 0;
    }
    strcpy(key.name, name);
    if ((e = bsearch(&key, names, n_names, sizeof *names, by_name)) == NULL) {
        return 0;
    }
    *lba = e->lba;
    *bytes = e->bytes;
    return 1;
}

/* the English patch's pack: its files' places are ENG_LBA and its sector */
#define ENG_LBA 0x80000000u
static FILE* eng_f;
static ENTRY* eng_names;
static int n_eng;

void dc_eng_unmount(void) {
    if (eng_f != NULL) {
        fclose(eng_f);
    }
    free(eng_names);
    eng_f = NULL;
    eng_names = NULL;
    n_eng = 0;
}

int dc_eng_mount(const char* dir) {
    char path[1400];
    PACK_HEAD head;
    PACK_ENTRY* index = NULL;
    long long end;
    uint32_t i;
    dc_eng_unmount();
    snprintf(path, sizeof path, "%s/%s", dir, dc_eng_pack_name);
    if ((eng_f = fopen(path, "rb")) == NULL) {
        return 0;
    }
#ifdef _WIN32
    end = _fseeki64(eng_f, 0, SEEK_END) == 0 ? _ftelli64(eng_f) : -1;
#elif defined(__vita__)
    end = fseek(eng_f, 0, SEEK_END) == 0 ? (long long)ftell(eng_f) : -1;
#else
    end = fseeko(eng_f, 0, SEEK_END) == 0 ? (long long)ftello(eng_f) : -1;
#endif
    if (seek(eng_f, 0) != 0 || fread(&head, sizeof head, 1, eng_f) != 1 ||
        memcmp(head.magic, pack_magic, sizeof head.magic) != 0 || head.files == 0 || head.files > 256 ||
        head.index_sectors != (head.files * sizeof *index + SECTOR - 1) / SECTOR ||
        (index = malloc((size_t)head.index_sectors * SECTOR)) == NULL || seek(eng_f, SECTOR) != 0 ||
        fread(index, SECTOR, head.index_sectors, eng_f) != head.index_sectors ||
        (eng_names = malloc((size_t)head.files * sizeof *eng_names)) == NULL) {
        goto fail;
    }
    for (i = 0; i < head.files; i++) {
        const PACK_ENTRY* e = &index[i];
        if (memchr(e->name, 0, sizeof e->name) == NULL || (long long)e->sector * SECTOR + e->bytes > end) {
            goto fail;
        }
        memcpy(eng_names[i].name, e->name, sizeof e->name);
        eng_names[i].lba = ENG_LBA | e->sector;
        eng_names[i].bytes = e->bytes;
    }
    free(index);
    n_eng = (int)head.files;
    qsort(eng_names, n_eng, sizeof *eng_names, by_name);
    if (!dc_image_mounted()) {
        disc_lock_init();
    }
    host_log("disc: %s read before the disc's files, %d files", path, n_eng);
    return 1;
fail:
    host_log("disc: %s is not a whole pack, not read", path);
    free(index);
    dc_eng_unmount();
    return 0;
}

static int eng_held;

void dc_eng_hold(int held) {
    eng_held = held;
}

int dc_eng_file(const char* name, uint32_t* lba, uint32_t* bytes) {
    ENTRY key;
    const ENTRY* e;
    if (eng_names == NULL || eng_held || strlen(name) >= sizeof key.name) {
        return 0;
    }
    strcpy(key.name, name);
    if ((e = bsearch(&key, eng_names, n_eng, sizeof *eng_names, by_name)) == NULL) {
        return 0;
    }
    *lba = e->lba;
    *bytes = e->bytes;
    return 1;
}

static size_t eng_read(uint32_t lba, uint32_t off, void* to, size_t want) {
    size_t got;
    DISC_LOCK();
    got = eng_f != NULL && seek(eng_f, (long long)(lba & ~ENG_LBA) * SECTOR + off) == 0 ? fread(to, 1, want, eng_f) : 0;
    DISC_UNLOCK();
    return got;
}

size_t dc_image_read(uint32_t lba, uint32_t bytes, uint32_t off, void* to, size_t want) {
    uint8_t* out = to;
    size_t got = 0;
    if (off >= bytes) {
        return 0;
    }
    want = want < bytes - off ? want : bytes - off;
    if (lba & ENG_LBA) {
        return eng_read(lba, off, to, want);
    }
    while (got < want) {
        uint32_t at = off + (uint32_t)got, skip = at % SECTOR, k;
        size_t n;
        int ok;
        DISC_LOCK();
        if (mounted.chd == NULL && mounted.size == SECTOR) {
            /* whole runs of a 2048-byte image read straight in */
            n = want - got < (size_t)MOUNT_STEP * SECTOR ? want - got : (size_t)MOUNT_STEP * SECTOR;
            ok = seek(mounted.f, mounted.at + (long long)(lba - HD_FIRST) * SECTOR + at) == 0 &&
                 fread(out + got, 1, n, mounted.f) == n;
        } else {
            k = (uint32_t)((skip + (want - got) + SECTOR - 1) / SECTOR);
            k = k < MOUNT_STEP ? k : MOUNT_STEP;
            n = (size_t)k * SECTOR - skip;
            n = n < want - got ? n : want - got;
            ok = read_sectors(&mounted, lba + at / SECTOR, k, bounce);
            if (ok) {
                memcpy(out + got, bounce + skip, n);
            }
        }
        DISC_UNLOCK();
        if (!ok) {
            break;
        }
        got += n;
    }
    return got;
}
