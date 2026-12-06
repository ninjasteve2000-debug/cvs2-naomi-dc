# Capcom vs. SNK 2 (NAOMI and Dreamcast) on PC, Linux, 3DS, PSP and MiSTer, from the decompilation (CVS2_DECOMP: by
# default the folder above, the tree around ports/).
#   cmake -G Ninja -B build -DCMAKE_C_COMPILER=gcc && ninja -C build    (MSYS2 mingw32; -DCVS2_SDL3=OFF: SDL2)
#   sh tools/linux/build.sh VERSION OUTDIR                              (32-bit x86 Linux, in Docker)
#   psp-cmake -G Ninja -B build-psp && ninja -C build-psp               (pspdev: the Dreamcast's EBOOT.PBP)
#   cmake -B build-vita -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake && make -C build-vita
#                                                                       (VitaSDK: cvs2.vpk, arcade and Dreamcast)
cmake_minimum_required(VERSION 3.21)
project(cvs2_ports C)
if(VITA)
    include("${VITASDK}/share/vita.cmake" REQUIRED)
endif()
# the relocatable links (a program's objects, the host's layers); the Xbox 360's toolchain file names its own
if(NOT CVS2_RELOC_LINKER)
    set(CVS2_RELOC_LINKER ${CMAKE_C_COMPILER})
endif()
if(WIN32)
    enable_language(RC)
    set(CVS2_VERSION "dev" CACHE STRING "the version in the executables' Windows version information")
endif()

set(PORT ${CMAKE_SOURCE_DIR}/port)
get_filename_component(DEFAULT_DECOMP ${CMAKE_SOURCE_DIR}/.. ABSOLUTE)
set(CVS2_DECOMP ${DEFAULT_DECOMP} CACHE PATH "the decompilation")
if(NOT EXISTS ${CVS2_DECOMP}/cvs2.sub)
    message(FATAL_ERROR "no decompilation in ${CVS2_DECOMP} (its cvs2.sub): give its folder with -DCVS2_DECOMP=")
endif()
set(GAME ${CVS2_DECOMP})
option(CVS2_SDL3 "the PC front end on SDL3, with the GPU renderer (OFF: SDL2)" ON)
# the MiSTer (DE10-Nano, 32-bit ARM Linux): no SDL, its own front end (port/mister), drawn on the Pinedra GPU core by
# its OpenGL (rd_gl1), its libGL.so.1 loaded at run time, so linked dynamically
option(CVS2_MISTER "the MiSTer front end" OFF)
if(CVS2_MISTER)
    set(CVS2_SDL3 OFF)
    add_compile_definitions(CVS2_MISTER)
    # a fatal signal's stack written by backtrace(), which needs the unwind tables on ARM
    add_compile_options(-funwind-tables)
