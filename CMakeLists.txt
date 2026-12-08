cmake_minimum_required(VERSION 3.20)
project(Win7ClassicGames LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(Win7ClassicGames WIN32
    src/main.cpp
    src/common/ai_client.cpp
    src/common/card_renderer.cpp
    src/games/game_base.cpp
    src/games/solitaire.cpp
    src/games/spider.cpp
    src/games/freecell.cpp
    src/games/minesweeper.cpp
    src/ui/app_window.cpp
    resources/app.manifest
)

target_include_directories(Win7ClassicGames PRIVATE src)

if(MSVC)
    target_compile_options(Win7ClassicGames PRIVATE /W4 /utf-8 /EHsc /permissive-)
    target_compile_definitions(Win7ClassicGames PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(Win7ClassicGames PRIVATE -Wall -Wextra -finput-charset=UTF-8 -fexec-charset=UTF-8)
    target_compile_definitions(Win7ClassicGames PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

target_link_libraries(Win7ClassicGames PRIVATE
    gdiplus
    winhttp
    comctl32
    dwmapi
    uxtheme
    msimg32
    shlwapi
    winmm
)
