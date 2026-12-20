cmake_minimum_required(VERSION 3.20)
file(STRINGS VERSION MINISH_VERSION LIMIT_COUNT 1)
project(minish_cap_psp LANGUAGES C CXX)
if(NOT PSP)
    message(FATAL_ERROR "Configure with psp-cmake, or run ./build.sh")
endif()
set(TMC_ROOT "${CMAKE_CURRENT_LIST_DIR}")

file(GLOB TMC_ACTOR_SOURCES CONFIGURE_DEPENDS
    "${TMC_ROOT}/src/engine/src/playerItem/*.c"
    "${TMC_ROOT}/src/engine/src/enemy/*.c"
    "${TMC_ROOT}/src/engine/src/npc/*.c"
    "${TMC_ROOT}/src/engine/src/object/*.c"
    "${TMC_ROOT}/src/engine/src/projectile/*.c"
    "${TMC_ROOT}/src/engine/src/manager/*.c"
    "${TMC_ROOT}/src/engine/src/item/*.c"
    "${TMC_ROOT}/src/engine/src/subtask/*.c"
    "${TMC_ROOT}/src/engine/src/menu/*.c"
    "${TMC_ROOT}/src/engine/src/worldEvent/*.c"
)

file(GLOB AGBPLAY_SOURCES CONFIGURE_DEPENDS "${TMC_ROOT}/src/third_party/agbplay_core/*.cpp")

set(TMC_ENGINE_SOURCES
    src/engine/src/main.c src/engine/src/common.c src/engine/src/interrupts.c src/engine/src/game.c src/engine/src/title.c src/engine/src/fileselect.c
    src/engine/src/flags.c src/engine/src/save.c src/engine/src/fade.c src/engine/src/color.c src/engine/src/vram.c src/engine/src/screenTileMap.c
    src/engine/src/message.c src/engine/src/text.c src/engine/src/sound.c
    src/engine/src/script.c src/engine/src/scroll.c src/engine/src/room.c src/engine/src/roomInit.c src/engine/src/entity.c src/engine/src/physics.c
    src/engine/src/collision.c src/engine/src/movement.c src/engine/src/affine.c src/engine/src/sineTable.c src/engine/src/ui.c
    src/engine/src/player.c src/engine/src/playerUtils.c src/engine/src/playerHitbox.c src/engine/src/playerItem.c
    src/engine/src/playerItemUtils.c src/engine/src/playerItemDefinitions.c src/engine/src/enemy.c src/engine/src/enemyUtils.c
    src/engine/src/npc.c src/engine/src/npcUtils.c src/engine/src/npcFunctions.c src/engine/src/npcDefinitions.c src/engine/src/object.c
    src/engine/src/objectUtils.c src/engine/src/objectDefinitions.c src/engine/src/enemyUpdate.c src/engine/src/projectile.c
    src/engine/src/projectileUtils.c src/engine/src/projectileUpdate.c src/engine/src/manager.c src/engine/src/item.c
    src/engine/src/itemUtils.c src/engine/src/itemDefinitions.c src/engine/src/itemMetaData.c src/engine/src/subtask.c
    src/engine/src/cutscene.c src/engine/src/backgroundAnimations.c src/engine/src/beanstalkSubtask.c
    src/engine/src/enterPortalSubtask.c src/engine/src/gameOverTask.c src/engine/src/gameUtils.c src/engine/src/gameData.c
    src/engine/src/kinstone.c src/engine/src/droptables.c src/engine/src/demo.c src/engine/src/debug.c src/engine/src/flagDebug.c
    src/engine/src/staffroll.c src/engine/src/data/figurineMenuData.c src/engine/src/data/hitbox.c
    src/engine/src/data/areaMetadata.c src/engine/src/data/caveBorderMapData.c src/engine/src/data/data_080046A4.c
    src/engine/src/data/mapActTileToSurfaceType.c src/engine/src/data/objPalettes.c
    src/engine/src/data/screenTransitions.c src/engine/src/data/transitions.c src/engine/src/code_08049CD4.c
    src/engine/src/code_08049DF4.c src/engine/src/code_0805EC04.c
)
list(TRANSFORM TMC_ENGINE_SOURCES PREPEND "${TMC_ROOT}/")

set(TMC_PORT_SOURCES
    src/port/port_bios.c src/port/port_debug_verbose.c src/port/port_inline_ptrs.c
    src/port/port_script_addrs.c src/port/port_offset_remap.c src/port/port_rom.c
    src/port/port_region_data.c
    src/port/port_bottle_compat.c
    src/port/port_bomb_compat.c
    src/port/port_cloud_tops_fight.c
    src/port/port_vaati_progress.c
    src/port/port_stubs.c src/port/stubs_autogen.c src/port/data_stubs_autogen.c
    src/port/rom_tables.c src/port/rom_tables_data.c src/port/flag_remap_generated.c src/port/port_rom_tables.c
    src/port/port_linked_stubs.c src/port/port_widescreen.c src/port/port_figurines.c src/port/port_draw.c
    src/port/port_gba_mem.c src/port/port_hdma.c src/port/port_save.c src/port/port_softslots.c
    src/port/port_dump_state.c
    src/port/port_roll_attack_macro.c
    src/port/port_filter.c src/port/port_animation.c src/port/port_math.c
    src/port/port_text_render.c src/port/port_gameplay_stubs.c src/port/port_m4a_stubs.c
    src/port/port_room_funcs.c src/port/port_script_funcs.c src/port/port_analog_movement.c
    src/port/port_m4a_backend.cpp src/port/port_m4a_mixdown.c src/port/generated_sounds_embed.cpp
    src/port/ppu/src/virtuappu.c src/port/ppu/src/mode1.c
)
list(TRANSFORM TMC_PORT_SOURCES PREPEND "${TMC_ROOT}/")


