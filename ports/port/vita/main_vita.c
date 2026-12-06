/*
 * main_vita.c  The PS Vita's front end: the frame's lists drawn by the GPU through vitaGL (rd_gl1, the MiSTer's
 * OpenGL 1 renderer), the pad read with sceCtrl, the sound made on its own thread (vita_audio.c), the saves by
 * sdl_save.c's thread, and each part's time a frame in the log
 *
 * The work is spread over the three cores a game has: the game (its own thread, port/sys/coro_vita.c) and this one,
 * which take turns, on core 0; the drawing on core 1, a frame behind, while the game makes the next one (as the
 * MiSTer's CVS2_PIPE); the sound on core 2. The game asks for its frame in nlWaitVSync and hands back the turn:
 * host_present only marks it, and this thread hands it to the drawing.
 */

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/ctrl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <vitaGL.h>
#include <vitashark.h>

#include <SDL.h>
#include <png.h>

#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#include "rd_gl1.h"
#include "../nl/nl_port.h"
#include "front_art.h"
#include "menu_font.h"
#include "vita_front.h"
#include "vita_sync.h"

void vita_audio_open(void);        /* vita_audio.c */
void vita_audio_frame(void);
void vita_audio_idle(void);
void vita_audio_close(void);
void sdl_save_flush(void);         /* sdl_save.c */
void snd_close(void);

static HOST_INPUT input;
static unsigned presented;
static int frame_due;               /* host_present's mark: the game has a frame for this thread to draw */
static int gl_lists;                /* rd_gl1 draws the lists (else rd_soft, shown as a picture) */
static uint32_t frame[RD_WIDTH * RD_HEIGHT];

const HOST_INPUT* host_input(void) {
    return &input;
}

static uint64_t now_us(void) {
    return sceKernelGetProcessTimeWide();
}

/* ---- the picture ---- */

static int pic_x, pic_y, pic_w = RD_WIDTH, pic_h = RD_HEIGHT;

/* cvs2.cfg's scale: fit (4:3, the default), integer (640 by 480, sharp) or stretch (the whole screen) */
static void set_scaling(void) {
    const char* s = config_get("scale");
    if (s != NULL && strcmp(s, "stretch") == 0) {
        pic_w = VITA_SCREEN_W, pic_h = VITA_SCREEN_H;
    } else if (s != NULL && strcmp(s, "integer") == 0) {
        pic_w = RD_WIDTH, pic_h = RD_HEIGHT;
    } else {
        pic_h = VITA_SCREEN_H, pic_w = VITA_SCREEN_H * 4 / 3;
    }
    pic_x = (VITA_SCREEN_W - pic_w) / 2;
    pic_y = (VITA_SCREEN_H - pic_h) / 2;
    rd_gl1_size(pic_w, pic_h);
    rd_gl1_origin(pic_x, pic_y);
}

/* the shader compiler's errors, in the log (vitaGL's own build says nothing of them) */
static void shark_log(const char* msg, shark_log_level level, int line) {
    if (level != SHARK_LOG_INFO) {
        host_log("shader compiler %s (line %d): %s", level == SHARK_LOG_ERROR ? "error" : "warning", line, msg);
    }
}

/* the memory left: the system's for the game's threads and modules, newlib's heap, vitaGL's pools */
static void memory_line(void) {
    SceKernelFreeMemorySizeInfo info;
    struct mallinfo m = mallinfo();
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    sceKernelGetFreeMemorySize(&info);
    host_log("memory: system free %u KB; heap in use %u KB of %u; vitaGL RAM %u KB, CDRAM %u KB free",
             (unsigned)info.size_user >> 10, (unsigned)m.uordblks >> 10, (unsigned)m.arena >> 10,
             (unsigned)(vglMemFree(VGL_MEM_RAM) >> 10), (unsigned)(vglMemFree(VGL_MEM_VRAM) >> 10));
}

/* vitaGL copies what the compiler gives without a look, so a shader that fails stops the program: this says why
   first (port/CMakeLists.txt wraps it), with the shader's source */
SceGxmProgram* __real_shark_compile_shader_extended(const char* src, uint32_t* size, shark_type type, shark_opt opt,
                                                     int32_t fastmath, int32_t fastprecision, int32_t fastint);
static volatile uint32_t compiles, compile_us;  /* the shader compiler's calls and time, for the slow frames' lines */

SceGxmProgram* __wrap_shark_compile_shader_extended(const char* src, uint32_t* size, shark_type type, shark_opt opt,
                                                     int32_t fastmath, int32_t fastprecision, int32_t fastint) {
    uint64_t t0 = sceKernelGetProcessTimeWide();
    SceGxmProgram* p = __real_shark_compile_shader_extended(src, size, type, opt, fastmath, fastprecision, fastint);
    compiles++;
    compile_us += (uint32_t)(sceKernelGetProcessTimeWide() - t0);
    if (p == NULL) {
        host_log("a %s shader did not compile:", type == SHARK_VERTEX_SHADER ? "vertex" : "fragment");
        memory_line();
        host_log("%.3000s", src != NULL ? src : "(no source)");
    }
    return p;
}

