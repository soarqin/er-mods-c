# Initialize the output directory without replacing the player's settings.
if(NOT EXISTS "${destination}")
    configure_file("${source}" "${destination}" COPYONLY)
endif()
