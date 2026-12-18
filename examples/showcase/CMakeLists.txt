# Every widget of Fluido in one app. Consumes the library through its
# public headers and the fluido::fluido target only.

set(FLUIDO_SHOWCASE_SOURCES
    main.cpp
    showcase.cpp
    allocations.cpp
    art.cpp
    image_io.cpp
    pages.cpp
    pages/buttons.cpp
    pages/controls.cpp
    pages/feedback.cpp
    pages/lab.cpp
    pages/lists.cpp
    pages/menus.cpp
    pages/player.cpp
    pages/selection.cpp
    pages/settings.cpp
    pages/text.cpp
    pages/windows.cpp
    capture.cpp
    bench.cpp)

add_executable(showcase ${FLUIDO_SHOWCASE_SOURCES})
target_link_libraries(showcase PRIVATE fluido::fluido)
target_include_directories(showcase PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# The pinned stb headers are third-party: their warnings are not ours.
target_include_directories(showcase SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)

# The release binary has no console on Windows, like the reference's
# `windows_subsystem = "windows"`; the capture modes still print to a
# redirected stdout.
set_target_properties(showcase PROPERTIES WIN32_EXECUTABLE $<CONFIG:Release>)

if(MSVC)
    target_compile_options(showcase PRIVATE /W3)
else()
    target_compile_options(showcase PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Renders the widgets at the scale of the reference footage and plays the
# same gestures. The reference names this binary `reference`.
add_executable(showcase-reference reference.cpp image_io.cpp)
target_link_libraries(showcase-reference PRIVATE fluido::fluido)
target_include_directories(showcase-reference PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(showcase-reference SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
set_target_properties(showcase-reference PROPERTIES WIN32_EXECUTABLE $<CONFIG:Release>)

if(MSVC)
    target_compile_options(showcase-reference PRIVATE /W3)
else()
    target_compile_options(showcase-reference PRIVATE -Wall -Wextra -Wpedantic)
endif()