static void video_init(void) {
    /* vitaGL's pools from the CDRAM and what the heap leaves, 24 MB of the game's memory kept: the threads' stacks,
       and Sony's shader compiler, which vitaGL loads each time a new shader is needed */
    vglInitExtended(0, VITA_SCREEN_W, VITA_SCREEN_H, 24 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
    vglWaitVblankStart(GL_TRUE);
    shark_install_log_cb(shark_log);
    host_log("vitaGL: free RAM %u KB, CDRAM %u KB", (unsigned)(vglMemFree(VGL_MEM_RAM) >> 10),
             (unsigned)(vglMemFree(VGL_MEM_VRAM) >> 10));
    /* nothing drawn or cleared yet: vitaGL's splash stays up through the loading, and fades out (its own second)
       at the first frame's clear */
    /* nogap, nohint, cfog, respec, vfog2, vfog: round vitaGL's fixed function; merge and deep=2 (only the deepest
       translucent triangles cut): fewer draws and triangles (port/render/rd_gl1.c) */
    rd_gl1_options(getenv("CVS2_GL1") != NULL ? getenv("CVS2_GL1") : "pool nogap nohint mergeall zmerge vbo afog cfog respec deep=2 vfog2 vfog");
    gl_lists = getenv("CVS2_SOFT") == NULL || atoi(getenv("CVS2_SOFT")) == 0 ? rd_gl1_init(vglGetProcAddress) : 0;
    host_log("renderer: %s", gl_lists ? "rd_gl1 on vitaGL" : "rd_soft (rd_gl1 could not start: the line above says why)");
    memory_line();
}

/* the ground behind the picture: a 960x544 PNG, ux0:data/cvs2/border.png if there is one, else the VPK's (the game's
   own transition, its yellow diamonds carried on into the borders: port/tools/art.py vita-border); none with
   pillars = off in cvs2.cfg */
static uint32_t* border_px;
static int border_fresh;

static void border_load(void) {
    static const char* const paths[] = { VITA_DATA_DIR "border.png", "app0:border.png" };
    const char* v = config_get("pillars");
    size_t i;
    if (v != NULL && strcmp(v, "off") == 0) {
        return;
    }
    for (i = 0; i < sizeof paths / sizeof *paths && border_px == NULL; i++) {
        png_image im;
        memset(&im, 0, sizeof im);
        im.version = PNG_IMAGE_VERSION;
        if (!png_image_begin_read_from_file(&im, paths[i])) {
            continue;
        }
        im.format = PNG_FORMAT_BGRA;    /* ARGB words, as the frames are */
        if (im.width != VITA_SCREEN_W || im.height != VITA_SCREEN_H) {
            host_log("border: %s is %ux%u, not %dx%d", paths[i], (unsigned)im.width, (unsigned)im.height,
                     VITA_SCREEN_W, VITA_SCREEN_H);
            png_image_free(&im);
            continue;
        }
        border_px = malloc(PNG_IMAGE_SIZE(im));
        if (border_px == NULL || !png_image_finish_read(&im, NULL, border_px, 0, NULL)) {
            host_log("border: %s could not be read", paths[i]);
            free(border_px);
            border_px = NULL;
            png_image_free(&im);
            continue;
        }
        border_fresh = 1;
        host_log("border: %s", paths[i]);
    }
}

/* the ground behind the picture (or black), then the picture drawn in its place */
static void frame_begin(void) {
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, VITA_SCREEN_W, VITA_SCREEN_H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (gl_lists && border_px != NULL) {
        rd_gl1_screen(border_px, VITA_SCREEN_W, VITA_SCREEN_H, border_fresh);
        border_fresh = 0;
    }
}

/* a picture made on the CPU: rd_gl1's own quad when it runs, else a texture of vitaGL's drawn by hand */
static void show_picture(const uint32_t* argb) {
    static GLuint tex;
    static uint32_t* rgba;
    int i;
    if (gl_lists) {
        rd_gl1_show(argb);
        return;
    }
    if (rgba == NULL && (rgba = malloc(RD_WIDTH * RD_HEIGHT * 4)) == NULL) {
        return;
    }
    for (i = 0; i < RD_WIDTH * RD_HEIGHT; i++) {
        uint32_t c = argb[i];
        rgba[i] = 0xFF000000u | (c & 0x0000FF00u) | (c >> 16 & 0xFFu) | (c & 0xFFu) << 16;
    }
    if (tex == 0) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, RD_WIDTH, RD_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    } else {
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, RD_WIDTH, RD_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    }
    glViewport(0, 0, VITA_SCREEN_W, VITA_SCREEN_H);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, VITA_SCREEN_W, VITA_SCREEN_H, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0), glVertex2f((float)pic_x, (float)pic_y);
    glTexCoord2f(1, 0), glVertex2f((float)(pic_x + pic_w), (float)pic_y);
    glTexCoord2f(1, 1), glVertex2f((float)(pic_x + pic_w), (float)(pic_y + pic_h));
    glTexCoord2f(0, 1), glVertex2f((float)pic_x, (float)(pic_y + pic_h));
    glEnd();
}

/* ---- each part's time a frame, in the log every CVS2_STATS frames (600 unless set; 0 for none) ---- */

