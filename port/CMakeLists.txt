# Creator port (Atari ST C-Lab Creator -> Windows). Build with build.ps1 (x64 MSYS2 UCRT64 gcc + Ninja).
cmake_minimum_required(VERSION 3.20)
project(Creator C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # For tests/tidy.ps1

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
# The application uses ISO C17. Windows host files using be<T> memory
# access still require GNU C++20 despite the .c extension.
set(CMAKE_CXX_STANDARD 20)   # std::span, std::format (C++ Core Guidelines work)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
function(as_cxx)
    set_source_files_properties(${ARGN} PROPERTIES LANGUAGE CXX)
endfunction()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|amd64|x86_64")
    message(FATAL_ERROR "Creator requires Windows x64 (MSYS2 UCRT64)")
endif()

# Keep C++ type checks enabled for the host implementation.
add_compile_options(-fsigned-char -fno-strict-aliasing -Wall -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-label
                    -Wno-unused-function -Wno-parentheses
                    "$<$<COMPILE_LANGUAGE:CXX>:-Werror=conditionally-supported>")
# 68000 arithmetic wraps and the decompiled code compares and offsets pointers freely: the optimiser must not
# assume otherwise (Release). Release: -O2, no debug information, see build.ps1 -Release.
add_compile_options(-fwrapv -fno-delete-null-pointer-checks)
set(CMAKE_C_FLAGS_RELEASE "-O2")
set(CMAKE_CXX_FLAGS_RELEASE "-O2")
include_directories(include)
add_link_options(-static)            # no MinGW DLLs needed next to the .exe files (they run from anywhere)

option(BUILD_TESTING "Build the optional Creator test suite" OFF)
file(GLOB_RECURSE SRC_C_SOURCES CONFIGURE_DEPENDS src/*.c)   # (src/win has subfolders since step 63)
file(GLOB C17_HELPERS CONFIGURE_DEPENDS src/app/c17/*.c)
set(C17_RUNTIME ${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/purec_runtime.c ${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/st_address.c)
set(PLAIN_C ${CMAKE_CURRENT_SOURCE_DIR}/src/mem/application.c ${C17_RUNTIME} ${C17_HELPERS} ${CMAKE_CURRENT_SOURCE_DIR}/src/win/host/midi_log.c
            ${CMAKE_CURRENT_SOURCE_DIR}/src/win/host/script_wait.c)
list(REMOVE_ITEM SRC_C_SOURCES ${PLAIN_C})
as_cxx(${SRC_C_SOURCES})
set_source_files_properties(${PLAIN_C} PROPERTIES
                            COMPILE_OPTIONS "-pedantic-errors;-Wstrict-prototypes;-Wmissing-prototypes")
add_library(creator_addresses STATIC src/runtime/st_address.c)
link_libraries(creator_addresses)
add_library(creator_memory OBJECT src/mem/application.c)
set(MEM_SOURCES $<TARGET_OBJECTS:creator_memory> "${CMAKE_CURRENT_SOURCE_DIR}/src/mem/pointer_fixups.c")
add_library(creator_runtime OBJECT src/runtime/purec_runtime.c)
set(RUNTIME_SOURCES $<TARGET_OBJECTS:creator_runtime>)
add_library(creator_helpers OBJECT ${C17_HELPERS})

# Native Windows services and embedded display assets.
file(GLOB_RECURSE WIN_SOURCES CONFIGURE_DEPENDS src/win/*.c)   # gem, tos, loader, sequencer, host (step 63)
# Embed the display assets so the application can run alone.
set(shader_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/win/host/crt_auto")
set(shader_header "")
foreach(asset sharp.glsl vga-1080p.glsl crt-hyllian.glsl vga-1440p.preset vga-4k.preset)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${shader_dir}/${asset}")
    file(READ "${shader_dir}/${asset}" source)
    string(MAKE_C_IDENTIFIER "${asset}" symbol)
    string(APPEND shader_header "static constexpr char ${symbol}[] = R\"CRT(${source})CRT\";\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/crt_auto_sources.hpp" CONTENT "${shader_header}")
add_library(creator_win STATIC ${WIN_SOURCES} src/win/host/tutorial.cpp src/win/host/crt_auto.cpp
            src/win/host/st_cursor.cpp)
target_include_directories(creator_win PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(creator_win PRIVATE src/win/host)   # input.h
set_source_files_properties(src/win/host/display.c PROPERTIES COMPILE_OPTIONS "-O2")   # the CRT filter (step 71)
target_link_libraries(creator_win PUBLIC comdlg32 gdi32 winmm shell32 opengl32)   # file dialog (fsel_input), drawing, timer
add_executable(creator src/start/startup.c src/start/startup_globals.c ${RUNTIME_SOURCES} ${MEM_SOURCES})
target_compile_options(creator PRIVATE -fno-omit-frame-pointer)
target_link_options(creator PRIVATE -Wl,--dynamicbase,--high-entropy-va)
target_link_libraries(creator creator_helpers creator_win)

# Link the offline HTML into the executable as plain UTF-8 bytes.
find_program(CREATOR_WINDRES NAMES windres REQUIRED)
set(icon "${CMAKE_CURRENT_SOURCE_DIR}/resources/creator.ico")
set(guide "${CMAKE_CURRENT_SOURCE_DIR}/../docs/Creator-Tutorial.html")
set(mit "${shader_dir}/MIT.txt")
set(gpl "${shader_dir}/GPL-2.0.txt")
set(inputs "${icon}" "${guide}" "${mit}" "${gpl}")
set(resources "1 ICON \"${icon}\"\n301 RCDATA \"${guide}\"\n")
# Carry both licence texts inside the executable, including standalone copies.
string(APPEND resources "302 RCDATA \"${mit}\"\n303 RCDATA \"${gpl}\"\n")
set(resource_script "${CMAKE_CURRENT_BINARY_DIR}/creator.rc")
set(resource_obj "${CMAKE_CURRENT_BINARY_DIR}/creator-resources.o")
file(GENERATE OUTPUT "${resource_script}" CONTENT "${resources}")
add_custom_command(OUTPUT "${resource_obj}"
    COMMAND "${CREATOR_WINDRES}" -i "${resource_script}" -O coff -o "${resource_obj}"
    DEPENDS "${resource_script}" ${inputs} VERBATIM)
set_source_files_properties("${resource_obj}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
target_sources(creator PRIVATE "${resource_obj}")
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    # Build the GUI directly. The packager ships these exact bytes.
    set_target_properties(creator PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_options(creator PRIVATE -s -Wl,--no-insert-timestamp)
endif()

if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
