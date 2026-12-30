add_project(extdll_minimap SHARED src/main.c src/settings.c src/render.c src/data.c src/gfx.c src/assets.c src/resources.c
    LANGUAGES C FOLDER extdlls OUTPUT_SUBDIR dll NO_PREFIX OUTPUT_NAME minimap)
target_link_libraries(extdll_minimap PRIVATE er_overlay::headers er_param::headers)
add_custom_command(TARGET extdll_minimap POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-Dsource=${CMAKE_CURRENT_SOURCE_DIR}/minimap.ini"
        "-Ddestination=$<TARGET_FILE_DIR:extdll_minimap>/minimap.ini"
        -P "${CMAKE_SOURCE_DIR}/cmake/CopyDefault.cmake" VERBATIM)