/* game: the game's frame; wait: this thread waiting for the drawing to take the frame; draw and swap: the drawing's
   (on its own thread when piped); sound: handing the frame's sound over; frame: from frame to frame */
enum { T_GAME, T_WAIT, T_DRAW, T_SWAP, T_SOUND, T_FRAME, T_SPANS };
static const char* const span_names[T_SPANS] = { "game", "wait", "draw", "swap", "sound", "frame" };
static uint64_t span_sum[T_SPANS], span_most[T_SPANS];
static unsigned stat_every = 600, stat_frames;
static RD_GL1_STATS gl_sum;

static void span_add(int i, uint64_t us) {
    span_sum[i] += us;
    span_most[i] = us > span_most[i] ? us : span_most[i];
}

static void stats_frame(void) {
    char line[400];
    int i, n;
    if (stat_every == 0 || ++stat_frames < stat_every) {
        return;
    }
    n = snprintf(line, sizeof line, "frames %u-%u:", presented - stat_frames + 1, presented);
    for (i = 0; i < T_SPANS; i++) {
        n += snprintf(line + n, sizeof line - (size_t)n, " %s %.2f (%.2f)", span_names[i],
                      span_sum[i] / 1000.0 / stat_frames, span_most[i] / 1000.0);
    }
    snprintf(line + n, sizeof line - (size_t)n, " ms, %.1f fps", span_sum[T_FRAME] > 0 ? stat_frames * 1e6 / span_sum[T_FRAME] : 0.0);
    host_log("%s", line);
    if (gl_lists) {
        host_log("gl: build %.2f draw %.2f ms, %.1f uploads (%.0f KB) %.0f batches %.0f tris a frame",
                 gl_sum.us_build / 1000.0 / stat_frames, gl_sum.us_draw / 1000.0 / stat_frames,
                 (double)gl_sum.uploads / stat_frames, gl_sum.upload_bytes / 1024.0 / stat_frames,
                 (double)gl_sum.batches / stat_frames, (double)gl_sum.tris / stat_frames);
        host_log("gl: scan %.2f, opaque and punch %.2f, translucent %.2f, its groups %.2f ms; draws %.0f opaque, %.0f punch, "
                 "%.0f translucent, %.0f textures bound; groups parted %.0f where met, %.0f by offset, %.0f by fog a frame",
                 gl_sum.us_scan / 1000.0 / stat_frames, gl_sum.us_lists / 1000.0 / stat_frames,
                 gl_sum.us_trans / 1000.0 / stat_frames, gl_sum.us_flush / 1000.0 / stat_frames,
                 (double)gl_sum.list_batches[0] / stat_frames, (double)gl_sum.list_batches[1] / stat_frames,
                 (double)gl_sum.list_batches[2] / stat_frames, (double)gl_sum.binds / stat_frames,
                 (double)gl_sum.split_met / stat_frames, (double)gl_sum.split_param / stat_frames,
                 (double)gl_sum.split_fog / stat_frames);
    }
    memory_line();
    memset(&gl_sum, 0, sizeof gl_sum);
    memset(span_sum, 0, sizeof span_sum);
    memset(span_most, 0, sizeof span_most);
    stat_frames = 0;
}

/* ---- the frame ---- */

/* on the game's thread, in nlWaitVSync: drawn on this one once the game has handed back the turn */
void host_present(void) {
    frame_due = 1;
}

static void gl_stats_add(void) {
    gl_sum.us_build += rd_gl1_stats.us_build, gl_sum.us_draw += rd_gl1_stats.us_draw;
    gl_sum.uploads += rd_gl1_stats.uploads, gl_sum.upload_bytes += rd_gl1_stats.upload_bytes;
    gl_sum.batches += rd_gl1_stats.batches, gl_sum.tris += rd_gl1_stats.tris;
    gl_sum.us_scan += rd_gl1_stats.us_scan, gl_sum.us_lists += rd_gl1_stats.us_lists;
    gl_sum.us_trans += rd_gl1_stats.us_trans, gl_sum.us_flush += rd_gl1_stats.us_flush;
    gl_sum.list_batches[0] += rd_gl1_stats.list_batches[0], gl_sum.list_batches[1] += rd_gl1_stats.list_batches[1];
    gl_sum.list_batches[2] += rd_gl1_stats.list_batches[2], gl_sum.binds += rd_gl1_stats.binds;
    gl_sum.split_met += rd_gl1_stats.split_met, gl_sum.split_param += rd_gl1_stats.split_param;
    gl_sum.split_fog += rd_gl1_stats.split_fog;
}

/* ---- the drawing thread: frame n drawn on core 1 while the game makes frame n + 1 (as the MiSTer's CVS2_PIPE) ---- */

static int piped;
static SceUID draw_tid = -1;
static VITA_SYNC pipe_sync;          /* has_work, reading, pipe_quit, work and the drawing's times */
static int has_work, reading, pipe_quit;
static struct {
    RD_FRAME* f;
    int picture;            /* a picture made on the CPU (the test program's text) rather than the lists */
} work;
static RD_FRAME* frames[2];
static uint32_t* picture;
/* what the drawing reads but the game changes, as it was at the hand-off */
static uint32_t pal_copy[1024], pal_serial;
static int have_pal;
static RD_FOG fog_copy;
static RD_TEXTURE texs[NL_MAX_TEX];     /* a state's texture, at one place a texture whatever the frame */
static unsigned texs_frame[NL_MAX_TEX];
static uint32_t draw_us, swap_us;       /* the drawing's last frame, under pipe_sync */

