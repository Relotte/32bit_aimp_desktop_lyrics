cmake_minimum_required(VERSION 3.15)
project(aimp_desktop_lyric LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# AIMP SDK headers
set(AIMP_SDK_DIR "${CMAKE_SOURCE_DIR}/../Sources/Cpp"
    CACHE PATH "Path to AIMP SDK C++ headers")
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
target_link_libraries(aimp_desktop_lyric
    lyrics_window
    lyrics_provider
    comctl32
)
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
target_compile_options(test_parse_lrc PRIVATE /utf-8)
