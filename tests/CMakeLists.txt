add_executable(fluido_tests
    test_main.cpp
    geometry_tests.cpp
    color_tests.cpp
    animation_tests.cpp
    input_tests.cpp
    api_tests.cpp
    gpu_tests.cpp
    icon_tests.cpp)

if(FLUIDO_WITH_TEXT)
    target_sources(
        fluido_tests
        PRIVATE text_tests.cpp
                paint_tests.cpp
                context_tests.cpp
                thumb_tests.cpp
                slider_tests.cpp
                window_tests.cpp
                scroll_tests.cpp
                text_edit_tests.cpp
                button_tests.cpp
                interaction_tests.cpp)
endif()

target_link_libraries(fluido_tests PRIVATE fluido::fluido)
target_include_directories(
    fluido_tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../src)
if(MSVC)
    target_compile_options(fluido_tests PRIVATE /W3)
else()
    target_compile_options(fluido_tests PRIVATE -Wall -Wextra)
endif()

add_test(
    NAME fluido_tests
    COMMAND fluido_tests)