static int draw_main(SceSize args, void* argp) {
    (void)args, (void)argp;
    for (;;) {
        RD_FRAME* f;
        int pic;
        uint64_t t0, t1;
        uint32_t c0, cu0;
        vita_lock(&pipe_sync);
        while (!has_work && !pipe_quit) {
            vita_wait(&pipe_sync);
        }
        if (!has_work) {
            vita_unlock(&pipe_sync);
            break;
        }
        f = work.f, pic = work.picture;
        has_work = 0;
        reading = 1;
        vita_unlock(&pipe_sync);
        t0 = now_us();
        c0 = compiles, cu0 = compile_us;
        frame_begin();
        if (pic) {
            show_picture(picture);
        } else {
            rd_gl1_draw_frame(f, pal_copy, &fog_copy);
        }
        t1 = now_us();
        if (t1 - t0 > 33000 && stat_every != 0) {
            /* a frame that held the drawing past two vblanks: what it did */
            host_log("slow draw %u: %.1f ms, %d batches %d tris, %d uploads (%u KB), %u shaders compiled (%.1f ms); "
                     "scan %.1f, opaque and punch %.1f, translucent %.1f (%d tris, %d parts), its groups %.1f ms; draws %d %d %d, "
                     "%d binds, parted %d met %d offset %d fog",
                     presented, (t1 - t0) / 1000.0, rd_gl1_stats.batches, rd_gl1_stats.tris, rd_gl1_stats.uploads,
                     (unsigned)(rd_gl1_stats.upload_bytes >> 10), (unsigned)(compiles - c0),
                     (compile_us - cu0) / 1000.0, rd_gl1_stats.us_scan / 1000.0, rd_gl1_stats.us_lists / 1000.0,
                     rd_gl1_stats.us_trans / 1000.0, rd_gl1_stats.trans_tris, rd_gl1_stats.parts,
                     rd_gl1_stats.us_flush / 1000.0, rd_gl1_stats.list_batches[0], rd_gl1_stats.list_batches[1],
                     rd_gl1_stats.list_batches[2], rd_gl1_stats.binds, rd_gl1_stats.split_met, rd_gl1_stats.split_param,
                     rd_gl1_stats.split_fog);
        }
        vita_lock(&pipe_sync);
        if (!pic) {
            gl_stats_add();
        }
        draw_us = (uint32_t)(t1 - t0);
        reading = 0;
        vita_wake_all(&pipe_sync);
        vita_unlock(&pipe_sync);
        vglSwapBuffers(GL_FALSE);       /* at the next vertical blank: the drawing, and so the game, paced by it */
        vita_lock(&pipe_sync);
        swap_us = (uint32_t)(now_us() - t1);
        vita_unlock(&pipe_sync);
    }
    return 0;
}

/* until the drawing has taken the last frame handed over and finished reading it */
static void pipe_idle(void) {
    if (!piped) {
        return;
    }
    vita_lock(&pipe_sync);
    while (has_work || reading) {
        vita_wait(&pipe_sync);
    }
    vita_unlock(&pipe_sync);
}

static void pipe_start(void) {
    if (!gl_lists || (getenv("CVS2_PIPE") != NULL && atoi(getenv("CVS2_PIPE")) == 0)) {
        return;
    }
    if (!vita_sync_init(&pipe_sync, "cvs2 pipe")) {
        host_log("gl: no lock for the drawing thread: drawn on the game's core");
        return;
    }
    frames[0] = rd_frame;
    frames[1] = calloc(1, sizeof *frames[1]);
    picture = malloc(RD_WIDTH * RD_HEIGHT * sizeof *picture);
    draw_tid = sceKernelCreateThread("cvs2 draw", draw_main, 0x10000100, 0x40000, 0, SCE_KERNEL_CPU_MASK_USER_1, NULL);
    if (frames[1] == NULL || picture == NULL || draw_tid < 0 || sceKernelStartThread(draw_tid, 0, NULL) < 0) {
        host_log("gl: no drawing thread (%08x): drawn on the game's core", (unsigned)draw_tid);
        free(frames[1]);
        free(picture);
        frames[1] = NULL;
        return;
    }
    piped = 1;
    nl_tex_fresh = 1;       /* a texture's reload gets new memory: the drawing may still read the old */
    host_log("gl: drawn on core 1, a frame behind, while the game makes the next frame on core 0");
}

/* the drawing stopped, and this thread draws again (the stop screens) */
static void pipe_stop(void) {
    if (!piped) {
        return;
    }
    pipe_idle();
    vita_lock(&pipe_sync);
    pipe_quit = 1;
    vita_wake_all(&pipe_sync);
    vita_unlock(&pipe_sync);
    sceKernelWaitThreadEnd(draw_tid, NULL, NULL);
    sceKernelDeleteThread(draw_tid);
    piped = 0;
}