file(GLOB PSP_SOURCES CONFIGURE_DEPENDS "psp/source/*.c" "psp/compat/*.c")
option(MINISH_TEST "Automated tests: button scripts, screenshots, room tour" OFF)
if(MINISH_TEST)
    list(APPEND PSP_SOURCES psp/test/tour_psp.c psp/test/autoplay_psp.c "${TMC_ROOT}/src/port/port_debug_actions.c")
endif()
add_executable(minish ${TMC_ENGINE_SOURCES} ${TMC_ACTOR_SOURCES} ${TMC_PORT_SOURCES} ${AGBPLAY_SOURCES} ${PSP_SOURCES})
target_include_directories(minish PRIVATE "${TMC_ROOT}/psp/source" "${TMC_ROOT}/psp/compat"
    "${TMC_ROOT}" "${TMC_ROOT}/src/engine/include" "${TMC_ROOT}/src/port"
    "${TMC_ROOT}/src/port/ppu/include" "${TMC_ROOT}/src/third_party/agbplay_core"
    "${TMC_ROOT}/src/offsets/USA")
target_compile_definitions(minish PRIVATE
    PC_PORT NON_MATCHING USE_HDMA TMC_3DS TMC_PSP GBA_ROM_WINDOW_END=0x09000000u MULTI_REGION USA ENGLISH REVISION=0
    MODE1_GBA_WIDTH=240 MODE1_GBA_HEIGHT=160 TMC_PORT_VERSION="${MINISH_VERSION}" TMC_PC_VERSION="${MINISH_VERSION}")
if(MINISH_TEST)
    target_compile_definitions(minish PRIVATE MINISH_TEST)
    target_link_options(minish PRIVATE -Wl,--allow-multiple-definition)
endif()
set_target_properties(minish PROPERTIES C_STANDARD 11 C_EXTENSIONS YES CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES)
# The game code relies on GBA compiler behaviour: no strict aliasing, wrapping integers.
target_compile_options(minish PRIVATE -include region.h -O2 -G0 -fomit-frame-pointer -ffunction-sections -fdata-sections
    -fno-strict-aliasing -fwrapv -fno-strict-overflow -w $<$<COMPILE_LANGUAGE:C>:-fno-math-errno>)
set_source_files_properties("${TMC_ROOT}/src/port/port_m4a_backend.cpp" "${TMC_ROOT}/src/port/port_m4a_mixdown.c" ${AGBPLAY_SOURCES}
    PROPERTIES COMPILE_OPTIONS "-O3;-ffast-math")
set_source_files_properties("${TMC_ROOT}/src/port/ppu/src/mode1.c" "${TMC_ROOT}/psp/source/xbrz_psp.c" PROPERTIES COMPILE_OPTIONS "-O3")
# 0x09000000: below it, PSP memory has the same addresses as the GBA cartridge (docs/HOW_IT_WORKS.md).
target_link_options(minish PRIVATE -Wl,--gc-sections -Wl,-Map=minish.map -Wl,-Ttext-segment=0x09000000 -Wl,-T,${TMC_ROOT}/psp/psp.ld)
target_link_libraries(minish PRIVATE pspdebug pspfpu pspgum pspgu pspge pspdisplay pspctrl psppower pspaudio psprtc psputility pspvfpu m)

set(MINISH_ICON "${TMC_ROOT}/psp/art/ICON0.PNG" CACHE FILEPATH "144x80 menu icon")
set(MINISH_BACKGROUND "${TMC_ROOT}/psp/art/PIC1.PNG" CACHE FILEPATH "480x272 menu background")
create_pbp_file(TARGET minish TITLE "Zelda - The Minish Cap" MEMSIZE 1
    ICON_PATH "${MINISH_ICON}" BACKGROUND_PATH "${MINISH_BACKGROUND}" OUTPUT_DIR ${CMAKE_BINARY_DIR}/pbp)

# buttons.prx: kernel module that reads the music-note button
add_prx_module(buttons psp/buttons/buttons.c psp/buttons/exports.exp)
target_compile_options(buttons PRIVATE -O2 -G0 -mno-abicalls -fno-pic)
target_link_libraries(buttons PRIVATE -nostdlib pspmodinfo pspctrl_driver pspkernel)
add_custom_command(TARGET buttons POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy
    $<TARGET_FILE:buttons>.prx ${CMAKE_BINARY_DIR}/pbp/buttons.prx)
add_dependencies(buttons minish)
