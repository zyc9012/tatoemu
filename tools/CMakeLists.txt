# Headless regression tools. They are left out of the default build:
#   cmake --build build --target audiohash framehash

function(add_tatoemu_tool name)
    add_executable(${name} EXCLUDE_FROM_ALL
        ${ARGN}
        ${CMAKE_CURRENT_SOURCE_DIR}/common/headless.cpp
    )
    apply_native_target_settings(${name})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/common)
    target_link_libraries(${name} PRIVATE tatoemu_core ${TATOEMU_SDL_TARGET})
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endfunction()

add_tatoemu_tool(audiohash ${CMAKE_CURRENT_SOURCE_DIR}/audiohash/main.cpp)
add_tatoemu_tool(framehash ${CMAKE_CURRENT_SOURCE_DIR}/framehash/main.cpp)
