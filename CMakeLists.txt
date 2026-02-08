cmake_minimum_required(VERSION 3.16)
project(synapse VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Path to the waveformViewer project (contains the ink library)
set(INK_PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../waveformViewer")

# ============================================================================
# Ink library (from waveformViewer)
# ============================================================================
set(INK_CORE_SOURCES
    ${INK_PROJECT_DIR}/src/ink/canvas.cpp
    ${INK_PROJECT_DIR}/src/ink/device_visitor.cpp
    ${INK_PROJECT_DIR}/src/ink/draw_pass.cpp
    ${INK_PROJECT_DIR}/src/ink/glyph_cache.cpp
    ${INK_PROJECT_DIR}/src/ink/gpu_device.cpp
    ${INK_PROJECT_DIR}/src/ink/pixmap.cpp
    ${INK_PROJECT_DIR}/src/ink/raster_device.cpp
    ${INK_PROJECT_DIR}/src/ink/recording.cpp
    ${INK_PROJECT_DIR}/src/ink/surface.cpp
    ${INK_PROJECT_DIR}/src/ink/surface_raster.cpp
    ${INK_PROJECT_DIR}/src/ink/surface_recording.cpp
)

add_library(ink STATIC ${INK_CORE_SOURCES})
target_include_directories(ink PUBLIC ${INK_PROJECT_DIR}/include)
target_compile_definitions(ink PUBLIC INK_HAS_GL=0)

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
# Example application
# ============================================================================
find_package(X11)
add_executable(synapse_example examples/node_editor_example.cpp)
target_link_libraries(synapse_example PRIVATE synapse)
if(X11_FOUND)
    target_link_libraries(synapse_example PRIVATE xcb X11)
endif()