endif()
# Debian bullseye's gcc 10.2 made a loop into a memmove to the wrong place under -fwrapv: no loops made calls
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 11)
    add_compile_options(-fno-tree-loop-distribute-patterns)
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "the game stores addresses in 32 bits: build for a 32-bit target (MSYS2 mingw32, or 32-bit x86 or ARM Linux)")
endif()
set(LINUX_X86 OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86|i.86|AMD64")
    set(LINUX_X86 ON)
endif()
find_package(Python3 COMPONENTS Interpreter REQUIRED)
# the time the linker writes in a Windows executable's header: SOURCE_DATE_EPOCH's, or else the last commit's (0
# outside a git tree), so that one commit always builds the same bytes
if(WIN32)
    set(BUILD_EPOCH 0)
    if(DEFINED ENV{SOURCE_DATE_EPOCH})
        set(BUILD_EPOCH $ENV{SOURCE_DATE_EPOCH})
    else()
        find_package(Git QUIET)
        if(GIT_FOUND)
            execute_process(COMMAND ${GIT_EXECUTABLE} -C ${CMAKE_SOURCE_DIR} log -1 --format=%ct
                            OUTPUT_VARIABLE COMMIT_EPOCH OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
            if(COMMIT_EPOCH MATCHES "^[0-9]+$")
                set(BUILD_EPOCH ${COMMIT_EPOCH})
            endif()
        endif()
    endif()
endif()
# where the host maps the game's 32 MB of main RAM: the SH-4's address, unless a host without an MMU needs another
# (the PSP: its RAM ends at 0x0C000000, and only the Dreamcast's 16 MB fit)
if(PSP)
    set(RAM_DEFAULTS 0x0A000000 0x01000000)
elseif(VITA)
    set(RAM_DEFAULTS 0x0C000000 0x01000000)     # the Dreamcast's alone (the base unused: CVS2_RAM_SYMBOL)
elseif(XBOX360)
    # the Dreamcast's alone, in the 360's 64 KB-page virtual space (port/x360/x360_plat.cpp reserves it first)
    set(RAM_DEFAULTS 0x50000000 0x01000000)
else()
    set(RAM_DEFAULTS 0x0C000000 0x02000000)
endif()
list(GET RAM_DEFAULTS 0 RAM_BASE_DEFAULT)
list(GET RAM_DEFAULTS 1 RAM_SIZE_DEFAULT)
set(CVS2_RAM_BASE ${RAM_BASE_DEFAULT} CACHE STRING "the host address of the game's main RAM (a multiple of 64 KB)")
# 32 MB, the board's; 16 MB (0x01000000), the Dreamcast's, is enough for a build that runs only its program
set(CVS2_RAM_SIZE ${RAM_SIZE_DEFAULT} CACHE STRING "the main RAM mapped: 0x02000000, or 0x01000000 for the Dreamcast alone")
if(NOT CVS2_RAM_SIZE MATCHES "^0x0[12]000000$")
    message(FATAL_ERROR "CVS2_RAM_SIZE ${CVS2_RAM_SIZE}: 0x02000000 or 0x01000000")
endif()
# the Vita maps nothing at an address of a program's choosing: the RAM is an array in the eboot (port/vita/vita_sys.c),
# and every address in it is that array's name plus an offset, which the loader's relocations place
if(VITA)
    set(CVS2_RAM_SYMBOL host_vita_ram)
    add_compile_definitions(CVS2_RAM_SYMBOL=${CVS2_RAM_SYMBOL} CVS2_RAM_SIZE=${CVS2_RAM_SIZE})
    set(RAM_GEN_OPTION --ram-symbol=${CVS2_RAM_SYMBOL})
else()
    set(RAM_GEN_OPTION --ram-base=${CVS2_RAM_BASE})
math(EXPR RAM_BASE "${CVS2_RAM_BASE}")
math(EXPR RAM_BASE_LOW "${RAM_BASE} % 65536")
math(EXPR RAM_END "${RAM_BASE} + ${CVS2_RAM_SIZE}")
# moved, it may not overlap the SH-4's 0x0C000000 to 0x0E000000: the game tells a pointer not yet moved by its value
if(NOT RAM_BASE_LOW EQUAL 0 OR RAM_BASE LESS 65536 OR RAM_BASE GREATER 2113929216 OR
   (NOT RAM_BASE EQUAL 201326592 AND RAM_END GREATER 201326592 AND RAM_BASE LESS 234881024))
    message(FATAL_ERROR "CVS2_RAM_BASE ${CVS2_RAM_BASE}: a multiple of 64 KB, the RAM below 0x80000000, and "
                        "0x0C000000 or clear of 0x0C000000 to 0x0E000000")
endif()
add_compile_definitions(CVS2_RAM_BASE=${CVS2_RAM_BASE} CVS2_RAM_SIZE=${CVS2_RAM_SIZE})
endif()
# no fused multiply-add: the same results on each CPU
add_compile_options(-ffp-contract=off)
# the trees' own paths out of the programs (__FILE__ in others' asserts): the decomp, this tree and the build as
# short names, the most particular last, so a build doesn't depend on, or show, where it was made
foreach(map ${CVS2_DECOMP}=decomp ${CMAKE_SOURCE_DIR}=ports ${CMAKE_BINARY_DIR}=build)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:-ffile-prefix-map=${map}>)
endforeach()
# a fixed load address, so CVS2_RAM_BASE stays free for the game's RAM
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_options(-fno-pie)
    add_link_options(-no-pie)
endif()
# on x86 at Windows' address, its heap far below the RAM; on x86 and the MiSTer, 64-bit file offsets and inode
# numbers (a stat on btrfs or a network share, or a disc image past 2 GB)
if(LINUX_X86)
    add_link_options(-Wl,-Ttext-segment=0x400000)
endif()
if(LINUX_X86 OR CVS2_MISTER)
    add_compile_definitions(_FILE_OFFSET_BITS=64)
endif()
# on the PSP no data through $gp (the game's sits at its link's addresses, past $gp's reach), and each division
# checked for 0 by an assembler that gives 0 as SHC's code did (port/psp/divzero_as.py), which gcc runs (-B)
if(PSP)
    execute_process(COMMAND ${CMAKE_C_COMPILER} -print-prog-name=as OUTPUT_VARIABLE PSP_AS
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    file(WRITE ${CMAKE_BINARY_DIR}/psp_as/as
         "#!/bin/sh\nexec \"${Python3_EXECUTABLE}\" \"${CMAKE_SOURCE_DIR}/port/psp/divzero_as.py\" \"${PSP_AS}\" \"$@\"\n")
    file(CHMOD ${CMAKE_BINARY_DIR}/psp_as/as PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
         WORLD_READ WORLD_EXECUTE)
    # each routine in its own section, so the link can put the busiest together (port/psp/hot_text.ld)
    add_compile_options(-G0 -B${CMAKE_BINARY_DIR}/psp_as/ -ffunction-sections)
    add_compile_definitions(AICA_PERF)     # the sound's costs in the log (psp_audio.c)
endif()

# the game's C as SHC took it
# -O2 on the MiSTer, gated by the PC's and Fightcade's checks, and on the Vita (the same ARM code); the others' stays
# until gated on their hardware
if(CVS2_MISTER OR VITA OR XBOX360)
    set(CVS2_GAME_OPT -O2 CACHE STRING "the game's C's optimization")
else()
    set(CVS2_GAME_OPT -O1 CACHE STRING "the game's C's optimization")
endif()
set(GAME_OPTIONS
    -std=gnu89 -fwrapv -fno-strict-aliasing -fsigned-char -w ${CVS2_GAME_OPT} -fno-delete-null-pointer-checks
    -include ${PORT}/include/port_prefix.h
    -fno-toplevel-reorder -fno-zero-initialized-in-bss
    # every routine kept, in its place: the image's tables point at statics (port/tools/gen_host.py)
    -fkeep-static-functions -fno-inline-functions-called-once)
if(XBOX360)
    # clang has no -fno-toplevel-reorder or -fkeep-static-functions: tools/x360/cc_le.py keeps the statics instead
    # (-femit-all-decls and leswap.py --keep-statics); what clang makes errors of in the decomp's old C stays a
    # warning, which -w hides
    list(REMOVE_ITEM GAME_OPTIONS -fno-toplevel-reorder -fkeep-static-functions -fno-inline-functions-called-once)
    list(APPEND GAME_OPTIONS -Wno-error=int-conversion -Wno-error=incompatible-pointer-types
         -Wno-error=implicit-function-declaration -Wno-error=implicit-int -Wno-error=return-type
         -Wno-error=incompatible-function-pointer-types)
endif()
# floats in single precision, as the SH-4's: x87's wider ones round differently
set(HOST_FLOAT)
if(WIN32 OR CMAKE_SYSTEM_PROCESSOR MATCHES "x86|i686|AMD64|i386")
    set(HOST_FLOAT -mfpmath=sse -msse2)
    list(APPEND GAME_OPTIONS -malign-data=abi ${HOST_FLOAT})
endif()
# checks where the host can differ from the SH-4, logged to check.log (port/naomi/host_check.c)
option(CVS2_CHECK "the game's C with gcc's float, shift, bounds and division checks" OFF)
if(CVS2_CHECK)
    list(APPEND GAME_OPTIONS -fsanitize=float-cast-overflow,shift-exponent,bounds,integer-divide-by-zero
         -fsanitize-recover=all)
endif()
option(CVS2_DC "the Dreamcast version beside the arcade's" ON)
# the US disc's (GDL-0008) beside GDL-0007A's: AUTO takes it when the decomp links its game all from C (cvs2us.sub),
# at each configure, but not on the PSP (the Dreamcast's alone). The Old 3DS test build has it as cvs2.cia does (an
# Old 3DS's CIA keeps a 2332 KB image cache with it, of the 2 MB the arcade needs). The choice made is CVS2_US_BUILT
# in the cache, for scripts that check a build.
get_property(us_type CACHE CVS2_US PROPERTY TYPE)
if(us_type STREQUAL BOOL)   # a folder configured when it was an option, whose default was OFF until cvs2us.sub
    unset(CVS2_US CACHE)
endif()
set(CVS2_US AUTO CACHE STRING "the US disc's game (GDL-0008) beside GDL-0007A's: AUTO, ON or OFF")
if(CVS2_US STREQUAL AUTO)
    if(EXISTS ${CVS2_DECOMP}/cvs2us.sub AND NOT PSP AND NOT VITA AND NOT XBOX360)
        set(US ON)
    else()
        set(US OFF)
    endif()
elseif(CVS2_US)
    set(US ON)
else()
    set(US OFF)
endif()
if(US AND NOT EXISTS ${CVS2_DECOMP}/cvs2us.sub)
    message(FATAL_ERROR "CVS2_US: the decomp has no cvs2us.sub yet (its PROGRAM=us link.py --save)")
endif()
set(CVS2_US_BUILT ${US} CACHE INTERNAL "")
option(CVS2_FMAC "the sums SHC fused into one FMAC rounded once, as on the board (OFF: a multiply and an add, as Flycast Dojo plays Fightcade's replays)" ON)
if(NOT CVS2_FMAC)
    add_compile_definitions(CVS2_FMAC_OFF)     # the port's own FMACs too (port_prefix.h)
endif()
option(CVS2_PSP_ORDER "PSP: the busiest routines together at the start of the program's code (port/psp/hot_text.ld, from a profile by port/tools/psp_order.py)" ON)
set(CVS2_PSP_TITLE "Capcom vs. SNK 2" CACHE STRING "PSP: the title the XMB shows (a test build's own, to tell it apart)")
set(CVS2_VITA_TITLE "Capcom vs. SNK 2" CACHE STRING "Vita: the title under the bubble")
set(CVS2_VITA_TITLEID "CVSK00002" CACHE STRING "Vita: the title ID (9 characters: 4 capitals, 5 digits)")
set(CVS2_VITA_VERSION "01.10" CACHE STRING "Vita: the version, NN.NN")
option(CVS2_PSP_LINES "PSP: debug lines in the program, for a sampled run's source lines (the main CPU's code unchanged)" OFF)
if(PSP AND CVS2_PSP_LINES)
    add_compile_options(-g)
endif()
option(CVS2_PSP_PREFETCH "PSP: lines read ahead in the drawing's hot loops (host_prefetch; off for a trial)" ON)
if(PSP AND NOT CVS2_PSP_PREFETCH)
    add_compile_definitions(HOST_NO_PREFETCH)
endif()
# -O2 by default on the PSP alone, where it measured faster on the console with the same game RAM
if(PSP)
    set(GAME_O2_DEFAULT ON)
else()
    set(GAME_O2_DEFAULT OFF)
endif()
option(CVS2_GAME_O2 "the game's C at -O2 (a trial on the 3DS)" ${GAME_O2_DEFAULT})
if(CVS2_GAME_O2)
    list(APPEND GAME_OPTIONS -O2)
endif()
option(CVS2_GAME_OS "3DS and PSP: the game's C at -Os (about 400 KB less code: for the Old 3DS, and the PSP's I-cache)" OFF)
if((NINTENDO_3DS OR PSP) AND CVS2_GAME_OS)
    list(APPEND GAME_OPTIONS -Os)
endif()
# SHC's enums are int-sized, devkitARM's as small as fit: the game and the layers that share its structs
# keep SHC's (the 3DS front end, with libctru, keeps devkitARM's)
set(HOST_ABI)
set(RELOC_FLAGS)
if(NINTENDO_3DS)
    set(HOST_ABI -fno-short-enums)
    set(RELOC_FLAGS -Wl,--no-enum-size-warning)
    list(APPEND GAME_OPTIONS ${HOST_ABI})
endif()

# Capcom's modules: the arcade game's (src), its test program's (src/test, 0C020000, which the game's
# nlaJumpTestMode starts)
file(GLOB ARC_SOURCES CONFIGURE_DEPENDS ${GAME}/src/*.c)
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${GAME}/src/test/*.c)
# the host runs each program's main() as a coroutine
set_source_files_properties(${GAME}/src/system.c ${GAME}/src/test/main.c PROPERTIES COMPILE_DEFINITIONS main=naomi_main)
# the 3DS: no loop's pointer made as a symbol less a fixed RAM address (vms.c's copies between rank_data and
# VMS_SYS_BUF were): a 3dsx's relocation can't hold an address below its base, and the Homebrew Launcher's loader
# refuses the whole file (port/tools/check_3dsx.py)
if(NINTENDO_3DS)
    set_property(SOURCE ${GAME}/src/vms.c APPEND PROPERTY COMPILE_OPTIONS -fno-ivopts)
endif()

# the decomp's plain-C library modules, one copy for every program, with the port's stand-ins for what they share
set(LIB_SOURCES ${GAME}/src/lib/libnaomi/nlproj.c ${PORT}/nl/nl_work.c ${PORT}/nl/nl_math.c ${PORT}/nl/nl_matha.c)
add_library(cvs2_lib OBJECT ${LIB_SOURCES})
target_include_directories(cvs2_lib PRIVATE ${GAME}/src/lib/libnaomi ${GAME}/include ${PORT}/include)
target_compile_options(cvs2_lib PRIVATE ${GAME_OPTIONS})

# the board and Sega's libraries
set(NAOMI_SOURCES
    ${PORT}/naomi/naomi_board.c
    ${PORT}/sys/fmac_int.c
    ${PORT}/naomi/naomi_gd.c
    ${PORT}/naomi/naomi_zip.c
    ${PORT}/naomi/nl_am.c
    ${PORT}/nl/nl_xmtr.c
    ${PORT}/nl/nl_tex.c
    ${PORT}/nl/nl_lz.c
    ${PORT}/nl/nl_sprite.c
    ${PORT}/nl/nl_strip.c
    ${PORT}/nl/nl_fog.c
    ${PORT}/nl/nl_sys.c
    ${PORT}/nl/nl_obj.c
    ${PORT}/nl/nl_cvs2.c
    ${PORT}/nl/nl_print.c
    ${PORT}/render/rd.c
    ${PORT}/snd/arm7.c
    ${PORT}/snd/aica.c
    ${PORT}/snd/aica_dsp_jit.c
    ${PORT}/snd/snd_drv.c
    ${PORT}/snd/snd_nl.c
    ${PORT}/snd/s3l.c)
if(PSP)
    # the sound's data, which the Media Engine writes, on cache lines of its own (psp_audio.c)
    list(FIND NAOMI_SOURCES ${PORT}/snd/arm7.c at)
    list(INSERT NAOMI_SOURCES ${at} ${PORT}/psp/snd_lines_begin.c)
    list(FIND NAOMI_SOURCES ${PORT}/snd/s3l.c at)
    list(INSERT NAOMI_SOURCES ${at} ${PORT}/psp/snd_lines_end.c)
endif()
if(CVS2_CHECK)
    list(APPEND NAOMI_SOURCES ${PORT}/naomi/host_check.c)
endif()
# the test build runs on a New 3DS at an Old 3DS's speed, with its memory
option(OLD_3DS_TEST "3DS: make the Old 3DS test build" OFF)
option(CTR_SOFT "3DS: build in the software renderer, for checks" OFF)
# into prof.log
option(CVS2_PROF "3DS: time the frame's parts" OFF)
option(CVS2_PROF_FUNCS "3DS: with CVS2_PROF, sample the game's functions" OFF)
option(CVS2_PROF_GAMEZ "3DS: with CVS2_PROF, time the game's frame by its routines" OFF)
set(PROGRAM_WRAPS -Wl,--wrap=lz_unpack16)
set(PROGRAM_WRAP_SOURCES)
if(NINTENDO_3DS AND CVS2_PROF)
    add_compile_definitions(CVS2_PROF)
    if(CVS2_PROF_GAMEZ)
        add_compile_definitions(CVS2_PROF_GAMEZ)
        # the calls between the game's modules to these go through port/ctr/ctr_gamez_wrap.c, inside each program
        foreach(fn System_Main GameTrans SysTrans2 load_main sound_vsync key_repeat vms_check col_send GameMainMove
                   all_work_move pl_work_move scr_move stage_frame pl_hit_work_set bg_move fog_init hit_ck0 vs_sys_move
                   flash_move disp_prio_clr pl_work_disp game_disp sprite_disp sprite_tex_set lz_unpack
                   Work_move work_list_disp)
            list(APPEND PROGRAM_WRAPS -Wl,--wrap=${fn})
        endforeach()
        list(APPEND PROGRAM_WRAP_SOURCES ${PORT}/ctr/ctr_gamez_wrap.c)
    endif()
    if(CVS2_PROF_FUNCS)
        add_compile_definitions(CVS2_PROF_FUNCS)
        add_compile_options(-finstrument-functions)
        # the front end, the sound and port/sys left out: their time is in the zones
        file(GLOB UNTIMED ${PORT}/ctr/*.c ${PORT}/snd/*.c ${PORT}/sys/*.c)
        set_source_files_properties(${UNTIMED} PROPERTIES COMPILE_OPTIONS -fno-instrument-functions)
    endif()
endif()
if(NINTENDO_3DS)
    set(HOST_SOURCES)
    if(CTR_SOFT)
        set(HOST_SOURCES ${PORT}/render/rd_soft.c)
        add_compile_definitions(CTR_SOFT)
    endif()
    list(APPEND HOST_SOURCES ${PORT}/snd/arm7_jit.c ${PORT}/snd/arm7_jit2.c)    # the sound CPU translated to the 3DS's own code
    # nlmath's angle routines' last answers kept (nl_trig.c), for the game's calls and nlproj's
    list(APPEND HOST_SOURCES ${PORT}/nl/nl_trig.c)
    set(TRIG_WRAPS -Wl,--wrap=nlSin,--wrap=nlCos,--wrap=nlTan,--wrap=nlArcTan)
    set_source_files_properties(${PORT}/snd/arm7.c PROPERTIES COMPILE_DEFINITIONS ARM7_JIT)
    # the MPCore's VFP is the ARM1136's VFP11, whose latencies gcc schedules for only under that name
    set_source_files_properties(${PORT}/nl/nl_obj.c PROPERTIES COMPILE_OPTIONS -mtune=arm1136jf-s)
    set(SYS_SOURCES ${PORT}/sys/coro_arm.c ${PORT}/sys/divzero_arm.c)
    set(FRONT_SOURCES ${PORT}/ctr/main_3ds.c ${PORT}/ctr/ctr_render.c ${PORT}/ctr/ctr_rom.c ${PORT}/ctr/ctr_art.c ${PORT}/ctr/ctr_options.c
        ${PORT}/ctr/ctr_log.c ${PORT}/ctr/ctr_leaks.c ${PORT}/ctr/ctr_save.c ${PORT}/ctr/ctr_alloc.c ${PORT}/ctr/ctr_memcpy.c ${PORT}/ctr/ctr_stream.c ${PORT}/sdl/start.c ${PORT}/sdl/front_art.c
        ${PORT}/sdl/front_ground.c ${PORT}/sdl/hunt.c)
elseif(PSP)
    # rd's lists drawn by the GE (psp_render.c, psp_list.c), rd_soft the fallback
    # nlmath's angle routines' last answers kept (nl_trig.c), as on the 3DS: the library's sin and cos are soft doubles
    set(HOST_SOURCES ${PORT}/render/rd_soft.c ${PORT}/nl/nl_trig.c)
    set(TRIG_WRAPS -Wl,--wrap=nlSin,--wrap=nlCos,--wrap=nlTan,--wrap=nlArcTan)
    set(SYS_SOURCES ${PORT}/sys/coro_psp.c ${PORT}/sys/divzero_mips.c)
    set(FRONT_SOURCES ${PORT}/psp/main_psp.c ${PORT}/psp/psp_mem.c ${PORT}/psp/psp_video.c ${PORT}/psp/psp_render.c
        ${PORT}/psp/psp_list.c ${PORT}/psp/psp_audio.c ${PORT}/psp/psp_log.c ${PORT}/psp/psp_crash.c ${PORT}/psp/psp_prof.c ${PORT}/psp/psp_me.c ${PORT}/psp/psp_reader.c ${PORT}/sdl/start.c
        ${PORT}/tools/rd_frame_file.c ${PORT}/psp/psp_art.c ${PORT}/sdl/front_art.c ${PORT}/sdl/front_ground.c ${PORT}/sdl/hunt.c)
elseif(VITA)
    # port/vita's front end: the lists drawn by the GPU through vitaGL (rd_gl1, as on the MiSTer) on core 1 while the
    # game makes the next frame on core 0, the sound made on core 2 (vita_audio.c), rd_soft for the test program's
    # text frames; the pad by sceCtrl; SDL2 for the saves' thread
    set(CVS2_SDL3 OFF)
    # as on the MiSTer: -O3 for the drawing's and the models' hot loops
    set_source_files_properties(${PORT}/render/rd_gl1.c PROPERTIES COMPILE_OPTIONS -O3)
    set_source_files_properties(${PORT}/nl/nl_obj.c ${PORT}/render/rd.c ${PORT}/nl/nl_matha.c PROPERTIES
                                COMPILE_OPTIONS -O3)
    set(HOST_SOURCES ${PORT}/render/rd_soft.c)
    # the title ID, for the update history vita_sys.c puts in ux0:patch
    set_source_files_properties(${PORT}/vita/vita_sys.c PROPERTIES
                                COMPILE_DEFINITIONS "CVS2_VITA_TITLEID=\"${CVS2_VITA_TITLEID}\"")
    set(SYS_SOURCES ${PORT}/sys/coro_vita.c ${PORT}/sys/divzero_arm.c)
    set(FRONT_SOURCES ${PORT}/vita/main_vita.c ${PORT}/vita/vita_sys.c ${PORT}/vita/vita_audio.c ${PORT}/vita/vita_io.c
        ${PORT}/sdl/start.c
        ${PORT}/sdl/sdl_save.c ${PORT}/sdl/menu_font.c ${PORT}/sdl/front_art.c ${PORT}/sdl/front_ground.c
        ${PORT}/render/rd_gl1.c ${PORT}/render/rd_gl1_tex.c ${PORT}/mister/mister_reader.c)
elseif(XBOX360)
    # port/x360's front end: as the Vita's, the lists drawn by the GPU through rd_gl1, here over D3D9
    # (port/x360/msbuild/gl_d3d9.cpp, native code); everything here is the little-endian world (tools/x360/cc_le.py)
    set(CVS2_SDL3 OFF)
    set_source_files_properties(${PORT}/render/rd_gl1.c ${PORT}/nl/nl_obj.c ${PORT}/render/rd.c ${PORT}/nl/nl_matha.c
                                PROPERTIES COMPILE_OPTIONS -O3)
    set(HOST_SOURCES ${PORT}/render/rd_soft.c)
    set(SYS_SOURCES ${PORT}/x360/coro_x360.c)
    set(FRONT_SOURCES ${PORT}/x360/main_x360.c ${PORT}/x360/x360_sys.c ${PORT}/x360/x360_audio.c ${PORT}/sdl/start.c
        ${PORT}/x360/x360_save.c ${PORT}/sdl/menu_font.c ${PORT}/sdl/front_art.c ${PORT}/sdl/front_ground.c
        ${PORT}/render/rd_gl1.c ${PORT}/render/rd_gl1_tex.c ${PORT}/x360/x360_libc.c ${PORT}/mister/mister_reader.c)
    # the C library's calls the world makes, little-endian: native code, compiled as it is (cc_le.py)
    set_source_files_properties(${PORT}/x360/x360_libc.c PROPERTIES COMPILE_DEFINITIONS X360_NATIVE)
else()
    set(HOST_SOURCES ${PORT}/render/rd_soft.c)
    if(CVS2_SDL3)
        list(APPEND HOST_SOURCES ${PORT}/render/rd_gpu.c)
    endif()
    if(WIN32)
        set(SYS_SOURCES ${PORT}/sys/coro_win32.c ${PORT}/sys/divzero_win32.c)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
        set(SYS_SOURCES ${PORT}/sys/coro_arm.c ${PORT}/sys/divzero_arm.c)
    elseif(LINUX_X86)
        set(SYS_SOURCES ${PORT}/sys/coro_i386.c ${PORT}/sys/divzero_i386.c)
    else()
        message(FATAL_ERROR "port/sys has coroutines and division by zero for Windows (x86), x86 Linux and 32-bit ARM only")
    endif()
    if(CVS2_MISTER)
        set(FRONT_SOURCES ${PORT}/mister/main_mister.c ${PORT}/mister/mister_pinedra.c ${PORT}/mister/mister_audio.c
            ${PORT}/mister/mister_save.c ${PORT}/mister/mister_prof.c ${PORT}/mister/mister_input.c ${PORT}/sdl/start.c
            ${PORT}/render/rd_gl1.c ${PORT}/render/rd_gl1_tex.c ${PORT}/mister/mister_reader.c ${PORT}/mister/mister_log.c
            ${PORT}/sdl/menu_font.c ${PORT}/sdl/hunt.c)
        # -O3 vectorizes the translucent sort's box tests
        set_source_files_properties(${PORT}/render/rd_gl1.c PROPERTIES COMPILE_OPTIONS -O3)
        set_source_files_properties(${PORT}/nl/nl_obj.c ${PORT}/render/rd.c ${PORT}/nl/nl_matha.c PROPERTIES COMPILE_OPTIONS -O3)
        # the front end and the drawing built from a profile of a run (port/mister/pgo, tools/mister/README.md): use
        # (the default while it is there: about 6 % less of the drawing's time in the character select), generate
        # (a build that writes one to CVS2_PGO_DIR on the MiSTer), or none. A profile from older code is used where it
        # still fits and left out where it doesn't; the game's own modules are built as before
        if(EXISTS ${PORT}/mister/pgo)
            set(PGO_DEFAULT use)
        else()
            set(PGO_DEFAULT "")
        endif()
        set(CVS2_PGO ${PGO_DEFAULT} CACHE STRING "MiSTer: the front end and the drawing from a profile: use, generate or none")
        set(CVS2_PGO_DIR /tmp/cvs2pgo CACHE STRING "MiSTer: where a generate build writes its profile")
        if(CVS2_PGO STREQUAL "generate")
            set_property(SOURCE ${FRONT_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
                         -fprofile-generate=${CVS2_PGO_DIR} -fprofile-update=atomic)
            set(CVS2_PGO_LINK -fprofile-generate)
        elseif(CVS2_PGO STREQUAL "use")
            set_property(SOURCE ${FRONT_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
                         -fprofile-use=${PORT}/mister/pgo -fprofile-correction -Wno-missing-profile -Wno-coverage-mismatch)
        endif()
    else()
    set(FRONT_SOURCES ${PORT}/sdl/main_sdl.c ${PORT}/sdl/hunt.c ${PORT}/sdl/start.c ${PORT}/sdl/input_sdl.c ${PORT}/sdl/menu_sdl.c
        ${PORT}/sdl/sdl_audio.c ${PORT}/sdl/sdl_save.c ${PORT}/sdl/menu_font.c ${PORT}/sdl/front_art.c
        ${PORT}/sdl/front_ground.c)
    if(WIN32)
        list(APPEND FRONT_SOURCES ${PORT}/sdl/console_win32.c)
    endif()
    endif()
endif()
if(NINTENDO_3DS)
    list(APPEND FRONT_SOURCES ${PORT}/ctr/ctr_audio.c ${PORT}/ctr/ctr_code.c)    # the sound out and its translator's code memory
    if(CVS2_PROF)
        # the game's calls into the library timed by layer, through the linker's --wrap
        list(APPEND FRONT_SOURCES ${PORT}/ctr/ctr_prof.c ${PORT}/ctr/ctr_game_zones.c ${PORT}/ctr/ctr_regcheck.c
            ${PORT}/ctr/ctr_gpuprobe.c)
        if(CVS2_PROF_GAMEZ)
            list(APPEND FRONT_SOURCES ${PORT}/ctr/ctr_gamez.c)
        endif()
        set_source_files_properties(${PORT}/ctr/ctr_game_zones.c PROPERTIES INCLUDE_DIRECTORIES ${GAME}/include
                                    COMPILE_OPTIONS -fno-short-enums)
        set(GAME_ZONE_WRAPS
            nlArcTan2 nlCalcPoint nlCalcVector nlFloor nlFogDensity nlFogDensityF nlFogTableColor
            nlFogTableOff nlFogTableSet nlGetMatrix nlInitLibrary nlInitMatrix nlLoadMatrix nlLookAt
            nlMakeModelViewProjectMatrix nlMatrixMode nlMultiMatrix nlObjPutSetFadeColor nlPerspective nlPerspectiveX
            nlPopMatrix nlPow nlProjectScreen nlPushMatrix nlRand nlRandom nlRotateAX nlRotateAY nlRotateAZ nlScaleV
            nlScreenPoint nlSetBackColor nlSetBackColorZ nlSetScaleFactor nlShiftPerspective nlTranslate
            nlTranslateV nlUnitMatrix nlUnitVector nlaChangeCreditSequence nlaCheckCreditEnough nlaGetBackupData
            nlaGetBootFlag nlaGetCreditConf nlaGetCreditData nlaGetRTC nlaGetSystemFlag nlaInTestMode nlaInitSystem
            nlaInitUserBackup nlaInitUserEEPROM nlaJAMMACreditInit nlaJAMMAInit nlaJAMMASetPrimaryNode
            nlaJumpTestMode nlaNRSDecodeRead nlaPutLED nlaROMTypeSet nlaReadROMDMA nlaUpdateSystemBackup
            nlaUpdateUserBackup nlaUpdateUserEEPROM
            gxCmdQueueRun gspSubmitGxCommand)    # C3D_FrameEnd's hand-over to GSP (ctr_prof.c)
    endif()
endif()
add_library(cvs2_port OBJECT ${NAOMI_SOURCES} ${HOST_SOURCES})
target_include_directories(cvs2_port PRIVATE ${PORT}/include ${PORT}/sys ${PORT}/render ${PORT}/nl ${PORT}/snd)
# the library routines take the game's own types from its headers
set_source_files_properties(${PORT}/naomi/nl_am.c ${PORT}/naomi/maple.c PROPERTIES INCLUDE_DIRECTORIES ${GAME}/include)
target_compile_options(cvs2_port PRIVATE -O2 -std=gnu17 -fwrapv -fno-strict-aliasing -fsigned-char -Wall ${HOST_ABI} ${HOST_FLOAT})
if(PSP)
    target_compile_definitions(cvs2_port PRIVATE RD_ABGR)     # the GE's 8888 texels
elseif(CVS2_SDL3 AND NOT NINTENDO_3DS)
    find_package(SDL3 REQUIRED CONFIG)
    set(SDL_LIBS SDL3::SDL3)
    target_compile_definitions(cvs2_port PRIVATE RD_SDL3)
    target_link_libraries(cvs2_port PRIVATE SDL3::SDL3)
elseif(CVS2_MISTER)
    target_link_libraries(cvs2_port PRIVATE pthread)
elseif(VITA)
    # VitaSDK's static SDL2 and the system's stubs it calls
    set(VITA_SDL_INCLUDE ${VITASDK}/arm-vita-eabi/include/SDL2)
    target_include_directories(cvs2_port PRIVATE ${VITA_SDL_INCLUDE})
    # vitaGL, with vitaShaRK and Sony's shader compiler (libshacccg.suprx on the Vita) for its fixed function
    set(SDL_LIBS vitaGL vitashark SceShaccCgExt mathneon taihen_stub SceShaccCg_stub stdc++
        SDL2 SceDisplay_stub SceCtrl_stub SceAudio_stub SceAudioIn_stub SceSysmodule_stub SceGxm_stub
        SceCommonDialog_stub SceAppMgr_stub SceAppUtil_stub SceTouch_stub SceHid_stub SceMotion_stub ScePower_stub
        SceIme_stub SceKernelDmacMgr_stub png z pthread)
elseif(XBOX360)
    # no SDL: port/x360 makes its own threads (x360_save.c), through the native layer
elseif(NOT NINTENDO_3DS)
    find_package(SDL2 REQUIRED)
    set(SDL_LIBS SDL2::SDL2main SDL2::SDL2)
    target_link_libraries(cvs2_port PRIVATE SDL2::SDL2)
endif()
# the coroutines and the division by zero, which keep their state when the rest starts again
add_library(cvs2_sys OBJECT ${SYS_SOURCES})
target_include_directories(cvs2_sys PRIVATE ${PORT}/include ${PORT}/sys)
target_compile_options(cvs2_sys PRIVATE -O2 -std=gnu17 -Wall ${HOST_FLOAT})
# the names that bracket a relocatable's .data and .bss, linked first and last in it (port/sys/restart.c)
add_library(cvs2_span_begin OBJECT ${PORT}/game/span_begin.c)
add_library(cvs2_span_end OBJECT ${PORT}/game/span_end.c)

# the decomp's lists of the words in each program that hold its addresses (its tools/pointers.py), made here from its
# images unless the decomp has them (an exported tree)
set(POINTERS ${CMAKE_BINARY_DIR}/pointers)
function(cvs2_pointers PROGRAM SUFFIX IMAGE SYMBOLS FUNCTIONS)
    if(EXISTS ${GAME}/pointers${SUFFIX}.tsv)
        configure_file(${GAME}/pointers${SUFFIX}.tsv ${POINTERS}/pointers${SUFFIX}.tsv COPYONLY)
    else()
        add_custom_command(OUTPUT ${POINTERS}/pointers${SUFFIX}.tsv
            COMMAND ${CMAKE_COMMAND} -E env PROGRAM=${PROGRAM} ${Python3_EXECUTABLE} -I ${PORT}/tools/pointers_for.py
                    ${GAME} ${POINTERS}/pointers${SUFFIX}.tsv
            DEPENDS ${GAME}/${SYMBOLS} ${GAME}/build/${FUNCTIONS} ${GAME}/${IMAGE} ${GAME}/tools/pointers.py
                    ${PORT}/tools/pointers_for.py
            COMMENT "Listing the address words of the ${PROGRAM} program")
    endif()
endfunction()
cvs2_pointers(arcade "" build/orig/main_0C021000.bin symbols.txt functions.tsv)
cvs2_pointers(test _test build/orig/test_0C020000.bin symbols_test.txt functions_test.tsv)
if(US)
    cvs2_pointers(us _us build/orig_us/main_0C021000.bin symbols_us.txt functions_us.tsv)
endif()
if(CVS2_DC OR PSP)
    cvs2_pointers(dc _dc build/dc/1ST_READ.BIN symbols_dc.txt functions_dc.tsv)
endif()

# A program: the game's objects, what gen_host finds they use and nothing defines (the program's data,
# filled from the user's image at start-up, aliases into it, fixed buffers, and stubs for the library
# routines the port lacks), all made one relocatable (ld -r -d) in which only NAME_program stays global
# (objcopy -G). What it uses and does not define binds to the host, and the programs can share one
# executable. The names it keeps in place become NAME.name, and the executable's link gives their addresses.
# The image's tables also point at the C's statics: gen_host makes them global in copies of their objects.
# TABLE is an arcade program's load table in the image's header, BSS its B and BSG (strt1.src clears them).
set(GEN ${CMAKE_BINARY_DIR}/gen)
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(UNDERSCORE --underscore)
    set(SYM_PREFIX _)
endif()
function(cvs2_program NAME)
    cmake_parse_arguments(P "TEST" "PROGRAM;SUB;SYMBOLS;POINTERS;TABLE;OTHER;TEAM"
                          "SOURCES;DEFINITIONS;OPTIONS;INCLUDES;HOST;LOCAL;BSS"
                          ${ARGN})
    set(OUT ${GEN}/${NAME})
    # make, unlike Ninja, makes no folder for a command's output
    file(MAKE_DIRECTORY ${OUT}/fmac ${OUT}/obj)
    # host copies of some modules (port/tools/fmac.py): the sums SHC fused into FMACs as FMAC( a, b, c ), and on
    # ARM each float made unsigned as SHC's code makes it (ARM's own conversion stops a negative at 0)
    set(SITES ${PORT}/data/fmac_${P_PROGRAM}.tsv)
    if(NOT CVS2_FMAC OR NOT EXISTS ${SITES})
        set(SITES ${OUT}/fmac_none.tsv)
        file(WRITE ${SITES} "")
    endif()
    # and on every host, the calls whose arguments SHC's code takes in an order gcc may not (port/data/arg_order.tsv),
    # the reads past a table that need the board's word after it (port/data/board_reads.tsv), the floats made int
    # that can be past an int's range, as the SH-4 makes them (port/data/sh_int.tsv), and what SHC takes and gcc
    # does not (port/data/gcc.tsv), and the locals the C leaves unset on a way through, given what the board's
    # register holds there (port/data/board_regs.tsv)
    set(EDITS ${PORT}/data/arg_order.tsv ${PORT}/data/board_reads.tsv ${PORT}/data/sh_int.tsv ${PORT}/data/gcc.tsv
        ${PORT}/data/board_regs.tsv)
    if(NINTENDO_3DS OR CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
        list(APPEND EDITS ${PORT}/data/arm_u32.tsv)
    endif()
    # which modules have a copy is read here, so a changed list configures again
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SITES} ${EDITS})
    file(STRINGS ${SITES} ROWS)
    foreach(e ${EDITS})
        file(STRINGS ${e} MORE)
        list(APPEND ROWS ${MORE})
    endforeach()
    list(TRANSFORM ROWS REPLACE "	.*" "")
    file(WRITE ${OUT}/sources.txt "")
    foreach(s ${P_SOURCES})
        file(APPEND ${OUT}/sources.txt "${s}\n")
    endforeach()
    if(ROWS)
        set(SOURCES)
        foreach(s ${P_SOURCES})
            get_filename_component(module ${s} NAME_WE)
            get_filename_component(dir ${s} DIRECTORY)
            if(module IN_LIST ROWS)
                add_custom_command(OUTPUT ${OUT}/fmac/${module}.c
                    COMMAND Python3::Interpreter ${PORT}/tools/fmac.py rewrite ${SITES} ${s} ${OUT}/fmac/${module}.c
                            ${EDITS}
                    DEPENDS ${s} ${SITES} ${EDITS} ${PORT}/tools/fmac.py)
                set_source_files_properties(${OUT}/fmac/${module}.c PROPERTIES INCLUDE_DIRECTORIES "${dir}")
                # and the module's own definitions (system.c's main=naomi_main)
                get_source_file_property(defs ${s} COMPILE_DEFINITIONS)
                if(defs)
                    set_property(SOURCE ${OUT}/fmac/${module}.c APPEND PROPERTY COMPILE_DEFINITIONS ${defs})
                endif()
                set(s ${OUT}/fmac/${module}.c)
            endif()
            list(APPEND SOURCES ${s})
        endforeach()
        set(P_SOURCES ${SOURCES})
    endif()
    # the Dreamcast's English patch (port/dc/dc_eng.c) writes its text and tables into the game's, where
    # port/data/strings_PROGRAM.txt and places_PROGRAM.txt list them (not on the Xbox 360, which doesn't start it)
    set(ENGLISH_HERE OFF)
    if(EXISTS ${PORT}/data/strings_${P_PROGRAM}.txt AND NOT XBOX360)
        set(ENGLISH_HERE ON)
    endif()
    # system.c's disc table (stream_tbl, const) put in .data, so that the patch's file names and sizes can go in it:
    # the module compiled through a copy that includes it with const defined away (named system.c, as gen_host
    # finds a module's statics by its object's name)
    if(ENGLISH_HERE)
        set(SOURCES)
        foreach(s ${P_SOURCES})
            get_filename_component(module ${s} NAME_WE)
            if(module STREQUAL "system")
                get_filename_component(dir ${s} DIRECTORY)
                file(MAKE_DIRECTORY ${OUT}/rw)
                file(WRITE ${OUT}/rw/system.c.in "/* system.c with its const data writable (port/dc/dc_eng.c) */\n"
                     "#define const\n#include \"${s}\"\n")
                configure_file(${OUT}/rw/system.c.in ${OUT}/rw/system.c COPYONLY)
                set_property(SOURCE ${OUT}/rw/system.c APPEND PROPERTY OBJECT_DEPENDS ${s})
                set_source_files_properties(${OUT}/rw/system.c PROPERTIES INCLUDE_DIRECTORIES "${dir}")
                get_source_file_property(defs ${s} COMPILE_DEFINITIONS)
                if(defs)
                    set_property(SOURCE ${OUT}/rw/system.c APPEND PROPERTY COMPILE_DEFINITIONS ${defs})
                endif()
                set(s ${OUT}/rw/system.c)
            endif()
            list(APPEND SOURCES ${s})
        endforeach()
        set(P_SOURCES ${SOURCES})
    endif()
    # the modules in port/data/strings_PROGRAM.txt with their string literals writable and padded as SHC's, for the
    # Dreamcast's English patch (port/tools/writable_strings.py, port/dc/dc_eng.c): compiled to assembly (-S, which
    # gcc takes over CMake's -c), rewritten, and assembled in place of their C; their code is gcc's own
    if(ENGLISH_HERE)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PORT}/data/strings_${P_PROGRAM}.txt)
        file(STRINGS ${PORT}/data/strings_${P_PROGRAM}.txt STR_MODULES REGEX "^[a-z]")
        set(SOURCES)
        set(STR_SOURCES)
        set(STR_ASM)
        foreach(s ${P_SOURCES})
            get_filename_component(module ${s} NAME_WE)
            if(module IN_LIST STR_MODULES)
                list(APPEND STR_SOURCES ${s})
                list(APPEND STR_ASM ${OUT}/strs/${module}.s)
            else()
                list(APPEND SOURCES ${s})
            endif()
        endforeach()
        add_library(${NAME}_strs OBJECT ${STR_SOURCES})
        target_include_directories(${NAME}_strs PRIVATE ${P_INCLUDES} ${GAME}/include ${PORT}/include)
        # strcpy and strcat called, not made immediate stores, so that short literals stay literals
        target_compile_options(${NAME}_strs PRIVATE ${GAME_OPTIONS} ${P_OPTIONS} -S -fno-builtin-strcpy -fno-builtin-strcat)
        target_compile_definitions(${NAME}_strs PRIVATE ${P_DEFINITIONS})
        file(GENERATE OUTPUT ${OUT}/strs_list.txt CONTENT "$<JOIN:$<TARGET_OBJECTS:${NAME}_strs>,\n>\n")
        add_custom_command(OUTPUT ${STR_ASM}
            COMMAND Python3::Interpreter ${PORT}/tools/writable_strings.py ${OUT}/strs_list.txt ${OUT}/strs
                    ${UNDERSCORE}
            DEPENDS ${NAME}_strs $<TARGET_OBJECTS:${NAME}_strs> ${PORT}/tools/writable_strings.py ${OUT}/strs_list.txt
            COMMENT "Making the ${P_PROGRAM} program's strings writable")
        # gcc's -x c, which CMake gives a source taken as C, undone
        set_source_files_properties(${STR_ASM} PROPERTIES LANGUAGE C COMPILE_OPTIONS "-x;assembler" GENERATED ON)
        set(P_SOURCES ${SOURCES} ${STR_ASM})
    endif()
    add_library(${NAME}_game OBJECT ${P_SOURCES})
    target_include_directories(${NAME}_game PRIVATE ${P_INCLUDES} ${GAME}/include ${PORT}/include)
    target_compile_options(${NAME}_game PRIVATE ${GAME_OPTIONS} ${P_OPTIONS})
    target_compile_definitions(${NAME}_game PRIVATE ${P_DEFINITIONS})
    # the objects as the build lists them, not as their folders hold them: a module the decomp drops leaves its
    # old object behind
    set(HOST_CONTENT "")
    set(HOST_OBJECTS)
    # LOCAL: host routines of this program alone, linked into its relocatable with the game
    if(P_LOCAL)
        add_library(${NAME}_local OBJECT ${P_LOCAL})
        target_include_directories(${NAME}_local PRIVATE ${PORT}/include ${GAME}/include)
        target_compile_options(${NAME}_local PRIVATE -O2 -std=gnu17 -fwrapv -fno-strict-aliasing -fsigned-char -Wall
                               ${HOST_ABI} ${HOST_FLOAT})
        list(APPEND P_HOST ${NAME}_local)
    endif()
    foreach(h ${P_HOST})
        string(APPEND HOST_CONTENT "$<JOIN:$<TARGET_OBJECTS:${h}>,\n>\n")
        list(APPEND HOST_OBJECTS $<TARGET_OBJECTS:${h}>)
    endforeach()
    file(GENERATE OUTPUT ${OUT}/game_list.txt CONTENT "$<JOIN:$<TARGET_OBJECTS:${NAME}_game>,\n>\n")
    file(GENERATE OUTPUT ${OUT}/host_list.txt CONTENT "${HOST_CONTENT}")
    set(RAM_LD)
    if(VITA)
        set(RAM_LD ${OUT}/host_ram.ld)  # the kept names in the RAM's section (port/vita/ram.ld.in)
    endif()
    # the data the host finds by its address in the program (port/data/places_PROGRAM.txt), where there is a list
    set(PLACES)
    set(PLACES_FILE)
    if(ENGLISH_HERE AND EXISTS ${PORT}/data/places_${P_PROGRAM}.txt)
        set(PLACES_FILE ${PORT}/data/places_${P_PROGRAM}.txt)
        set(PLACES --places=${PLACES_FILE})
    endif()
    add_custom_command(OUTPUT ${OUT}/host_data.c ${OUT}/host_stubs.c ${OUT}/host_defsyms.rsp ${OUT}/host_rename.txt
                              ${OUT}/host_alias.rsp ${OUT}/game_objects.rsp ${RAM_LD}
        COMMAND Python3::Interpreter ${PORT}/tools/gen_host.py ${GAME} ${CMAKE_NM} ${CMAKE_OBJCOPY} ${OUT}
                @${OUT}/game_list.txt @${OUT}/host_list.txt --program=${P_PROGRAM} --prefix=${NAME}
                ${RAM_GEN_OPTION} --pointers=${POINTERS}/${P_POINTERS} --sources=${OUT}/sources.txt
                ${PLACES}
                ${UNDERSCORE}
        DEPENDS ${NAME}_game ${P_HOST} $<TARGET_OBJECTS:${NAME}_game> ${HOST_OBJECTS} ${PORT}/tools/gen_host.py
                ${PORT}/data/stub_values.tsv ${GAME}/${P_SYMBOLS} ${GAME}/${P_SUB} ${POINTERS}/${P_POINTERS}
                ${OUT}/game_list.txt ${OUT}/host_list.txt ${PLACES_FILE}
        COMMENT "Finding what the ${P_PROGRAM} program uses that nothing defines")
    # the game's scene unpack goes to the host's faster one (port/nl/nl_lz.c); the test program has none
    set(WRAP_SOURCES ${PROGRAM_WRAP_SOURCES})
    if(NOT P_TEST)
        list(APPEND WRAP_SOURCES ${PORT}/game/lz16_wrap.c)
    endif()
    add_library(${NAME}_gen OBJECT ${OUT}/host_data.c ${OUT}/host_stubs.c ${PORT}/game/program.c ${WRAP_SOURCES})
    target_include_directories(${NAME}_gen PRIVATE ${PORT}/include)
    target_compile_options(${NAME}_gen PRIVATE -w)
    set(TABLE 0)
    set(BSS 0)
    set(BSS_END 0)
    if(P_TABLE)
        set(TABLE ${P_TABLE})
        list(GET P_BSS 0 BSS)
        list(GET P_BSS 1 BSS_END)
    endif()
    set(OTHER)
    if(P_OTHER)
        set(OTHER PROGRAM_OTHER=${P_OTHER}_program)
    endif()
    if(P_TEAM)
        list(APPEND OTHER PROGRAM_TEAM=${P_TEAM})
    endif()
    if(P_TEST)
        set(TEST 1)
    else()
        set(TEST 0)
    endif()
    target_compile_definitions(${NAME}_gen PRIVATE PROGRAM=${NAME}_program PROGRAM_TABLE=${TABLE} PROGRAM_BSS=${BSS}
                               PROGRAM_BSS_END=${BSS_END} PROGRAM_TEST=${TEST} ${OTHER})
    set(LOCAL_OBJECTS "")
    if(P_LOCAL)
        set(LOCAL_OBJECTS "$<JOIN:$<TARGET_OBJECTS:${NAME}_local>,\n>\n")
    endif()
    # the span's names first and last; the program's objects as gen_host lists them (copies where it made statics
    # global)
    file(GENERATE OUTPUT ${OUT}/span_begin.rsp CONTENT "$<TARGET_OBJECTS:cvs2_span_begin>\n")
    file(GENERATE OUTPUT ${OUT}/gen_objects.rsp
         CONTENT "$<JOIN:$<TARGET_OBJECTS:${NAME}_gen>,\n>\n${LOCAL_OBJECTS}")
    file(GENERATE OUTPUT ${OUT}/span_end.rsp CONTENT "$<TARGET_OBJECTS:cvs2_span_end>\n")
    # the 3DS: the program's .bss a section of its own, laid over the other programs' (port/ctr/programs_bss.ld)
    set(BSS_RENAME)
    if(NINTENDO_3DS)
        set(BSS_RENAME --rename-section .bss=.pbss.${NAME})
    endif()
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/${NAME}.o
        COMMAND ${CVS2_RELOC_LINKER} -r -nostdlib -Wl,-d ${RELOC_FLAGS} ${PROGRAM_WRAPS} @${OUT}/host_alias.rsp
                @${OUT}/span_begin.rsp @${OUT}/game_objects.rsp @${OUT}/gen_objects.rsp @${OUT}/span_end.rsp
                -o ${OUT}/all.o
        COMMAND ${CMAKE_OBJCOPY} --redefine-syms=${OUT}/host_rename.txt -G ${SYM_PREFIX}${NAME}_program ${BSS_RENAME}
                ${OUT}/all.o ${CMAKE_BINARY_DIR}/${NAME}.o
        DEPENDS ${NAME}_game ${NAME}_gen $<TARGET_OBJECTS:${NAME}_game> $<TARGET_OBJECTS:${NAME}_gen> ${P_HOST}
                cvs2_span_begin cvs2_span_end $<TARGET_OBJECTS:cvs2_span_begin> $<TARGET_OBJECTS:cvs2_span_end>
                ${OUT}/host_rename.txt ${OUT}/host_alias.rsp ${OUT}/game_objects.rsp ${OUT}/span_begin.rsp
                ${OUT}/gen_objects.rsp ${OUT}/span_end.rsp
        COMMENT "Making the ${P_PROGRAM} program one relocatable")
    set_source_files_properties(${CMAKE_BINARY_DIR}/${NAME}.o PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
endfunction()

# the arcade's programs: the game (0C021000) and the test program (0C020000), whose cache.src is the board's
# cache_inv; the Dreamcast controllers and memory cards the game's VMS setting asks for are none (maple.c). With
# CVS2_US the US disc's game too, the same modules with TARGET_US (and so CVS2_REV2, not TARGET_DC): both discs' test
# program is the same, and goes back to the game that started it (naomi_game). The PSP has the Dreamcast's alone.
if(NOT PSP AND NOT VITA AND NOT XBOX360)
    cvs2_program(arc PROGRAM arcade SUB cvs2.sub SYMBOLS symbols.txt POINTERS pointers.tsv TABLE 0x360
                 BSS 0x0C1AC5AC 0x0C2B49C8 OTHER test SOURCES ${ARC_SOURCES} HOST cvs2_port cvs2_lib LOCAL ${PORT}/naomi/maple.c)
    cvs2_program(test PROGRAM test SUB cvs2test.sub SYMBOLS symbols_test.txt POINTERS pointers_test.tsv TABLE 0x3C0
                 BSS 0x0C056550 0x0C138874 TEST SOURCES ${TEST_SOURCES} INCLUDES ${GAME}/src/test HOST cvs2_port cvs2_lib
                 LOCAL ${PORT}/naomi/maple.c)
    if(US)
        cvs2_program(us PROGRAM us SUB cvs2us.sub SYMBOLS symbols_us.txt POINTERS pointers_us.tsv TABLE 0x360
                     BSS 0x0C1AD2CC 0x0C2B6108 OTHER test SOURCES ${ARC_SOURCES} DEFINITIONS TARGET_US HOST cvs2_port
                     cvs2_lib LOCAL ${PORT}/naomi/maple.c)
    endif()
endif()

if(CVS2_DC OR PSP)
    # the Dreamcast's (the Japanese disc): the modules cvs2dc.sub links, each from src/dc or else src (Capcom's, with
    # TARGET_DC), but not its start-up (strt1.src, strt2.c) or Sega's library modules (src/lib, src/dc/lib)
    file(STRINGS ${GAME}/cvs2dc.sub DC_LINES REGEX "^input build.obj.dc.")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${GAME}/cvs2dc.sub)
    set(DC_SOURCES)
    foreach(l ${DC_LINES})
        string(REGEX REPLACE "^input build.obj.dc.(.*)\\.obj.*$" "\\1" n "${l}")
        if(n STREQUAL "strt2" OR n STREQUAL "sio")     # sio: the SH-4's serial port, port/dc/dc_sio.c
            continue()
        elseif(EXISTS ${GAME}/src/dc/${n}.c)
            list(APPEND DC_SOURCES ${GAME}/src/dc/${n}.c)
        elseif(EXISTS ${GAME}/src/${n}.c)
            list(APPEND DC_SOURCES ${GAME}/src/${n}.c)
        endif()
    endforeach()
    # src/dc's own headers first for its modules, the decomp's include first for the others
    file(GLOB DC_OWN ${GAME}/src/dc/*.c)
    set_source_files_properties(${DC_OWN} PROPERTIES INCLUDE_DIRECTORIES ${GAME}/src/dc)
    # the teams for the disc's read-ahead, read from the game's works as its own modules see them
    set_source_files_properties(${PORT}/dc/dc_team.c PROPERTIES COMPILE_DEFINITIONS TARGET_DC
                                INCLUDE_DIRECTORIES "${GAME}/include;${GAME}/src/dc")
    # what the Dreamcast adds to the board and the libraries: the disc, Shinobi and the music's player
    add_library(cvs2_dc OBJECT ${PORT}/dc/dc_board.c ${PORT}/dc/dc_gd.c ${PORT}/dc/dc_shinobi.c ${PORT}/dc/dc_adx.c
                ${PORT}/dc/dc_eng.c ${PORT}/dc/dc_vcdiff.c ${PORT}/dc/dc_vmu.c)
    target_include_directories(cvs2_dc PRIVATE ${PORT}/include ${GAME}/include ${PORT}/snd)
    target_compile_options(cvs2_dc PRIVATE -O2 -std=gnu17 -fwrapv -fno-strict-aliasing -fsigned-char -Wall ${HOST_ABI} ${HOST_FLOAT})
    cvs2_program(dc PROGRAM dc SUB cvs2dc.sub SYMBOLS symbols_dc.txt POINTERS pointers_dc.tsv SOURCES ${DC_SOURCES}
                 DEFINITIONS TARGET_DC INCLUDES ${GAME}/include ${GAME}/src/dc HOST cvs2_port cvs2_lib cvs2_dc
                 LOCAL ${PORT}/dc/dc_net.c ${PORT}/dc/dc_sio.c ${PORT}/dc/dc_team.c TEAM dc_team_member
                 # src/dc's Japanese text, in Shift JIS (a second byte may be a backslash)
                 OPTIONS -finput-charset=CP932 -fexec-charset=CP932)
    target_sources(cvs2_dc PRIVATE ${PORT}/dc/dc_image.c)
endif()
# libchdr (port/ext/libchdr), for the arcade's GD-ROM and a disc image in a CHD: its codecs, with dr_flac, and its own
# LZMA, miniz and zstd; only the sectors' data is read, so no ECC, subcode or CRC
set(CHDR ${PORT}/ext/libchdr)
file(GLOB CHDR_SOURCES ${CHDR}/src/*.c)
add_library(cvs2_chdr STATIC ${CHDR_SOURCES} ${CHDR}/deps/lzma-26.02/src/LzmaDec.c ${CHDR}/deps/miniz-3.1.2/miniz.c
            ${CHDR}/deps/zstd-1.5.7/zstddeclib.c)
target_compile_definitions(cvs2_chdr PRIVATE MINIZ_NO_ARCHIVE_APIS MINIZ_NO_DEFLATE_APIS MINIZ_NO_STDIO MINIZ_NO_TIME
                           WANT_RAW_DATA_SECTOR=0 WANT_SUBCODE=0 VERIFY_BLOCK_CRC=0 LOWRAM_TARGET=0)
target_compile_options(cvs2_chdr PRIVATE -O2 -w ${HOST_ABI} ${HOST_FLOAT})

# package art made into DIR by port/tools/art.py, each NAME:KIND (its sources in port/data/art)
function(cvs2_art DIR)
    file(MAKE_DIRECTORY ${DIR}/art-new)
    foreach(art ${ARGN})
        string(REPLACE ":" ";" art ${art})
        list(GET art 0 name)
        list(GET art 1 kind)
        # made aside and copied only when it changed, so a configure doesn't rebuild what uses it. Your own picture
        # of the same name in ports/my_art (icon0.png, bg.png, startup.png, border.png) stands in for the Vita's,
        # made to its size by port/tools/my_art.py
        # as a PNG or a JPEG (bg.png, bg.jpg or bg.jpeg, any case)
        # (or WebP), and named STEM_fit (bg_fit.png) to show the whole picture, nothing cut
        get_filename_component(stem ${name} NAME_WE)
        set(MINE)
        set(FIT)
        foreach(ext png PNG jpg JPG jpeg JPEG webp WEBP)
            if(NOT MINE AND EXISTS ${CMAKE_SOURCE_DIR}/my_art/${stem}_fit.${ext})
                set(MINE ${CMAKE_SOURCE_DIR}/my_art/${stem}_fit.${ext})
                set(FIT fit)
            endif()
        endforeach()
        foreach(ext png PNG jpg JPG jpeg JPEG webp WEBP)
            if(NOT MINE AND EXISTS ${CMAKE_SOURCE_DIR}/my_art/${stem}.${ext})
                set(MINE ${CMAKE_SOURCE_DIR}/my_art/${stem}.${ext})
            endif()
        endforeach()
        set(SIZE)
        if(kind STREQUAL "vita-icon0")
            set(SIZE 128 128 png8)
        elseif(kind STREQUAL "vita-bg")
            set(SIZE 840 500 png8)
        elseif(kind STREQUAL "vita-startup")
            set(SIZE 280 158 png8)
        elseif(kind STREQUAL "vita-border")
            set(SIZE 960 544)
        endif()
        # and its zoom and centre from my_art/zoom.txt, a line each: NAME ZOOM [X,Y] (icon0 1.6 0.5,0.45)
        set(ZOOM)
        if(SIZE AND MINE AND EXISTS ${CMAKE_SOURCE_DIR}/my_art/zoom.txt)
            file(STRINGS ${CMAKE_SOURCE_DIR}/my_art/zoom.txt ZOOM_LINES REGEX "^[ \t]*${stem}[ \t]")
            foreach(l ${ZOOM_LINES})
                string(REGEX REPLACE "^[ \t]*${stem}[ \t]+([0-9.]+).*$" "\\1" z "${l}")
                set(ZOOM zoom=${z})
                if(l MATCHES "[ \t]([0-9.]+,[0-9.]+)[ \t]*$")
                    list(APPEND ZOOM center=${CMAKE_MATCH_1})
                endif()
            endforeach()
        endif()
        if(SIZE AND MINE)
            execute_process(COMMAND ${Python3_EXECUTABLE} -I ${PORT}/tools/my_art.py ${MINE} ${DIR}/art-new/${name}
                                    ${SIZE} ${FIT} ${ZOOM}
                            RESULT_VARIABLE ART_FAILED)
            if(ART_FAILED)
                message(FATAL_ERROR "port/tools/my_art.py could not use my_art/${name}")
            endif()
        else()
            execute_process(COMMAND ${Python3_EXECUTABLE} -I ${PORT}/tools/art.py ${kind} ${DIR}/art-new/${name}
                            RESULT_VARIABLE ART_FAILED)
            if(ART_FAILED)
                message(FATAL_ERROR "port/tools/art.py ${kind} failed")
            endif()
        endif()
        file(COPY_FILE ${DIR}/art-new/${name} ${DIR}/${name} ONLY_IF_DIFFERENT)
        file(REMOVE ${DIR}/art-new/${name})
    endforeach()
    file(REMOVE_RECURSE ${DIR}/art-new)
    file(GLOB ART_SOURCES ${PORT}/data/art/* ${CMAKE_SOURCE_DIR}/my_art/*)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PORT}/tools/art.py ${ART_SOURCES})
endfunction()

# an executable of the host and one or more programs (arc and test, dc), with the front end told which
# the Xbox 360: no executable here. The little-endian world's objects (the host's layers, the programs, the front end)
# go into one archive, with the programs' fixed addresses as an object of absolute names and the C library's calls
# that write through a pointer renamed to the native layer's (tools/x360/archive.py, le_names.txt); build.py then
# links it with the native layer (port/x360/msbuild) into default.xex
function(cvs2_x360_archive TARGET OBJECTS DEFS)
    add_library(${TARGET}_front OBJECT ${FRONT_SOURCES} ${PORT}/sys/restart.c)
    target_include_directories(${TARGET}_front PRIVATE ${PORT}/include ${PORT}/render ${PORT}/snd ${PORT}/nl
                               ${PORT}/x360 ${PORT}/sdl ${PORT}/sys ${CMAKE_BINARY_DIR}/gen)
    target_compile_definitions(${TARGET}_front PRIVATE ${DEFS})
    target_compile_options(${TARGET}_front PRIVATE -O2 -std=gnu17 -fwrapv -fno-strict-aliasing -fsigned-char -Wall)
    # the logo and the ground for the screens before the game (port/sdl/front_art.c, front_ground.c)
    cvs2_art(${CMAKE_BINARY_DIR}/gen front_logo.h:c-logo front_ground.h:c-ground-640x480)
    set(DEFSYMS)
    foreach(p ${ARGN})
        list(APPEND DEFSYMS ${GEN}/${p}/host_defsyms.rsp)
    endforeach()
    set(XOUT ${CMAKE_BINARY_DIR}/x360)
    file(GENERATE OUTPUT ${XOUT}/${TARGET}_objects.txt
         CONTENT "$<JOIN:${OBJECTS};$<TARGET_OBJECTS:${TARGET}_front>,\n>\n")
    add_custom_command(OUTPUT ${XOUT}/${TARGET}.lib
        COMMAND ${Python3_EXECUTABLE} ${X360_TOOLS}/archive.py ${CMAKE_C_COMPILER} ${CMAKE_AR} ${XOUT}/${TARGET}.lib
                ${XOUT}/${TARGET}_objects.txt ${DEFSYMS}
        DEPENDS ${OBJECTS} ${TARGET}_front $<TARGET_OBJECTS:${TARGET}_front> ${DEFSYMS} ${XOUT}/${TARGET}_objects.txt
                ${X360_TOOLS}/archive.py ${X360_TOOLS}/le_names.txt ${X360_TOOLS}/elftool.py
        COMMENT "The little-endian world in one archive for default.xex")
    add_custom_target(${TARGET} ALL DEPENDS ${XOUT}/${TARGET}.lib)
endfunction()

function(cvs2_executable TARGET)
    set(HOST_LIBS cvs2_port cvs2_lib)
    set(OBJECTS ${CMAKE_BINARY_DIR}/${TARGET}_host.o $<TARGET_OBJECTS:cvs2_sys>)
    set(DEFS)
    foreach(p ${ARGN})
        list(APPEND OBJECTS ${CMAKE_BINARY_DIR}/${p}.o)
        if(p STREQUAL "dc")
            list(APPEND HOST_LIBS cvs2_dc)
            list(APPEND DEFS CVS2_DC)
        elseif(p STREQUAL "arc")
            list(APPEND DEFS CVS2_ARCADE)
        elseif(p STREQUAL "us")
            list(APPEND DEFS CVS2_US)
        endif()
    endforeach()
    # the host's layers as one relocatable too, between the span names (renamed host_span_*), so that
    # their data can be put back as it started
    set(HOST_RSP ${GEN}/${TARGET}_host.rsp)
    set(HOST_CONTENT "$<TARGET_OBJECTS:cvs2_span_begin>\n")
    set(HOST_DEPENDS cvs2_span_begin cvs2_span_end $<TARGET_OBJECTS:cvs2_span_begin> $<TARGET_OBJECTS:cvs2_span_end>)
    foreach(h ${HOST_LIBS})
        string(APPEND HOST_CONTENT "$<JOIN:$<TARGET_OBJECTS:${h}>,\n>\n")
        list(APPEND HOST_DEPENDS ${h} $<TARGET_OBJECTS:${h}>)
    endforeach()
    string(APPEND HOST_CONTENT "$<TARGET_OBJECTS:cvs2_span_end>\n")
    file(GENERATE OUTPUT ${HOST_RSP} CONTENT "${HOST_CONTENT}")
    set(RENAME)
    foreach(s data_begin data_end bss_begin bss_end)
        list(APPEND RENAME --redefine-sym ${SYM_PREFIX}span_${s}=${SYM_PREFIX}host_span_${s})
    endforeach()
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/${TARGET}_host.o
        COMMAND ${CVS2_RELOC_LINKER} -r -nostdlib ${RELOC_FLAGS} ${TRIG_WRAPS} @${HOST_RSP} -o ${GEN}/${TARGET}_host_all.o
        COMMAND ${CMAKE_OBJCOPY} ${RENAME} ${GEN}/${TARGET}_host_all.o ${CMAKE_BINARY_DIR}/${TARGET}_host.o
        DEPENDS ${HOST_DEPENDS} ${HOST_RSP}
        COMMENT "Making the host's layers one relocatable for ${TARGET}")
    set_source_files_properties(${CMAKE_BINARY_DIR}/${TARGET}_host.o PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    if(XBOX360)
        cvs2_x360_archive(${TARGET} "${OBJECTS}" "${DEFS}" ${ARGN})
        return()
    endif()
    add_executable(${TARGET} ${OBJECTS} ${FRONT_SOURCES} ${PORT}/sys/restart.c)
    if(CVS2_PGO_LINK)
        target_link_options(${TARGET} PRIVATE ${CVS2_PGO_LINK})
    endif()
    target_include_directories(${TARGET} PRIVATE ${PORT}/include ${PORT}/render ${PORT}/snd)
    target_compile_definitions(${TARGET} PRIVATE ${DEFS})
    target_link_libraries(${TARGET} PRIVATE cvs2_chdr)
    target_compile_options(${TARGET} PRIVATE -O2 -std=gnu17 -Wall ${HOST_FLOAT})
    foreach(p ${ARGN})
        # the addresses of the names the program keeps in place (NAME.sys_font_thd)
        target_link_options(${TARGET} PRIVATE @${GEN}/${p}/host_defsyms.rsp)
        set_property(TARGET ${TARGET} APPEND PROPERTY LINK_DEPENDS ${GEN}/${p}/host_defsyms.rsp)
    endforeach()
    if(NINTENDO_3DS)
        target_include_directories(${TARGET} PRIVATE ${PORT}/ctr ${PORT}/sdl)
        target_link_libraries(${TARGET} PRIVATE citro3d ctru m)
        if(OLD_3DS_TEST)
            target_compile_definitions(${TARGET} PRIVATE OLD_3DS_TEST=1)
            set(CIA_MODE -DTITLE=CVS2O3DS -DPRODUCT_CODE=CTR-H-CVSO -DUNIQUE_ID=0xF5C43 -DMODE_EXT=Legacy -DCPU_SPEED=268MHz
                -DL2_CACHE=false)
            set(TITLE "Capcom vs. SNK 2 O3DS")
            set(DESCRIPTION "Old 3DS test build")
        else()
            set(CIA_MODE -DTITLE=CVS2 -DPRODUCT_CODE=CTR-H-CVS2 -DUNIQUE_ID=0xF5C42 -DMODE_EXT=124MB -DCPU_SPEED=804MHz
                -DL2_CACHE=true)
            set(TITLE "Capcom vs. SNK 2")
            set(DESCRIPTION "NAOMI and Dreamcast port")
        endif()
        # division by zero gives 0, as SHC's code did (divzero_arm.c)
        foreach(fn __aeabi_idiv __aeabi_uidiv __aeabi_idivmod __aeabi_uidivmod ${GAME_ZONE_WRAPS})
            target_link_options(${TARGET} PRIVATE "-Wl,--wrap=${fn}")
        endforeach()
        # an allocation that fails stops the program, saying so (ctr_alloc.c)
        target_link_options(${TARGET} PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc)
        # the programs' .bss in one place outside the image, as one runs at a time: the room for the heap.
        # devkitARM's 3dsx.ld with port/ctr/programs_bss.ld after its end, found first by 3dsx.specs' -T 3dsx.ld
        # through -B; 2 MB below the game's RAM, which main_3ds.c maps
        set(LD_DIR ${CMAKE_BINARY_DIR}/ld)
        math(EXPR PBSS_BASE "${RAM_BASE} - 0x200000" OUTPUT_FORMAT HEXADECIMAL)
        file(READ ${DEVKITPRO}/devkitARM/arm-none-eabi/lib/3dsx.ld LD_SCRIPT)
        file(READ ${PORT}/ctr/programs_bss.ld LD_OVERLAY)
        string(REPLACE "@PBSS_BASE@" "${PBSS_BASE}" LD_OVERLAY "${LD_OVERLAY}")
        string(REPLACE "@PBSS_TOP@" "${CVS2_RAM_BASE}" LD_OVERLAY "${LD_OVERLAY}")
        string(FIND "${LD_SCRIPT}" "__end__ = ABSOLUTE(.) ;" LD_AT)
        if(LD_AT LESS 0)
            message(FATAL_ERROR "devkitARM's 3dsx.ld has no __end__ for port/ctr/programs_bss.ld")
        endif()
        string(REPLACE "__end__ = ABSOLUTE(.) ;" "__end__ = ABSOLUTE(.) ;\n${LD_OVERLAY}" LD_SCRIPT "${LD_SCRIPT}")
        file(WRITE ${LD_DIR}/3dsx.ld "${LD_SCRIPT}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PORT}/ctr/programs_bss.ld
                     ${DEVKITPRO}/devkitARM/arm-none-eabi/lib/3dsx.ld)
        target_link_options(${TARGET} PRIVATE -B${LD_DIR}/)
        target_compile_definitions(${TARGET} PRIVATE CTR_PBSS_BASE=${PBSS_BASE})
        # memcpy by ldm and stm with CVS2_MEMCPY_FAST=1 (ctr_memcpy.c)
        target_link_options(${TARGET} PRIVATE -Wl,--wrap=memcpy)
        # citro3d's GX queue, for CVS2_LIST_SPLIT to start it early (ctr_render.c)
        target_link_options(${TARGET} PRIVATE -Wl,--wrap=GX_BindQueue)
        target_link_options(${TARGET} PRIVATE -Wl,--no-enum-size-warning)
        target_link_options(${TARGET} PRIVATE ${TRIG_WRAPS})
        # the vertex shader, embedded as a header
        set(SHADERS ${CMAKE_BINARY_DIR}/shaders)
        add_custom_command(OUTPUT ${SHADERS}/ctr_render_shbin.h
            COMMAND ${CMAKE_COMMAND} -E make_directory ${SHADERS}
            COMMAND ${CTR_PICASSO} -o ${SHADERS}/ctr_render.shbin ${PORT}/ctr/ctr_render.v.pica
            COMMAND ${CMAKE_COMMAND} -DIN=${SHADERS}/ctr_render.shbin -DOUT=${SHADERS}/ctr_render_shbin.h
                    -DNAME=ctr_render_shbin -P ${PORT}/cmake/3ds-bin2c.cmake
            DEPENDS ${PORT}/ctr/ctr_render.v.pica ${PORT}/cmake/3ds-bin2c.cmake
            COMMENT "Assembling the 3DS renderer's shader")
        target_sources(${TARGET} PRIVATE ${SHADERS}/ctr_render_shbin.h)
        target_include_directories(${TARGET} PRIVATE ${SHADERS} ${PORT}/render)
        # the icon, the CIA's banner and its sound, made here from port/data/art (port/tools/art.py), beside the .rsf
        set(CIA_DIR ${CMAKE_BINARY_DIR}/cia)
        cvs2_art(${CIA_DIR} icon.png:ctr-icon banner.png:ctr-banner banner.wav:ctr-wav)
        # the logo for the bottom screen (port/sdl/front_art.c), and the ground for it and the top screen's pillars
        # (port/sdl/front_ground.c)
        cvs2_art(${CMAKE_BINARY_DIR}/gen front_logo.h:c-logo front_ground.h:c-ground-400x240)
        target_include_directories(${TARGET} PRIVATE ${CMAKE_BINARY_DIR}/gen)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PORT}/ctr/cia/cvs2.rsf)
        file(READ ${PORT}/ctr/cia/cvs2.rsf RSF)
        if(CVS2_PROF)
            # the profiler's builds may read the CPU's performance counters (CVS2_PERFCTR=1)
            string(REPLACE "    OutputDebugString: 61" "    OutputDebugString: 61\n    ControlPerformanceCounter: 62"
                   RSF "${RSF}")
        endif()
        file(WRITE ${CIA_DIR}/${TARGET}.rsf "${RSF}")
        ctr_create_3dsx(${TARGET} "${TITLE}" "${DESCRIPTION}" ${CIA_DIR}/icon.png)
        ctr_create_cia(${TARGET} "${TITLE}" "${DESCRIPTION}" ${CIA_DIR} ${CIA_DIR}/icon.png ${CIA_MODE})
    elseif(PSP)
        target_include_directories(${TARGET} PRIVATE ${PORT}/psp ${PORT}/sdl)
        # the custom firmware's calls: the crash handler (psp_crash.c) and the clock
        target_link_libraries(${TARGET} PRIVATE pspgu pspge pspdisplay pspctrl psppower pspaudio pspdebug pspkubridge
                              pspsystemctrl_user pspdmac m)
        # an allocation that fails is logged (psp_mem.c)
        target_link_options(${TARGET} PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc ${TRIG_WRAPS}
                            -Wl,-Map=${CMAKE_BINARY_DIR}/${TARGET}.map)
        # the routines run most first, in as few cache lines as they fit (port/tools/psp_order.py makes the list)
        if(CVS2_PSP_ORDER)
            target_link_options(${TARGET} PRIVATE -Wl,--section-ordering-file=${PORT}/psp/hot_text.ld)
            set_property(TARGET ${TARGET} APPEND PROPERTY LINK_DEPENDS ${PORT}/psp/hot_text.ld)
        endif()
        # the whole of a 64 MB model's memory (PARAM.SFO's MEMSIZE=1)
        # the XMB's icon and background, made here from port/data/art (port/tools/art.py), and its music (art.py
        # psp-snd0 made port/psp/SND0.AT3: it needs atracdenc)
        cvs2_art(${CMAKE_BINARY_DIR} icon0.png:psp-icon0 pic1.png:psp-pic1)
        # the logo for the menus (port/sdl/front_art.c), and the ground for them and the pillars (port/sdl/front_ground.c)
        cvs2_art(${CMAKE_BINARY_DIR}/gen front_logo.h:c-logo front_ground.h:c-ground-480x272)
        target_include_directories(${TARGET} PRIVATE ${CMAKE_BINARY_DIR}/gen)
        create_pbp_file(TARGET ${TARGET} TITLE "${CVS2_PSP_TITLE}" VERSION 01.00 MEMSIZE 1
                        ICON_PATH ${CMAKE_BINARY_DIR}/icon0.png BACKGROUND_PATH ${CMAKE_BINARY_DIR}/pic1.png
                        MUSIC_PATH ${PORT}/psp/SND0.AT3)
    else()
        target_link_libraries(${TARGET} PRIVATE ${SDL_LIBS} m)
        if(CVS2_MISTER)
            target_include_directories(${TARGET} PRIVATE ${PORT}/mister ${PORT}/sdl)
            target_link_libraries(${TARGET} PRIVATE pthread dl)
        endif()
        if(CVS2_SDL3)
            target_compile_definitions(${TARGET} PRIVATE CVS2_SDL3 RD_SDL3)
        endif()
        if(NOT CVS2_MISTER)
            # the logo for the borders' art (port/sdl/front_art.c), and the ground for the screens before the game
            # (main_sdl.c's chooser and stops, port/sdl/front_ground.c)
            cvs2_art(${CMAKE_BINARY_DIR}/gen front_logo.h:c-logo front_ground.h:c-ground-640x480)
            target_include_directories(${TARGET} PRIVATE ${CMAKE_BINARY_DIR}/gen)
        endif()
        if(VITA)
            target_include_directories(${TARGET} PRIVATE ${PORT}/vita ${PORT}/sdl ${VITA_SDL_INCLUDE})
            target_link_options(${TARGET} PRIVATE -Wl,-Map=${CMAKE_BINARY_DIR}/${TARGET}.map
                                -Wl,--wrap=shark_compile_shader_extended)  # a shader that fails, logged (main_vita.c)
            # the disc's files read with sceIo, one request a read (port/vita/vita_io.c)
            target_link_options(${TARGET} PRIVATE
                -Wl,--wrap=fopen,--wrap=fread,--wrap=fwrite,--wrap=fseek,--wrap=ftell,--wrap=fclose,--wrap=ferror
                -Wl,--wrap=feof,--wrap=setvbuf)
            # the game's RAM as a section of the data segment, with each program's kept names relative to it
            set(RAM_INCLUDES "")
            foreach(p ${ARGN})
                string(APPEND RAM_INCLUDES "    INCLUDE ${GEN}/${p}/host_ram.ld\n")
                set_property(TARGET ${TARGET} APPEND PROPERTY LINK_DEPENDS ${GEN}/${p}/host_ram.ld)
            endforeach()
            configure_file(${PORT}/vita/ram.ld.in ${GEN}/${TARGET}_ram.ld @ONLY)
            target_link_options(${TARGET} PRIVATE -Wl,-T,${GEN}/${TARGET}_ram.ld)
            set_property(TARGET ${TARGET} APPEND PROPERTY LINK_DEPENDS ${GEN}/${TARGET}_ram.ld)
            # the bubble and the LiveArea, made here from port/data/art (port/tools/art.py)
            set(VITA_ART ${CMAKE_BINARY_DIR}/sce_sys)
            cvs2_art(${VITA_ART} icon0.png:vita-icon0 bg.png:vita-bg startup.png:vita-startup border.png:vita-border)
            file(MAKE_DIRECTORY ${VITA_ART}/livearea/contents)
            configure_file(${PORT}/vita/template.xml ${VITA_ART}/livearea/contents/template.xml COPYONLY)
            # the bubble options menu update history: the port credits (app_ver as the VPK version)
            file(MAKE_DIRECTORY ${VITA_ART}/changeinfo)
            configure_file(${PORT}/vita/changeinfo.xml.in ${VITA_ART}/changeinfo/changeinfo.xml @ONLY)
            # unsafe: the update history goes in ux0:patch (vita_sys.c), which a safe app cannot reach
            vita_create_self(${TARGET}.self ${TARGET} UNSAFE)
            vita_create_vpk(${TARGET}.vpk ${CVS2_VITA_TITLEID} ${TARGET}.self VERSION ${CVS2_VITA_VERSION}
                            NAME "${CVS2_VITA_TITLE}"
                            FILE ${VITA_ART}/icon0.png sce_sys/icon0.png
                                 ${VITA_ART}/bg.png sce_sys/livearea/contents/bg.png
                                 ${VITA_ART}/startup.png sce_sys/livearea/contents/startup.png
                                 ${VITA_ART}/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
                                 ${VITA_ART}/changeinfo/changeinfo.xml sce_sys/changeinfo/changeinfo.xml
                                 ${VITA_ART}/border.png border.png
                                 ${PORT}/dist/cvs2.cfg cvs2.cfg.sample)
        endif()
        if(WIN32)
            # no console of its own (console_win32.c)
            set_target_properties(${TARGET} PROPERTIES WIN32_EXECUTABLE ON)
            # a fixed load address, so the RAM at CVS2_RAM_BASE stays free and runs are repeatable
            target_link_options(${TARGET} PRIVATE "-Wl,--disable-dynamicbase"
                -Wl,--major-os-version,6,--minor-os-version,0,--major-subsystem-version,6,--minor-subsystem-version,0
                -Wl,--nxcompat,--tsaware)
            # ld takes the header's time from SOURCE_DATE_EPOCH
            set_target_properties(${TARGET} PROPERTIES C_LINKER_LAUNCHER "${CMAKE_COMMAND};-E;env;SOURCE_DATE_EPOCH=${BUILD_EPOCH}")
            if(CMAKE_SIZEOF_VOID_P EQUAL 4)
                # 4 GB of addresses on 64-bit Windows, not 2: the GPU driver's room at large frames
                target_link_options(${TARGET} PRIVATE -Wl,--large-address-aware)
            endif()
            # the icon and the version that Explorer shows
            if("${TARGET}" STREQUAL "cvs2dc")
                set(RC_DESCRIPTION "Capcom vs. SNK 2 port (Dreamcast version)")
            else()
                set(RC_DESCRIPTION "Capcom vs. SNK 2 port (arcade and Dreamcast versions)")
            endif()
            # the window's icon, made here from port/data/art (port/tools/art.py)
            cvs2_art(${CMAKE_BINARY_DIR} cvs2.ico:win-ico)
            set(RC_ICON ${CMAKE_BINARY_DIR}/cvs2.ico)
            set(RC_ICON_LINE "1 ICON \"${RC_ICON}\"")
            set(RC_V1 0)
            set(RC_V2 0)
            set(RC_V3 0)
            if(CVS2_VERSION MATCHES "^v?([0-9]+)\\.([0-9]+)(\\.([0-9]+))?")
                set(RC_V1 ${CMAKE_MATCH_1})
                set(RC_V2 ${CMAKE_MATCH_2})
                if(CMAKE_MATCH_4)
                    set(RC_V3 ${CMAKE_MATCH_4})
                endif()
            endif()
            configure_file(${PORT}/sdl/cvs2.rc.in ${CMAKE_BINARY_DIR}/${TARGET}.rc @ONLY)
            target_sources(${TARGET} PRIVATE ${CMAKE_BINARY_DIR}/${TARGET}.rc)
            set_property(SOURCE ${CMAKE_BINARY_DIR}/${TARGET}.rc APPEND PROPERTY OBJECT_DEPENDS ${RC_ICON})
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
            # libgcc's division helpers, through port/sys/divzero_arm.c
            target_link_options(${TARGET} PRIVATE
                -Wl,--wrap=__aeabi_idiv,--wrap=__aeabi_uidiv,--wrap=__aeabi_idivmod,--wrap=__aeabi_uidivmod)
        endif()
        if(LINUX_X86 AND CVS2_SDL3)
            # SDL beside the executables
            set_target_properties(${TARGET} PROPERTIES INSTALL_RPATH "$ORIGIN")
        endif()
    endif()
endfunction()

# both versions, the arcade's unless the command line says --dc
set(ARCADE_PROGRAMS arc test)
if(US)
    list(APPEND ARCADE_PROGRAMS us)
endif()
if(PSP)
    cvs2_executable(cvs2dc dc)
elseif(VITA)
    cvs2_executable(cvs2 dc)        # the Dreamcast version alone, in the VPK's eboot
elseif(XBOX360)
    cvs2_executable(cvs2 dc)        # the Dreamcast version alone, in default.xex
elseif(CVS2_DC)
    cvs2_executable(cvs2 ${ARCADE_PROGRAMS} dc)
else()
    cvs2_executable(cvs2 ${ARCADE_PROGRAMS})
endif()
# the Dreamcast alone, while its host layer is young
if(CVS2_DC AND NOT NINTENDO_3DS AND NOT PSP AND NOT VITA AND NOT XBOX360)
    cvs2_executable(cvs2dc dc)
endif()

set(INSTALL_TARGETS cvs2)
if(CVS2_DC)
    list(APPEND INSTALL_TARGETS cvs2dc)
endif()
# cmake --install BUILD --prefix FOLDER: the executables, SDL's DLL (on x86 Linux its .so), PLAYING.md and
# cvs2.cfg (unless there is one)
if(WIN32)
    get_filename_component(TOOL_BIN ${CMAKE_C_COMPILER} DIRECTORY)
    set(DLL_DIRS ${TOOL_BIN})
    if(TARGET SDL3::SDL3-shared)
        get_target_property(SDL_DLL SDL3::SDL3-shared LOCATION)
        get_filename_component(SDL_BIN ${SDL_DLL} DIRECTORY)
        list(PREPEND DLL_DIRS ${SDL_BIN})
    endif()
    install(TARGETS ${INSTALL_TARGETS}
            RUNTIME_DEPENDENCIES
                DIRECTORIES ${DLL_DIRS}
                PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
                POST_EXCLUDE_REGEXES "[Ss][Yy][Ss][Tt][Ee][Mm]32" "[Ss][Yy][Ss][Ww][Oo][Ww]64"
            RUNTIME DESTINATION .)
elseif(NOT NINTENDO_3DS AND NOT PSP AND NOT VITA AND NOT XBOX360)
    install(TARGETS ${INSTALL_TARGETS} RUNTIME DESTINATION .)
    if(LINUX_X86 AND TARGET SDL3::SDL3-shared)
        get_target_property(SDL_CONFIGS SDL3::SDL3-shared IMPORTED_CONFIGURATIONS)
        list(GET SDL_CONFIGS 0 SDL_CONFIG)
        get_target_property(SDL_SO SDL3::SDL3-shared IMPORTED_LOCATION_${SDL_CONFIG})
        get_target_property(SDL_SONAME SDL3::SDL3-shared IMPORTED_SONAME_${SDL_CONFIG})
        install(FILES ${SDL_SO} DESTINATION . RENAME ${SDL_SONAME})
    endif()
endif()
if(NOT NINTENDO_3DS AND NOT PSP AND NOT VITA AND NOT XBOX360)
    install(FILES ${PORT}/dist/PLAYING.md DESTINATION .)
    install(CODE "if(NOT EXISTS \"\${CMAKE_INSTALL_PREFIX}/cvs2.cfg\")
        file(INSTALL \"${PORT}/dist/cvs2.cfg\" DESTINATION \"\${CMAKE_INSTALL_PREFIX}\")
    endif()")
endif()

# the Media Engine test (port/psp/me_test.c): its own EBOOT, in me/, for a test folder of its own
if(PSP)
    add_executable(cvs2me ${PORT}/psp/me_test.c ${PORT}/psp/psp_me.c)
    target_compile_options(cvs2me PRIVATE -O2 -Wall)
    target_link_libraries(cvs2me PRIVATE pspdebug pspdisplay pspge pspctrl psppower pspkubridge pspsystemctrl_user)
    create_pbp_file(TARGET cvs2me TITLE "CVS2 TEST ME spike 7" VERSION 01.00 MEMSIZE 1 OUTPUT_DIR ${CMAKE_BINARY_DIR}/me)
endif()
