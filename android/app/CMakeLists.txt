# TMNT (2003) Android build: the runtime of the static recompilation port (rt/) plus SDL2 and gl4es, which CMake fetches
# at their pinned releases. The game's code is not here: the user makes tmnt_code.so from their own TMNT_EN.EXE with
# tools/make_android_files.py and the app loads it at start-up (rt/code_so.c).
cmake_minimum_required(VERSION 3.22)
project(tmnt LANGUAGES C)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

include(FetchContent)

# SDL2 2.32.10: window, events, game controllers and audio. The Java side of the same release is vendored in
# app/src/main/java/org/libsdl/app. SDL2 builds as libSDL2.so; libmain.so (below) is what SDLActivity calls into.
FetchContent_Declare(SDL2
    URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.32.10.tar.gz
    URL_HASH SHA256=03f9d7c191a837525c9cda6406af2f2e48be02b5e7eb03d949cc9f1e9ca41c8b)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL2)

# gl4es 1.1.6: the fixed-function OpenGL 2.1 the renderer draws with, over the phone's GLES 2 (static, inside libmain.so).
FetchContent_Declare(gl4es
    URL https://github.com/ptitSeb/gl4es/archive/refs/tags/v1.1.6.tar.gz
    URL_HASH SHA256=dca1d897e492a0cb163a3390f273fbd4cc7ab2367d236d93dc2b321ce108ed5c)
set(STATICLIB ON CACHE BOOL "" FORCE)
set(USE_ANDROID_LOG ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(gl4es)

add_library(main SHARED
    ${ROOT}/rt/runtime.c
    ${ROOT}/rt/win32.c
    ${ROOT}/rt/com.c
    ${ROOT}/rt/d3d9.c
    ${ROOT}/rt/d3d9_gl.c
    ${ROOT}/rt/plat_sdl.c
    ${ROOT}/rt/plat_touch.c
    ${ROOT}/rt/dinput.c
    ${ROOT}/rt/dsound.c
    ${ROOT}/rt/game_tmnt.c
    ${ROOT}/rt/movie.c
    ${ROOT}/rt/movie_bench.c
    ${ROOT}/rt/par.c
    ${ROOT}/rt/code_so.c
    ${ROOT}/rt/pe_image.c
    ${ROOT}/rt/settings.c)

target_compile_options(main PRIVATE -O2 -fno-strict-aliasing -Wall -Wno-unused-function)
target_compile_definitions(main PRIVATE GUEST_GENERATED_STACK_GUARD=0 TMNT_CODE_SO=1)
target_include_directories(main PRIVATE ${ROOT}/rt ${SDL2_SOURCE_DIR}/include ${gl4es_SOURCE_DIR}/include)

find_library(log-lib log)
find_library(android-lib android)
find_library(glesv2-lib GLESv2)
find_library(egl-lib EGL)
find_library(z-lib z)
target_link_libraries(main SDL2 GL ${glesv2-lib} ${egl-lib} ${log-lib} ${android-lib} ${z-lib} m dl)
