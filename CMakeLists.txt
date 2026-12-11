cmake_minimum_required(VERSION 3.15)
project(aimp_desktop_lyric LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# AIMP SDK headers
set(AIMP_SDK_DIR "${CMAKE_SOURCE_DIR}/../Sources/Cpp"
    CACHE PATH "Path to AIMP SDK C++ headers")
if(NOT EXISTS "${AIMP_SDK_DIR}/apiPlugin.h")
    message(FATAL_ERROR "AIMP SDK headers not found at '${AIMP_SDK_DIR}'. Set -DAIMP_SDK_DIR=<SDK>/Sources/Cpp (or the extracted Cpp directory).")
endif()

# Select the AIMP package architecture from the actual compiler target.
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(AIMP_ARCH_DIR x86)
    set(AIMP_INSTALL_ARCH_DIR "")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(AIMP_ARCH_DIR x64)
    set(AIMP_INSTALL_ARCH_DIR x64)
else()
    message(FATAL_ERROR "Unsupported pointer size: ${CMAKE_SIZEOF_VOID_P}")
endif()
message(STATUS "AIMP plugin architecture: ${AIMP_ARCH_DIR}")
include_directories(${AIMP_SDK_DIR} src)

# --- Lyrics Provider (static lib) ---
add_library(lyrics_provider STATIC
    src/lyrics_provider.cpp
    src/lyrics_provider.h
)

# --- Lyrics Window (static lib) ---
add_library(lyrics_window STATIC
    src/lyrics_window.cpp
    src/lyrics_window.h
)
target_link_libraries(lyrics_window PUBLIC
    lyrics_provider
    d2d1
    d3d11
    dwrite
    dxguid
)

# --- AIMP Plugin DLL ---
add_library(aimp_desktop_lyric SHARED
    src/plugin.cpp
    src/plugin.h
    src/options_frame.cpp
    src/options_frame.h
)
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    # AIMP resolves this undecorated export by name. 32-bit WINAPI adds the
    # stdcall suffix to the implementation symbol, so alias it in the PE.
    if(MSVC)
        target_link_options(aimp_desktop_lyric PRIVATE "/EXPORT:AIMPPluginGetHeader=_AIMPPluginGetHeader@4")
    else()
        target_sources(aimp_desktop_lyric PRIVATE src/aimp_plugin_x86.def)
    endif()
endif()
target_link_libraries(aimp_desktop_lyric
    lyrics_window
    lyrics_provider
    comctl32
)

set_target_properties(aimp_desktop_lyric PROPERTIES
    PREFIX ""
    OUTPUT_NAME "aimp_desktop_lyric"
)

# Keep package layout architecture-explicit for AIMP's plugin loader.
install(TARGETS aimp_desktop_lyric RUNTIME DESTINATION "aimp_desktop_lyric/${AIMP_INSTALL_ARCH_DIR}"
                                LIBRARY DESTINATION "aimp_desktop_lyric/${AIMP_INSTALL_ARCH_DIR}")
# Install: install the packaged .aimppack via AIMP (Options... -> Plugins -> Install)

# --- Standalone test executable ---
add_executable(test_lyrics_window
    test/test_lyrics_window.cpp
    test/settings_dialog.cpp
    test/settings_dialog.h
)
target_include_directories(test_lyrics_window PRIVATE test)
target_link_libraries(test_lyrics_window
    lyrics_window
    lyrics_provider
    comctl32
)

# --- simple_chardet standalone test (header-only, no AIMP deps) ---
add_executable(test_simple_chardet
    test/test_simple_chardet.cpp
)

# --- ParseLRC encoding integration test ---
add_executable(test_parse_lrc
    test/test_parse_lrc.cpp
    src/lyrics_provider.cpp
    src/lyrics_provider.h
)
if(MSVC)
    target_compile_options(test_parse_lrc PRIVATE /utf-8)
else()
    target_compile_options(test_parse_lrc PRIVATE -finput-charset=UTF-8)
endif()