/* the frame's states' textures, the palette and the fog as they are now, for the drawing to read */
static void take(RD_FRAME* f, unsigned frame) {
    int i;
    for (i = 0; i < f->nstates; i++) {
        RD_STATE* st = &f->states[i];
        size_t k;
        if (st->tex == NULL) {
            continue;
        }
        k = (size_t)((const NL_TEX*)st->tex - nl_tex);
        if (k >= NL_MAX_TEX) {
            continue;
        }
        if (texs_frame[k] != frame) {
            texs[k] = nl_tex[k].tex;
            texs_frame[k] = frame;
        }
        st->tex = &texs[k];
    }
    if (!have_pal || pal_serial != rd_palette_serial) {
        memcpy(pal_copy, rd_palette, sizeof pal_copy);
        pal_serial = rd_palette_serial;
        have_pal = 1;
    }
    fog_copy = rd_fog;
}

/* the frame handed to the drawing once it has taken the last; the game fills the other one meanwhile */
static void hand(int pic) {
    RD_FRAME* f = rd_frame;
    uint64_t t0 = now_us();
    pipe_idle();
    span_add(T_WAIT, now_us() - t0);
    if (pic) {
        memcpy(picture, frame, RD_WIDTH * RD_HEIGHT * sizeof *picture);
    } else {
        take(f, presented);
    }
    vita_lock(&pipe_sync);
    work.f = f, work.picture = pic;
    has_work = 1;
    span_add(T_DRAW, draw_us);
    span_add(T_SWAP, swap_us);
    vita_wake_all(&pipe_sync);
    vita_unlock(&pipe_sync);
    rd_frame = f == frames[0] ? frames[1] : frames[0];
    memcpy(rd_frame->background, f->background, sizeof rd_frame->background);   /* it lasts from frame to frame */
    rd_begin_frame();
}

static void present(void) {
    uint64_t start = now_us(), drawn;
    frame_due = 0;
    presented++;
    if (piped) {
        if (nl_print_chars() > 0) {
            /* the arcade's test program's text (nlPrintf), drawn by rd_soft */
            rd_end_frame(frame, RD_WIDTH);
            nl_print_draw(frame, RD_WIDTH);
            hand(1);
        } else {
            hand(0);
        }
        return;
    }
    frame_begin();
    if (nl_print_chars() > 0 || !gl_lists) {
        /* the arcade's test program's text (nlPrintf), or no GPU lists: rd_soft's picture */
        rd_end_frame(frame, RD_WIDTH);
        nl_print_draw(frame, RD_WIDTH);
        show_picture(frame);
    } else {
        rd_gl1_end_frame();
        gl_stats_add();
    }
    rd_begin_frame();
    drawn = now_us();
    span_add(T_DRAW, drawn - start);
    vglSwapBuffers(GL_FALSE);       /* at the next vertical blank */
    span_add(T_SWAP, now_us() - drawn);
}

/* ---- the pad ---- */

/* the arcade's test button, after a jump to or from the test program ignored until it is let go */
static int test_release;

/* SELECT alone is the coin, on its release; with TRIANGLE it is the arcade's test button, with START held, the way
   out */
static uint32_t pad_bits(const SceCtrlData* p, int* coin, int* test, int first) {
    static int select_used[2], select_was[2];
    int side = first ? 0 : 1;
    uint32_t b = p->buttons, bits = 0;
    int select = (b & SCE_CTRL_SELECT) != 0;
    if (select && (b & ~(uint32_t)SCE_CTRL_SELECT & (SCE_CTRL_TRIANGLE | SCE_CTRL_START))) {
        select_used[side] = 1;
        if (b & SCE_CTRL_TRIANGLE) {
            *test = 1;
        }
        b &= ~(uint32_t)SCE_CTRL_TRIANGLE;
    }
    if (!select && select_was[side]) {
        if (!select_used[side]) {
            *coin = 1;
        }
        select_used[side] = 0;
    }
    select_was[side] = select;
    if (b & SCE_CTRL_UP || p->ly < 64) bits |= JVS_UP;
    if (b & SCE_CTRL_DOWN || p->ly > 192) bits |= JVS_DOWN;
    if (b & SCE_CTRL_LEFT || p->lx < 64) bits |= JVS_LEFT;
    if (b & SCE_CTRL_RIGHT || p->lx > 192) bits |= JVS_RIGHT;
    if (b & SCE_CTRL_SQUARE) bits |= JVS_B1;
    if (b & SCE_CTRL_TRIANGLE) bits |= JVS_B2;
    if (b & (SCE_CTRL_LTRIGGER | SCE_CTRL_L1)) bits |= JVS_B3;     /* the Vita's L, a PS TV pad's L2 or L1 */
    if (b & SCE_CTRL_CROSS) bits |= JVS_B4;
    if (b & SCE_CTRL_CIRCLE) bits |= JVS_B5;
    if (b & (SCE_CTRL_RTRIGGER | SCE_CTRL_R1)) bits |= JVS_B6;
    if (b & SCE_CTRL_START && !select) bits |= JVS_START;
    return bits;
}

