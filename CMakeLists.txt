cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS ${CMAKE_SOURCE_DIR}/framework/components)

# ── Board selection ──────────────────────────────────────────────────────────
# Default (no BOARD given): ESP32-S3-Touch-LCD-2, using the committed sdkconfig.
# ESP32-S3-Touch-LCD-3.5: build in its own directory with
#     idf.py -B build-lcd35 -DBOARD=lcd35 build
# which uses sdkconfig.lcd35 and layers sdkconfig.defaults.lcd35 on the defaults.
if(BOARD STREQUAL "lcd35")
    set(SDKCONFIG "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.lcd35")
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.defaults.lcd35")
elseif(DEFINED BOARD AND NOT BOARD STREQUAL "" AND NOT BOARD STREQUAL "lcd2")
    message(FATAL_ERROR "Unknown BOARD='${BOARD}'. Use lcd2 (default) or lcd35.")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(my_app)

# After the build produces <project>.bin, create a versioned copy alongside it.
# PROJECT_VER is populated automatically from version.txt by ESP-IDF's project.cmake.
# Result: build/my_app-0.1.0.bin
add_custom_command(
    TARGET app
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
        "${CMAKE_BINARY_DIR}/${PROJECT_NAME}.bin"
        "${CMAKE_BINARY_DIR}/${PROJECT_NAME}-${PROJECT_VER}.bin"
    VERBATIM
    COMMENT "OTA binary → ${PROJECT_NAME}-${PROJECT_VER}.bin"
)
