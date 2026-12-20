# Run the real executable with no repository, user profile or template song.
# A second process must reload and resave the new song even with stale files.
cmake_minimum_required(VERSION 3.20)
if(NOT EXISTS "${PROGRAM}")
    message(FATAL_ERROR "Pass -DPROGRAM=<path to creator.exe>")
endif()
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef suffix)
set(sandbox "${CMAKE_CURRENT_BINARY_DIR}/standalone-${suffix}")
set(drive "${sandbox}/drive")
file(MAKE_DIRECTORY "${drive}" "${sandbox}/profile")
file(COPY "${PROGRAM}" DESTINATION "${sandbox}")

function(run_creator commands)
    file(WRITE "${sandbox}/commands.txt" "startup\n${commands}\nquit\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
        --unset=CREATOR_DATA --unset=CREATOR_MIDI_LOG
        "APPDATA=${sandbox}/profile" "CREATOR_HIDDEN=1" "CREATOR_EVENT_LIMIT=0"
        "CREATOR_INPUT_SCRIPT=${sandbox}/commands.txt" "CREATOR_FSEL=PORT.SON"
        "CREATOR_SOUND=0" "CREATOR_MIDI_IN=-" "CREATOR_MIDI_OUT=-" "CREATOR_WATCHDOG=20"
        "${sandbox}/creator.exe" WORKING_DIRECTORY "${drive}" RESULT_VARIABLE status TIMEOUT 25)
    file(READ "${drive}/creator-stubs.log" log)
    if(NOT status STREQUAL "0" OR NOT log MATCHES "script: ready startup main"
       OR NOT log MATCHES "script: ready savesong PORT.SON"
       OR log MATCHES "CRASH|HANG|STACK SMASH|TOS ROM|loader image|atari_image|Pexec 3")
        message(FATAL_ERROR "Standalone session failed (${status}) in ${sandbox}\n${log}")
    endif()
endfunction()

run_creator("shot page.bmp\nshotcrt display.bmp 1280 800\nsavesong new")
file(SIZE "${drive}/page.bmp" screen_size)
file(SIZE "${drive}/display.bmp" display_size)
file(SIZE "${drive}/PORT.SON" song_size)
file(SHA256 "${drive}/PORT.SON" first)
if(NOT screen_size EQUAL 32062 OR NOT display_size EQUAL 3072054 OR NOT song_size EQUAL 23292)
    message(FATAL_ERROR "Unexpected screen or blank song size in ${sandbox}")
endif()
foreach(name atari_image.bin CREATOR.PRG CREATOR.RSC CR3.RSC SUP16.RSC CREAT_02.RSC PAR.TAB NOTATOR.FTN TOS104UK.IMG)
    file(WRITE "${drive}/${name}" "invalid")
endforeach()
run_creator("loadsong\nsavesong backup")
file(SHA256 "${drive}/PORT.SON" second)
file(SHA256 "${drive}/PORT.BON" backup)
if(NOT first STREQUAL second OR NOT first STREQUAL backup)
    message(FATAL_ERROR "Standalone song round trip changed bytes in ${sandbox}")
endif()
file(REMOVE_RECURSE "${sandbox}")
message(STATUS "Standalone startup, screen, save, reload and backup passed")