/* a PS TV's paired pad in port 1 (player 1's) or 2 (player 2's): a DualShock 3 or 4 there. The ports' types read
   again each second, as a pad is paired or let go */
static int paired(int port) {
    static SceCtrlPortInfo info;
    static unsigned asked = ~0u;
    if (asked == ~0u || presented - asked >= 60) {
        memset(&info, 0, sizeof info);
        sceCtrlGetControllerPortInfo(&info);
        asked = presented;
    }
    return port > 0 && port < 5 && (info.port[port] == SCE_CTRL_TYPE_DS3 || info.port[port] == SCE_CTRL_TYPE_DS4);
}

/* the Dreamcast's vibration pack (dc_shinobi.c), as a PS TV pad's motors: power 1 to 7, 0 stops them (the Vita itself
   has none) */
void host_vibrate(int pad, int power) {
    SceCtrlActuator a;
    if (!paired(pad + 1)) {
        return;
    }
    memset(&a, 0, sizeof a);
    a.large = (unsigned char)(power * 255 / 7);
    a.small = (unsigned char)(power * 255 / 14);
    sceCtrlSetActuator(pad + 1, &a);
}

static void read_input(void) {
    SceCtrlData p, e;
    int coin = 0, test = 0;
    memset(&input, 0, sizeof input);
    memset(&p, 0, sizeof p);
    p.lx = p.ly = 128;
    if (sceCtrlPeekBufferPositive(0, &p, 1) >= 0) {
        /* a PS TV's first pad as the extended call reads it too: the plain one gives its L1 and R1 as the Vita's L
           and R, but not its L2 and R2 */
        memset(&e, 0, sizeof e);
        if (paired(1) && sceCtrlPeekBufferPositiveExt2(1, &e, 1) >= 0) {
            p.buttons |= e.buttons;
        }
        input.player[0] = pad_bits(&p, &coin, &test, 1);
    }
    /* a PS TV's second pad, player 2: its sticks too, as the extended calls' analog sampling is on (vita_sys.c) */
    memset(&p, 0, sizeof p);
    p.lx = p.ly = 128;
    if (paired(2) && sceCtrlPeekBufferPositiveExt2(2, &p, 1) >= 0) {
        input.player[1] = pad_bits(&p, &coin, &test, 0);
    }
    input.coin = coin;
    input.test = test;
    input_opposites(&input);
    if (test_release) {
        test_release = input.test;
        input.test = 0;
    }
}

/* the moves of the screens before the game: left, right, OK (CROSS or START), back (CIRCLE) */
enum { NAV_NONE, NAV_LEFT, NAV_RIGHT, NAV_OK, NAV_BACK };

static int nav_read(void) {
    static uint32_t was = ~0u;
    SceCtrlData p;
    uint32_t now, pressed;
    memset(&p, 0, sizeof p);
    sceCtrlPeekBufferPositive(0, &p, 1);
    now = p.buttons;
    pressed = was == ~0u ? 0 : now & ~was;      /* what was held as the screen opened is not a press */
    was = now;
    if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_UP)) return NAV_LEFT;
    if (pressed & (SCE_CTRL_RIGHT | SCE_CTRL_DOWN)) return NAV_RIGHT;
    if (pressed & (SCE_CTRL_CROSS | SCE_CTRL_START)) return NAV_OK;
    if (pressed & SCE_CTRL_CIRCLE) return NAV_BACK;
    return NAV_NONE;
}

/* ---- the screens before the game: which version, what data is missing, why the game stops (as main_sdl.c's) ---- */

static int screen_font;

static void screen_plot(void* to, int x, int y, uint32_t rgb, int alpha) {
    uint32_t* p;
    (void)to;
    if (x < 0 || y < 0 || x >= RD_WIDTH || y >= RD_HEIGHT) {
        return;
    }
    p = &frame[y * RD_WIDTH + x];
    if (alpha < 255) {
        uint32_t out = 0;
        int k;
        for (k = 0; k < 24; k += 8) {
            int a = (int)(*p >> k & 255), b = (int)(rgb >> k & 255);
            out |= (uint32_t)(a + (b - a) * alpha / 255) << k;
        }
        rgb = out;
    }
    *p = 0xFF000000u | rgb;
}

static int screen_small;
#define SCREEN_SIZE (screen_small ? 11 : 16)
#define SCREEN_LINE (screen_small ? 14 : 22)

static int screen_text_width(const char* s) {
    return screen_font ? front_text_width(s, SCREEN_SIZE) : (int)strlen(s) * (screen_small ? 6 : 12);
}

static void screen_text(int x, int y, const char* s, uint32_t rgb) {
    char line[256], *c;
    snprintf(line, sizeof line, "%s", s);
    for (c = line; *c != 0; c++) {
        *c = *c == '\\' ? '/' : *c;     /* the game's font has a heart there */
    }
    if (screen_font) {
        front_text(screen_plot, NULL, x, y, line, rgb, SCREEN_SIZE, 0);
    } else {
        menu_text(frame, RD_WIDTH, RD_HEIGHT, x, y + 1, line, 0xFF000000u | rgb, screen_small ? 1 : 2);
    }
}

