cmake_minimum_required(VERSION 3.21)
project(NotchDock LANGUAGES CXX RC)

add_executable(NotchDock WIN32 src/main.cpp src/media.cpp src/lyrics.cpp src/volume.cpp src/shelf.cpp src/clipboard.cpp src/widgets.cpp src/controls.cpp src/display_brightness.cpp src/launcher.cpp src/recorder.cpp src/call_devices.cpp src/settings.cpp src/phone_share.cpp src/qr.cpp src/dock.cpp src/app.rc)
target_compile_features(NotchDock PRIVATE cxx_std_20)
target_sources(NotchDock PRIVATE src/game_strip.cpp src/diagnostics.cpp)
target_sources(NotchDock PRIVATE src/window_preview_capture.cpp src/window_switcher.cpp)
target_sources(NotchDock PRIVATE src/lyrics_parse.cpp src/lyrics_view.cpp)
target_sources(NotchDock PRIVATE src/desktop_clock.cpp)
target_sources(NotchDock PRIVATE src/phone_devices.cpp)
target_sources(NotchDock PRIVATE src/transfer_tls.cpp src/phone_security.cpp)
target_link_libraries(NotchDock PRIVATE secur32 crypt32 ncrypt)
target_link_libraries(NotchDock PRIVATE d3d11)
target_link_libraries(NotchDock PRIVATE pdh)
target_compile_definitions(NotchDock PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_include_directories(NotchDock PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(NotchDock PRIVATE d2d1 dwrite dwmapi windowscodecs ole32 oleaut32 shell32 user32 gdi32 uuid windowsapp ws2_32 iphlpapi bcrypt dxva2 powrprof wbemuuid winhttp advapi32 mfplat mfreadwrite mfuuid mf)

option(NOTCHDOCK_STATIC_RUNTIME "Link the MSVC runtime into NotchDock" OFF)

if(MSVC)
    if(NOTCHDOCK_STATIC_RUNTIME)
        set_property(TARGET NotchDock PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    target_include_directories(NotchDock PRIVATE
        "${CMAKE_WINDOWS_KITS_10_DIR}/Include/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/cppwinrt")
    target_link_options(NotchDock PRIVATE /MANIFEST:NO)
    target_compile_options(NotchDock PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive->")
endif()

enable_testing()
option(NOTCHDOCK_DEV_TOOLS "Enable optional NotchDock developer tools" OFF)
if(NOTCHDOCK_DEV_TOOLS)
    add_executable(NotchDockGlyphSheet EXCLUDE_FROM_ALL tools/glyph_sheet.cpp)
    target_compile_features(NotchDockGlyphSheet PRIVATE cxx_std_20)
    target_compile_definitions(NotchDockGlyphSheet PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(NotchDockGlyphSheet PRIVATE src)
    target_link_libraries(NotchDockGlyphSheet PRIVATE d2d1 dwrite windowscodecs ole32)
endif()

option(NOTCHDOCK_BUILD_TESTS "Build the NotchDock unit tests" OFF)
if(NOTCHDOCK_BUILD_TESTS)
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(doctest
        URL https://codeload.github.com/doctest/doctest/tar.gz/refs/tags/v2.4.12
        URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
        SOURCE_SUBDIR doctest)
    FetchContent_MakeAvailable(doctest)
    add_executable(NotchDockTests tests/unit_tests.cpp src/lyrics_parse.cpp src/lyrics_view.cpp src/qr.cpp src/phone_devices.cpp)
    target_link_libraries(NotchDockTests PRIVATE bcrypt advapi32 dwrite)
    target_sources(NotchDockTests PRIVATE tests/transfer_tls_tests.cpp src/transfer_tls.cpp src/diagnostics.cpp)
    target_link_libraries(NotchDockTests PRIVATE secur32 crypt32 ncrypt ws2_32 winhttp shell32 ole32)
    target_compile_features(NotchDockTests PRIVATE cxx_std_20)
    target_compile_definitions(NotchDockTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(NotchDockTests PRIVATE src)
    target_include_directories(NotchDockTests SYSTEM PRIVATE "${doctest_SOURCE_DIR}")
    add_test(NAME NotchDock.Unit COMMAND NotchDockTests)
endif()
