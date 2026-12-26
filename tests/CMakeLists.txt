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
