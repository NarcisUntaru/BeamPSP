cmake_minimum_required(VERSION 3.16)

project(BeamPSP C)

set(CMAKE_C_STANDARD 11)

add_executable(BeamPSP
    src/main.c
    src/ir/irda.c
    src/ir/modulator.c
    src/ir/protocol.c
    src/ir/sender.c
    src/ir/encode.c
    src/ir/capture.c
    src/ir/decode.c
    src/ir/irrx.c
    src/ir/encoders/nec.c
    src/ir/encoders/rc5.c
    src/ir/encoders/rc6.c
    src/ir/encoders/samsung.c
    src/ir/encoders/sony.c
    src/storage/remote.c
    src/storage/library.c
    src/storage/learned.c
    src/storage/settings.c
    src/gfx/gfx.c
    src/ui/ui.c
    src/ui/layout.c
    src/ui/osk.c
    src/util/log.c
    src/diag/kmod.c
)

target_compile_options(BeamPSP PRIVATE -Wall -Wextra -O2)

target_link_libraries(BeamPSP PRIVATE
    intrafont
    pspdebug
    pspgu
    pspdisplay
    pspge
    pspctrl
    psppower
    pspkubridge
    pspsystemctrl_user
    # Keep psputility last: libc pulls in more sceUtility stubs and they
    # must stay contiguous or psp-fixup-imports fails.
    psputility
)

# Preview build for PPSSPP (tools/preview.sh): scripted key presses and
# screenshots of every screen. Never deploy it to the real PSP.
option(BEAMPSP_PREVIEW "Build the UI preview driver" OFF)
if(BEAMPSP_PREVIEW)
    target_compile_definitions(BeamPSP PRIVATE BEAMPSP_PREVIEW=1)
endif()

# Generate EBOOT.PBP (PARAM.SFO + stripped binary)
create_pbp_file(
    TARGET BeamPSP
    TITLE "BeamPSP"
    ICON_PATH ${CMAKE_CURRENT_SOURCE_DIR}/assets/ICON0.png
    BACKGROUND_PATH ${CMAKE_CURRENT_SOURCE_DIR}/assets/PIC1.png
    BUILD_PRX
)
