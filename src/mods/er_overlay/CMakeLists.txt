add_library(er_overlay_headers INTERFACE)
target_include_directories(er_overlay_headers INTERFACE include)
add_library(er_overlay::headers ALIAS er_overlay_headers)

get_filename_component(sdk_root "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]" ABSOLUTE)
file(GLOB sdk_bins "${sdk_root}/bin/*/x64" "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/*/x64")
find_program(OVERLAY_FXC fxc HINTS "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64" ${sdk_bins})
if(NOT OVERLAY_FXC)
    message(FATAL_ERROR "Install the Windows SDK shader tools or set OVERLAY_FXC to fxc.exe")
endif()
foreach(stage vs ps)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/${stage}.h")
    add_custom_command(OUTPUT "${out}"
        COMMAND "${OVERLAY_FXC}" /nologo /O3 /Qstrip_debug /Qstrip_reflect /T ${stage}_5_0 /E ${stage}
            /Vn shader_${stage} /Fh "${out}" "${CMAKE_CURRENT_SOURCE_DIR}/src/quad.hlsl"
        DEPENDS src/quad.hlsl VERBATIM)
    list(APPEND shaders "${out}")
endforeach()
add_project(extdll_er_overlay SHARED src/config.c src/provider.c src/scan.c src/files.c src/state.c src/scene.c src/render.c ${shaders}
    LANGUAGES C FOLDER extdlls OUTPUT_SUBDIR dll NO_PREFIX OUTPUT_NAME er_overlay)
target_include_directories(extdll_er_overlay PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(extdll_er_overlay PRIVATE er_overlay::headers process minhook d3d12 gdi32 inih version)
add_custom_command(TARGET extdll_er_overlay POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-Dsource=${CMAKE_CURRENT_SOURCE_DIR}/er_overlay.ini"
        "-Ddestination=$<TARGET_FILE_DIR:extdll_er_overlay>/er_overlay.ini"
        -P "${CMAKE_SOURCE_DIR}/cmake/CopyDefault.cmake" VERBATIM)
