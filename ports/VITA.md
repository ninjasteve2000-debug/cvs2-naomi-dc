# Capcom vs. SNK 2 on the PS Vita

The Japanese Dreamcast version (*Millionaire Fighting 2001*), with its home menus, training, survival, replays and
edits. No game data comes with it: you need the Japanese Dreamcast disc. (The arcade versions the other ports play
are left out of the Vita's: the Dreamcast's is the fuller game.)

It is made for a Vita or PS TV with HENkaku/Enso (any firmware that runs homebrew VPKs). The picture is drawn by
the GPU through vitaGL, which needs Sony's shader compiler on the Vita: `ur0:data/libshacccg.suprx` (most vitaGL
ports ask for it; see the vitaGL README for how to extract it).

## The game's data

    ux0:data/cvs2/
        disc/           the Japanese Dreamcast disc's files, loose (1ST_READ.BIN and the rest, about 790 files in
                        6 folders, 210 MB)
        cvs2.cfg        settings (the PC's, see port/dist/cvs2.cfg; the VPK has a sample, cvs2.cfg.sample)
        env.txt         switches, one NAME=value a line (optional)
        cvs2.log        the last run's log, with each part's time a frame every 600 frames
        boot.txt        the memory left at the start, and stderr.txt what the libraries said
        vmu_save_A1.bin the memory card (a VMU's 128 KB image, as Flycast keeps it)

The files are read loose only: a disc image (CUE/BIN, GDI, ISO, CHD) is not read on the Vita, as one file read in
place loads slower. **cvs2-extract** (`tools/extract`, a small C# program for the PC) takes them from your disc's
image:

    cvs2-extract.exe "Capcom vs. SNK 2 - Millionaire Fighting 2001 (Japan).cue"

(or drop the .cue on it, or run it and answer its two questions). It takes a Redump BIN/CUE, a GDI, or track 3's
BIN or ISO, checks that it is the Japanese disc (T-1249M), and writes the files to `cvs2\disc` beside the image:
copy that `cvs2` folder into `ux0:data/` (VitaShell's USB or FTP). Build it with the .NET 8 SDK:

    dotnet publish tools/extract -c Release -r win-x64 -o build-vita/extract

which makes one `cvs2-extract.exe` that needs no .NET installed (`-r linux-x64` or `osx-arm64` for the others).

Without the disc's files the game says what it needs, how to get it, and where to put it, and looks again on
CROSS. vitaGL's logo stays up while the game loads, and fades out at its first frame.

The LiveArea's update history (the bubble's options, "Update History") is read from
`ux0:patch/CVSK00002/sce_sys/changeinfo/changeinfo.xml`, which installing a VPK does not write: the game copies the
VPK's own there at its start when it is missing or differs (`port/vita/changeinfo.xml.in`). Deleting the bubble
deletes it too. Reaching ux0:patch takes an unsafe app (`vita_create_self ... UNSAFE`), so VitaShell says at the
install that the VPK asks for extended permissions.

## Controls

| Button               |                                   |
|----------------------|-----------------------------------|
| D-pad, left stick    | move                              |
| Square Triangle L    | light, medium, heavy punch        |
| Cross Circle R       | light, medium, heavy kick         |
| START                | start                             |
| SELECT + START, held 2 s | quit                          |

On the Dreamcast, the six buttons are its pad's X Y L A B R, in that order. A PS TV's second pad is player 2.

## Settings

`cvs2.cfg` takes the PC's keys (port/dist/PLAYING.md); on the Vita:

- `scale = fit` (the default) draws the picture at 4:3, 725x544; `integer` at 640x480; `stretch` fills the screen.
- The borders beside the 4:3 picture show the game's own transition, its yellow diamonds carried on from the picture
  (`border.png` in the VPK, made by port/tools/art.py vita-border, lined up with the picture at `scale = fit`). A
  960x544 PNG of your own as `ux0:data/cvs2/border.png` replaces it; `pillars = off` leaves the borders black.
- `sound_limit = off` lets the sound clip as the arcade board's own mix does (on by default, as on the handhelds).
- `unlock = all` opens everything the Dreamcast version has to win: Shin Akuma and God Rugal, the two hidden stages,
  the groove edit mode and its option, each side's settings page, the bosses' code and edited grooves past 4000
  points (the game's own secret_all_open, as its Neo Geo Pocket link opens them). Your memory card saves the opened
  options with the rest of the settings.
- `language = ja` plays in Japanese even with the English patch installed (below); `en`, or no `language`, plays in
  English when it is there.

### English

The game plays in English with Derek Pascarella's English translation patch, release 1.2
(https://github.com/DerekPascarella/Capcomvs.SNK2-EnglishPatchDreamcast/releases/tag/1.2). Download its `.dcp` (the
Universal Dreamcast Patcher file) and put it in `ux0:data/cvs2/disc/` or `ux0:data/cvs2/`; don't patch the disc. At
the next start the game applies the patch to the disc's files, checks each against the patch's own result, and keeps
them in `ux0:data/cvs2/disc/CVS2ENG.PAK` (about 5 MB); a screen shows how far it is. The disc's files stay as they are,
and the `.dcp` can be removed after. The menus, the command lists, the win quotes, the story's lines and the endings
are the patch's; the mode select keeps the network mode as the disc has it (the patch's Bonus Mode is not taken). The
patch is for the Japanese disc, 1.001, as Redump has it: with any other, the game says why and plays in Japanese.
`CVS2_LANG=ja` in env.txt does as `language = ja` does. The log says what was found and used (`english:` lines).
(port/dc/dc_eng.c; the Xbox 360 build doesn't take the patch yet.)

- Your own art: pictures named `icon0.png` (the bubble), `bg.png` (the LiveArea's ground), `startup.png` (its Start
  button) or `border.png` (the edges beside the picture) in `ports/my_art/` take the place of the build's at the next
  build, scaled to fill their size and cut from the middle, and made 8-bit where the Vita needs it
  (`port/tools/my_art.py`, Pillow); `ports/my_art/README.txt` has the sizes.

env.txt switches:

- `CVS2_CLOCK=333` runs the CPU at the Vita's own 333 MHz; the default is 444.
- `CVS2_STATS=n` logs each part's time every n frames (600 by default, 0 for none): the game, the drawing, the wait
  for the vertical blank, the sound, and rd_gl1's uploads, batches and triangles, its phases' times and each list's
  draws.
- `CVS2_SOFT=1` draws with rd_soft instead of the GPU (slow: for comparing pictures).
- `CVS2_PIPE=0` draws on the game's core, after its frame, instead of on core 1 a frame behind.
- `CVS2_SNDTHREAD=0` makes the sound on the game's core, with no frames between the game's during a load.
- `CVS2_GL1=words` sets rd_gl1's options (port/render/rd_gl1.h), replacing the whole set below.

## How it is built

    sh tools/vita/build.sh          (in WSL or Linux, with VitaSDK in $VITASDK, by default /usr/local/vitasdk)

makes `build-vita/cvs2.vpk`. It needs VitaSDK's vitaGL, vitaShaRK and libmathneon packages (vdpm). The front end is
`port/vita/main_vita.c`, with `vita_audio.c` for the sound, and start.c and sdl_save.c from `port/sdl`:

- **The game's RAM.** The game keeps buffers at fixed addresses in its main RAM, which the other ports map at a fixed
  address. A Vita program can map nothing at an address of its own choosing, so the RAM is a section of the eboot's
  data segment, `.cvs2ram`, whose start is `host_vita_ram` (`port/vita/ram.ld.in`), and the build writes every
  address in it as that name plus an offset: `CVS2_RAM_SYMBOL` in the game's `RAM_ADRS` (port_prefix.h) and the
  host's `NAOMI_RAM_BASE` (naomi_host.h), and `gen_host.py --ram-symbol` for the program's data and its address
  words. The names the programs keep in the RAM (`sys_font_thd` and the like) are defined inside that section
  (each program's `host_ram.ld`), not with `--defsym`: vita-elf-create drops relocations to absolute symbols. The
  loader's relocations put them all where it put the section.
- **The game's thread.** The Vita's system calls stop a program whose stack pointer is outside its thread's own
  stack, so the game's coroutine is a thread of its own, handed the turn by semaphores (`port/sys/coro_vita.c`).
  The game asks for its frame in nlWaitVSync and gives back the turn; the main thread hands the frame to the drawing.
- **The cores.** The game's thread and the main thread take turns on core 0; the drawing runs on core 1, a frame
  behind, while the game makes the next frame (two RD_FRAMEs, as the MiSTer's CVS2_PIPE: each frame's textures,
  palette and fog taken as they were at the hand-off); the sound on core 2. The game's C is built at -O2 and the
  drawing's hot files at -O3, as on the MiSTer.
- **The picture.** rd_gl1, the MiSTer's OpenGL 1.4 renderer, draws the frame's lists through vitaGL's fixed function
  (its entry points from vglGetProcAddress), in a 4:3 viewport centred on the screen (`rd_gl1_origin`), with the
  options that work round vitaGL's fixed function: `nogap`, `nohint` (vitaGL takes any perspective hint as
  half-precision texture coordinates), `cfog` (table fog as the fog unit's constant: a texture on vitaGL's second
  unit reads as alpha 1), `vfog`, `vfog2` and `respec` (a texture given new texels whole is made again, as
  vitaGL copies one the GPU may still read before it updates it); `mergeall`, each list (opaque, punch, translucent)
  drawn a group of like triangles at a time where they don't overlap (`merge`: the translucent list alone), and `zmerge`,
  an opaque or punch model's triangles grouped by texture where they overlap too (the depth test orders them); `vbo`,
  each flush's groups sent to the GPU once in a buffer (vitaGL copies a draw's client arrays once an attribute);
  `afog`, the opaque list's fog in its corners' alpha (no group parted by its fog); and `deep=2`, only the translucent triangles twice as far at
  one end as at the other cut at the sprites' depths (rd_gl1's own 1.05 cuts the intro's 3D into thousands of parts).
  `CVS2_GL1=words` in env.txt replaces the whole set.
- **The sound.** The AICA's driver as C (`CVS2_SNDNATIVE=3`), as on the 3DS, the PSP and the MiSTer, each frame's
  made on core 2 while the game makes the next, and played from a ring through sceAudioOut's BGM port at 44.1 kHz
  (`vita_audio.c`, as the 3DS's `ctr_audio.c`). While the game stalls on a load, frames between the game's are
  made there too, with the Dreamcast's ADX music from what the disc's reader has read ahead (dc_adx.c's
  `ADX_EXTRA`, as on the PSP): the music goes on through a load. The disc is read on a thread of its own
  (`port/mister/mister_reader.c`, `GD_READER`).
- **The rest.** The data folder, the log (sceIo, a line at a time), env.txt, the CPU clock and the quit combination
  (`vita_sys.c`); the LiveArea's art is made by `port/tools/art.py` (`vita-icon0`, `vita-bg`, `vita-startup`), and
  the bubble's update history (its options menu) is `port/vita/changeinfo.xml.in`, the port's credits, its
  `app_ver` the VPK's version.

The title ID is `CVSK00002` (`-DCVS2_VITA_TITLEID=`).
