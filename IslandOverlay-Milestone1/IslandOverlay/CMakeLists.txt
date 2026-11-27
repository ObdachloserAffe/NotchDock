cmake_minimum_required(VERSION 3.21)
project(IslandOverlay LANGUAGES CXX RC)

add_executable(IslandOverlay WIN32 src/main.cpp src/media.cpp src/lyrics.cpp src/volume.cpp src/shelf.cpp src/clipboard.cpp src/widgets.cpp src/controls.cpp src/display_brightness.cpp src/launcher.cpp src/recorder.cpp src/call_devices.cpp src/settings.cpp src/phone_share.cpp src/qr.cpp src/dock.cpp src/app.rc)
target_compile_features(IslandOverlay PRIVATE cxx_std_20)
set_target_properties(IslandOverlay PROPERTIES OUTPUT_NAME NotchDock)
target_sources(IslandOverlay PRIVATE src/game_strip.cpp src/diagnostics.cpp)
target_sources(IslandOverlay PRIVATE src/window_preview_capture.cpp src/window_switcher.cpp)
target_link_libraries(IslandOverlay PRIVATE d3d11)
target_link_libraries(IslandOverlay PRIVATE pdh)
target_compile_definitions(IslandOverlay PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_include_directories(IslandOverlay PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(IslandOverlay PRIVATE d2d1 dwrite dwmapi windowscodecs ole32 oleaut32 shell32 user32 gdi32 uuid windowsapp ws2_32 iphlpapi bcrypt dxva2 powrprof wbemuuid winhttp advapi32 mfplat mfreadwrite mfuuid mf)

option(NOTCHDOCK_STATIC_RUNTIME "Link the MSVC runtime into NotchDock" OFF)

if(MSVC)
    if(NOTCHDOCK_STATIC_RUNTIME)
        set_property(TARGET IslandOverlay PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    target_include_directories(IslandOverlay PRIVATE
        "${CMAKE_WINDOWS_KITS_10_DIR}/Include/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/cppwinrt")
    target_link_options(IslandOverlay PRIVATE /MANIFEST:NO)
    target_compile_options(IslandOverlay PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive->")
endif()
