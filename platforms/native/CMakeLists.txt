option(BUILD_STATIC "Build static executable." ON)

if(BUILD_STATIC AND NOT APPLE)
  find_package(SDL3
    REQUIRED COMPONENTS SDL3-static
    CONFIG)
else()
  find_package(SDL3
    REQUIRED COMPONENTS SDL3
    CONFIG)
endif()

if(BUILD_STATIC AND NOT APPLE)
  set(TATOEMU_SDL_TARGET SDL3::SDL3-static)
else()
  set(TATOEMU_SDL_TARGET SDL3::SDL3)
endif()

# Include common CMakeLists configuration
include(${CMAKE_CURRENT_SOURCE_DIR}/../CMakeLists.common.txt)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
    if(ipo_supported)
        message(STATUS "Link Time Optimization (LTO) enabled")
    else()
        message(STATUS "LTO not supported: ${ipo_error}")
    endif()
endif()

# Common settings, optimization flags and LTO for every native target
function(apply_native_target_settings target_name)
    apply_common_target_settings(${target_name})
    target_compile_options(${target_name} PRIVATE
        $<$<CONFIG:Release>:-O3 -DNDEBUG>
        $<$<CONFIG:Debug>:-O0 -g>
    )
    if(ipo_supported)
        set_property(TARGET ${target_name} PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endfunction()

# The emulator cores, shared by the app and the headless tools under tools/
add_library(tatoemu_core OBJECT ${COMMON_SOURCES} ${COMMON_HEADERS})
apply_native_target_settings(tatoemu_core)
target_link_libraries(tatoemu_core PUBLIC ${TATOEMU_SDL_TARGET})

# Create executable
add_executable(tatoemu
    ${CMAKE_SOURCE_DIR}/platforms/native/main.cpp
    ${CMAKE_SOURCE_DIR}/platforms/native/configfile.cpp
    ${CMAKE_SOURCE_DIR}/platforms/native/cheat_console.cpp
)
apply_native_target_settings(tatoemu)
target_link_libraries(tatoemu PRIVATE tatoemu_core)

# Set output directory to build root
set_target_properties(tatoemu PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# Embed Windows icon into the output binary
if(WIN32)
  set(TATOEMU_ICO_PATH "${CMAKE_SOURCE_DIR}/platforms/native/tatoemu.ico")
  if(EXISTS "${TATOEMU_ICO_PATH}")
    configure_file(
      "${CMAKE_CURRENT_LIST_DIR}/tatoemu.rc.in"
      "${CMAKE_CURRENT_BINARY_DIR}/tatoemu.rc"
      @ONLY
    )
    target_sources(tatoemu PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/tatoemu.rc")
  endif()
endif()

# Link SDL3
target_link_libraries(tatoemu PUBLIC ${TATOEMU_SDL_TARGET})
if(BUILD_STATIC AND NOT APPLE)
  set_target_properties(tatoemu PROPERTIES LINK_SEARCH_END_STATIC TRUE)
  target_link_options(tatoemu PRIVATE -static -s)
  if(WIN32)
    target_link_options(tatoemu PRIVATE -municode)
  endif()
endif()

# Headless regression tools, built only on request
add_subdirectory(${CMAKE_SOURCE_DIR}/tools ${CMAKE_BINARY_DIR}/tools)

# Install the executable
install(TARGETS tatoemu
    RUNTIME DESTINATION bin
)
