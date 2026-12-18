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

# Differential pixel comparison of two capture directories, used by
# scripts/capture.sh --compare against the reference baseline. Owns its stb
# compilation unit; it never links the library.
add_executable(capture_compare capture_compare.cpp)
target_compile_features(capture_compare PRIVATE cxx_std_17)
target_include_directories(capture_compare SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
if(MSVC)
    target_compile_options(capture_compare PRIVATE /W3)
else()
    target_compile_options(capture_compare PRIVATE -Wall -Wextra)
endif()