static void screen_centred(int y, const char* s, uint32_t rgb) {
    screen_text((RD_WIDTH - screen_text_width(s)) / 2, y, s, rgb);
}

static int screen_wrapped(int x, int y, int w, const char* text, uint32_t rgb, int draw) {
    char line[256];
    while (*text != 0) {
        int n = 0, fit = 0, space = 0;
        while (text[n] != 0 && text[n] != '\n' && n < (int)sizeof line - 1) {
            memcpy(line, text, (size_t)n + 1);
            line[n + 1] = 0;
            if (screen_text_width(line) > w) {
                break;
            }
            n++;
            fit = n;
            space = text[n - 1] == ' ' ? n : space;
        }
        if (text[n] != 0 && text[n] != '\n' && space > 0) {
            fit = space;
        }
        fit = fit > 0 ? fit : 1;
        snprintf(line, sizeof line, "%.*s", fit, text);
        if (draw) {
            screen_text(x, y, line, rgb);
        }
        y += SCREEN_LINE;
        text += fit;
        while (*text == ' ') {
            text++;
        }
        if (*text == '\n') {
            y += text[1] == '\n' ? SCREEN_LINE / 2 : 0;
            text += text[1] == '\n' ? 2 : 1;
        }
    }
    return y;
}

static int screen_back(const char* text, int below) {
    int y = 160, bottom = y, logo = 1, limit = RD_HEIGHT - 52 - below;
    front_background(screen_plot, NULL, 0, 0, RD_WIDTH, RD_HEIGHT, 0, 0);
    while (*text == '\n') {
        text++;
    }
    screen_small = 0;
    if (*text != 0 && (bottom = screen_wrapped(56, y, RD_WIDTH - 112, text, 0xFFFFFF, 0)) > limit) {
        logo = 0;
        bottom += 24 - y;
        y = 24;
        if (bottom > limit) {
            screen_small = 1;
            bottom = screen_wrapped(56, y, RD_WIDTH - 112, text, 0xFFFFFF, 0);
        }
    }
    if (logo) {
        front_logo(screen_plot, NULL, (RD_WIDTH - front_logo_width(120)) / 2, 14, 120);
    }
    if (*text == 0) {
        return y;
    }
    front_shade(screen_plot, NULL, 40, y - 10, RD_WIDTH - 80, bottom - y + 12);
    y = screen_wrapped(56, y, RD_WIDTH - 112, text, 0xFFFFFF, 1) + 2;
    screen_small = 0;
    return y;
}

static void screen_hint(const char* s) {
    int w = screen_text_width(s);
    front_shade(screen_plot, NULL, (RD_WIDTH - w) / 2 - 10, RD_HEIGHT - 42, w + 20, SCREEN_LINE + 8);
    screen_centred(RD_HEIGHT - 36, s, 0xC0C8D8);
}

static void screen_show(void) {
    frame_begin();
    show_picture(frame);
    vglSwapBuffers(GL_FALSE);
}

static void screen_start(void) {
    if (!screen_font) {
        screen_font = front_font_load();
    }
    set_scaling();
}

/* both versions found: which to play, 0 the arcade, 1 the Dreamcast, -1 to quit (start.c) */
int sdl_ask(const char* text) {
    static const char* const name[2] = { "ARCADE", "DREAMCAST" };
    static const char* const note[2] = { "NAOMI", "Japanese disc" };
    static const uint32_t diamond[2] = { FRONT_RED, FRONT_BLUE };
    enum { BOX_W = 240, BOX_H = 64, GAP = 32, BOX_X = (RD_WIDTH - 2 * BOX_W - GAP) / 2 };
    int chosen = 0;
    (void)text;
    screen_start();
    for (;;) {
        int i, nav, y = screen_back("Both versions' data is here. Which do you want to play? cvs2.cfg keeps the choice "
                                    "(mode =).", 100), box_y = y + 18;
        for (i = 0; i < 2; i++) {
            int x = BOX_X + i * (BOX_W + GAP), on = i == chosen;
            front_box(screen_plot, NULL, x, box_y, BOX_W, BOX_H, 0, on ? FRONT_YELLOW : 0x484058, 3);
            front_diamond(screen_plot, NULL, x + 26, box_y + BOX_H / 2, 12, diamond[i]);
            screen_text(x + 50, box_y + 10, name[i], on ? FRONT_YELLOW : 0x8088A0);
            screen_text(x + 50, box_y + 36, note[i], on ? 0xFFFFFF : 0x8088A0);
        }
        screen_hint("CROSS: PLAY      CIRCLE: QUIT");
        screen_show();
        nav = nav_read();
        if (nav == NAV_LEFT || nav == NAV_RIGHT) {
            chosen = nav == NAV_LEFT ? 0 : 1;
        } else if (nav == NAV_OK) {
            return chosen;
        } else if (nav == NAV_BACK) {
            return -1;
        }
    }
}

/* the English patch's install (start.c): what it is doing and how far, drawn by this thread before the drawing's
   starts */
void vita_progress(const char* text, uint32_t done, uint32_t total) {
    char line[700];
    snprintf(line, sizeof line, "%s\n\n%u%%", text, (unsigned)(total > 0 ? (uint64_t)done * 100 / total : 0));
    screen_start();
    screen_back(line, 0);
    screen_show();
}

