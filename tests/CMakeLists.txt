enable_language(ASM_NASM)

add_executable(test_scanner test_scanner.c)
target_include_directories(test_scanner PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_scanner PRIVATE process)
add_test(NAME scanner COMMAND test_scanner)

add_executable(test_vdf test_vdf.c)
target_include_directories(test_vdf PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_vdf PRIVATE steam)
add_test(NAME vdf COMMAND test_vdf)

add_executable(test_autoloot test_autoloot.c test_autoloot.asm
    ${CMAKE_SOURCE_DIR}/src/mods/autoloot/exec_buttom_action_param_filter.asm)
add_test(NAME autoloot_registers COMMAND test_autoloot)

add_executable(test_steam_api test_steam_api.c)
target_include_directories(test_steam_api PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_steam_api PRIVATE steam)
add_test(NAME steam_api_unavailable COMMAND test_steam_api)

add_executable(test_nightreign_graces test_nightreign_graces.c
    ${CMAKE_SOURCE_DIR}/src/mods/nightreign_graces/game.c)
target_include_directories(test_nightreign_graces PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_nightreign_graces PRIVATE process)
add_test(NAME nightreign_graces COMMAND test_nightreign_graces)

add_executable(test_er_param test_er_param.c
    ${CMAKE_SOURCE_DIR}/src/mods/er_param/src/pointers.c
    ${CMAKE_SOURCE_DIR}/src/mods/almighty_kale/src/talkscript_utils.c)
target_include_directories(test_er_param PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_er_param PRIVATE er_param::headers process)
add_test(NAME er_param COMMAND test_er_param)

set(OVERLAY_SRC ${CMAKE_SOURCE_DIR}/src/mods/er_overlay/src)
add_executable(test_overlay_scan test_overlay_scan.c ${OVERLAY_SRC}/scan.c)
target_include_directories(test_overlay_scan PRIVATE ${CMAKE_SOURCE_DIR}/src ${OVERLAY_SRC})
target_link_libraries(test_overlay_scan PRIVATE process er_overlay::headers)
add_test(NAME overlay_scan_invalid COMMAND test_overlay_scan)

set(MAP_SRC ${CMAKE_SOURCE_DIR}/src/mods/minimap/src)
# Explicit offline playtest only. Never include this DLL in normal builds or releases.
add_library(overlay_probe SHARED EXCLUDE_FROM_ALL overlay_probe/probe.c
    ${OVERLAY_SRC}/scan.c ${OVERLAY_SRC}/state.c ${OVERLAY_SRC}/files.c ${MAP_SRC}/data.c)
target_include_directories(overlay_probe PRIVATE ${CMAKE_SOURCE_DIR}/src ${OVERLAY_SRC} ${MAP_SRC} overlay_probe)
target_compile_definitions(overlay_probe PRIVATE ER_OVERLAY_PROBE)
target_link_libraries(overlay_probe PRIVATE er_overlay::headers er_param::headers minhook process bcrypt)
set_target_properties(overlay_probe PROPERTIES PREFIX "")
add_executable(test_minimap test_minimap.c ${MAP_SRC}/assets.c ${MAP_SRC}/gfx.c ${MAP_SRC}/settings.c)
target_include_directories(test_minimap PRIVATE ${MAP_SRC})
target_link_libraries(test_minimap PRIVATE er_overlay::headers)
add_test(NAME minimap COMMAND test_minimap)
set_tests_properties(minimap PROPERTIES WORKING_DIRECTORY "${MAP_SRC}/..")

add_executable(test_overlay_render test_overlay_render.c)
add_dependencies(test_overlay_render extdll_er_overlay)
target_include_directories(test_overlay_render PRIVATE ${CMAKE_BINARY_DIR}/src/mods/er_overlay)
target_link_libraries(test_overlay_render PRIVATE er_overlay::headers d3d12 dxgi dxguid gdi32)
add_test(NAME overlay_render COMMAND test_overlay_render)

add_executable(test_minimap_data test_minimap_data.c ${MAP_SRC}/data.c)
target_include_directories(test_minimap_data PRIVATE ${MAP_SRC})
target_link_libraries(test_minimap_data PRIVATE er_overlay::headers er_param::headers)
add_test(NAME minimap_data COMMAND test_minimap_data)

add_executable(test_overlay_api test_overlay_api.c)
target_link_libraries(test_overlay_api PRIVATE er_overlay::headers)
add_dependencies(test_overlay_api extdll_er_overlay extdll_minimap)
add_test(NAME overlay_api COMMAND test_overlay_api $<TARGET_FILE:extdll_er_overlay> $<TARGET_FILE:extdll_minimap>)

add_executable(test_map_assets test_map_assets.c ${MAP_SRC}/resources.c ${MAP_SRC}/assets.c ${MAP_SRC}/gfx.c)
target_include_directories(test_map_assets PRIVATE ${MAP_SRC})
target_link_libraries(test_map_assets PRIVATE er_overlay::headers)
add_test(NAME map_assets COMMAND test_map_assets)

add_executable(test_overlay_state test_overlay_state.c ${OVERLAY_SRC}/state.c)
target_include_directories(test_overlay_state PRIVATE ${OVERLAY_SRC})
target_link_libraries(test_overlay_state PRIVATE er_overlay::headers)
add_test(NAME overlay_state COMMAND test_overlay_state)

add_executable(test_overlay_frame test_overlay_frame.c)
target_include_directories(test_overlay_frame PRIVATE ${CMAKE_SOURCE_DIR}/src ${OVERLAY_SRC})
target_link_libraries(test_overlay_frame PRIVATE er_overlay::headers minhook)
add_test(NAME overlay_frame COMMAND test_overlay_frame)
