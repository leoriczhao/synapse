cmake_minimum_required(VERSION 3.16)
project(synapse VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ============================================================================
# Ink library (fetched from GitHub)
# ============================================================================
include(FetchContent)

FetchContent_Declare(
    ink
    GIT_REPOSITORY https://github.com/leoriczhao/ink.git
    GIT_TAG        main
)

# Enable GL backend by default
set(INK_ENABLE_GL ON CACHE BOOL "" FORCE)
set(INK_ENABLE_VULKAN OFF CACHE BOOL "" FORCE)
set(INK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(INK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(ink)

# ============================================================================
# Synapse - Node Editor library
# ============================================================================
set(SYNAPSE_SOURCES
    src/node_editor.cpp
)

add_library(synapse STATIC ${SYNAPSE_SOURCES})
target_include_directories(synapse PUBLIC include)
target_link_libraries(synapse PUBLIC ink)

# ============================================================================
# Example application (requires X11 + OpenGL)
# ============================================================================
find_package(X11 QUIET)
find_package(OpenGL QUIET)
find_package(GLEW QUIET)

if(X11_FOUND AND OpenGL_FOUND AND GLEW_FOUND)
    add_executable(synapse_example examples/node_editor_example.cpp)
    target_link_libraries(synapse_example PRIVATE
        synapse
        OpenGL::GL
        GLEW::GLEW
        X11
        xcb
    )
    message(STATUS "synapse: Building GL example (X11 + OpenGL + GLEW found)")
elseif(X11_FOUND)
    # Fallback: CPU-only example with XCB
    add_executable(synapse_example examples/node_editor_example_cpu.cpp)
    target_link_libraries(synapse_example PRIVATE synapse xcb xcb-shm X11)
    message(STATUS "synapse: Building CPU example (OpenGL/GLEW not found)")
else()
    message(STATUS "synapse: Skipping example (X11 not found)")
endif()