/* and what went wrong, until a button; the game then starts */
void vita_tell(const char* text) {
    host_log("%s", text);
    screen_start();
    for (;;) {
        screen_back(text, 0);
        screen_hint("PRESS CROSS TO GO ON");
        screen_show();
        if (nav_read() == NAV_OK) {
            return;
        }
    }
}

/* why the game stops, until a button */
void sdl_stop(const char* text) {
    host_log("%s", text);
    pipe_stop();
    screen_start();
    for (;;) {
        screen_back(text, 0);
        screen_hint("PRESS CROSS TO QUIT");
        screen_show();
        if (nav_read() != NAV_NONE) {
            return;
        }
    }
}

/* what data is missing, until CROSS finds it (1) or CIRCLE quits (0) */
static int missing_screen(int argc, char** argv) {
    if (pick_message()[0] == 0) {
        return 0;
    }
    screen_start();
    for (;;) {
        int nav;
        screen_back(pick_message(), 0);
        screen_hint("CROSS: LOOK AGAIN      CIRCLE: QUIT");
        screen_show();
        nav = nav_read();
        if (nav == NAV_BACK) {
            return 0;
        }
        if (nav == NAV_OK) {
            if (pick_game(argc, argv)) {
                return 1;
            }
            if (pick_message()[0] == 0) {
                return 0;
            }
        }
    }
}

void* host_try_malloc(size_t bytes) {
    return malloc(bytes);
}

void* host_try_calloc(size_t n, size_t size) {
    return calloc(n, size);
}

void host_out_of_memory(const char* what, size_t bytes) {
    char text[200];
    snprintf(text, sizeof text, "Out of memory: %s of %lu bytes failed.", what, (unsigned long)bytes);
    host_log("stopped: %s", text);
    sdl_save_flush();
    sdl_stop(text);
    sceKernelExitProcess(1);
}

static void not_started(void) {
    if (pick_why() != PICK_BAD_DISC) {
        sdl_stop("The game could not start: ux0:data/cvs2/cvs2.log says why.");
    }
}

int main(int argc, char** argv) {
    long frames_left;
    int quit = 0;
    uint64_t frame_start = 0;
    vita_start();       /* the data folder, the log, env.txt's switches, the clocks */
    /* this thread and the game's take turns on core 0; the drawing has core 1, the sound core 2 */
    sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0);
    frames_left = getenv("CVS2_FRAMES") ? atol(getenv("CVS2_FRAMES")) : -1;
    if (getenv("CVS2_STATS") != NULL) {
        stat_every = (unsigned)atoi(getenv("CVS2_STATS"));
    }
    if (!naomi_map_ram()) {
        host_log("the game's main RAM is not where it can be used");
        return 1;
    }
    host_divzero_install();
    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        host_log("SDL_Init: %s", SDL_GetError());
    }
    video_init();
    if (!pick_game(argc, argv) && !missing_screen(argc, argv)) {
        sceKernelExitProcess(0);
        return 1;
    }
    start_english();                /* the Dreamcast in English, with the patch's .dcp there (start.c) */
    rd_quality(config_get("render"));
    nl_tex_later = gl_lists;        /* rd_gl1 uploads a texture at its first draw */
    set_scaling();
    border_load();                  /* after cvs2.cfg is read (pillars =) */
    vita_audio_open();
    pipe_start();
    host_keep_start();
    rd_begin_frame();
    if (!start_game()) {
        not_started();
        sceKernelExitProcess(0);
        return 1;
    }
    while (!quit) {
        uint64_t start, ran, sounded;
        quit |= vita_quit_held();     /* SELECT + START held */
        read_input();
        start = now_us();
        naomi_run_frame();
        ran = now_us();
        span_add(T_GAME, ran - start);
        if (frame_due) {
            present();
        }
        sounded = now_us();
        vita_audio_frame();
        span_add(T_SOUND, now_us() - sounded);
        /* the arcade's test program, or the game again after it: the host's layers and the programs as they started */
        if (naomi_jump() != NULL) {
            const HOST_PROGRAM* next = naomi_jump();
            host_log("frame %u: %s", presented, next->test ? "the test program" : "the game again");
            sdl_save_flush();
            vita_audio_idle();
            pipe_idle();        /* the drawing reads nothing of the layers the restart puts back */
            host_restart();
            set_scaling();
            rd_quality(config_get("render"));
            rd_begin_frame();
            host_keep_program(next);
            if (!naomi_init(next, game_path())) {
                not_started();
                break;
            }
            test_release = 1;
            frame_start = 0;
        }
        if (frame_start != 0) {
            span_add(T_FRAME, start - frame_start);
        }
        frame_start = start;
        stats_frame();
        if (frames_left > 0 && --frames_left == 0) {
            quit = 1;
        }
    }
    host_vibrate(0, 0);
    host_vibrate(1, 0);
    pipe_stop();
    sdl_save_flush();
    vita_audio_close();
    snd_close();
    host_stub_report();
    sceKernelExitProcess(0);
    return 0;
}
