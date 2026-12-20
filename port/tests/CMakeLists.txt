# Test targets, sources, logs and fixtures live under tests.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-data")
file(GLOB TEST_C_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.c")
set(C17_TESTS c17_check.c editor_fixture.c midi_log_check.c script_wait_check.c)
list(TRANSFORM C17_TESTS PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
list(REMOVE_ITEM TEST_C_SOURCES ${C17_TESTS})
as_cxx(${TEST_C_SOURCES} "${PROJECT_SOURCE_DIR}/src/mem/pointer_fixups.c")
set_source_files_properties(${C17_TESTS} PROPERTIES
                            COMPILE_OPTIONS "-pedantic-errors;-Wstrict-prototypes;-Wmissing-prototypes")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(be_check be_check.cpp)
add_test(NAME be_check COMMAND be_check)
add_executable(header_check header_check.c)
add_test(NAME header_check COMMAND header_check)
add_executable(globals_check globals_check.c ${MEM_SOURCES})
add_test(NAME globals_check COMMAND globals_check)
add_executable(image_check image_check.c $<TARGET_OBJECTS:creator_memory>)
add_test(NAME image_check COMMAND image_check)
add_executable(runtime_check runtime_check.c ${RUNTIME_SOURCES} $<TARGET_OBJECTS:creator_memory>)
add_test(NAME runtime_check COMMAND runtime_check)

add_executable(c17_check c17_check.c editor_fixture.c $<TARGET_OBJECTS:creator_memory>)
target_link_libraries(c17_check creator_helpers creator_runtime)
# Both editor checks use the same fixture boundary. Every line of editor_fixture.h that names a
# __wrap_ symbol adds a -Wl,--wrap option for it, so the header's comments avoid that prefix.
set(fixture_header "${CMAKE_CURRENT_SOURCE_DIR}/editor_fixture.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fixture_header}")
file(STRINGS "${fixture_header}" fixture_wrappers REGEX "__wrap_[a-zA-Z0-9_]+")
foreach(declaration IN LISTS fixture_wrappers)
    string(REGEX MATCH "__wrap_([a-zA-Z0-9_]+)" wrapper "${declaration}")
    list(APPEND editor_wrappers "-Wl,--wrap=${CMAKE_MATCH_1}")
endforeach()
target_link_options(c17_check PRIVATE ${editor_wrappers})
target_include_directories(c17_check PRIVATE "${PROJECT_SOURCE_DIR}/src/mem")
add_test(NAME c17_check COMMAND c17_check)

# These x64 checks used to need a separate compiler driver.
add_executable(x64_layout x64_layout.cpp)
add_test(NAME x64_layout COMMAND x64_layout)
set(loader_sources "${PROJECT_SOURCE_DIR}/src/win/loader/song_memory.c"
                   "${PROJECT_SOURCE_DIR}/src/win/loader/event_cursor.c")
as_cxx(${loader_sources})
add_executable(x64_song x64_song.cpp x64_loader.cpp x64_track_edits.cpp x64_arrange.cpp
               editor_fixture.c ${loader_sources} $<TARGET_OBJECTS:creator_memory>)
target_link_options(x64_song PRIVATE ${editor_wrappers})
target_link_libraries(x64_song creator_helpers creator_runtime)
add_test(NAME x64_song COMMAND x64_song)

add_executable(stubs_check stubs_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})
target_link_libraries(stubs_check creator_win)
add_test(NAME stubs_check COMMAND stubs_check)
set_tests_properties(stubs_check PROPERTIES ENVIRONMENT "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data")
add_executable(screen_check screen_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # screen
target_link_libraries(screen_check creator_win)
add_test(NAME screen_check COMMAND screen_check)
add_executable(vdi_check vdi_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # VDI drawing
target_link_libraries(vdi_check creator_win)
add_test(NAME vdi_check COMMAND vdi_check)
add_executable(gem_check gem_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # resources, objects (24-25)
target_link_libraries(gem_check creator_win)
add_test(NAME gem_check COMMAND gem_check)
set_tests_properties(gem_check PROPERTIES ENVIRONMENT "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data")
add_executable(song_check song_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # song memory
target_link_libraries(song_check creator_win)
add_test(NAME song_check COMMAND song_check)
set_tests_properties(song_check PROPERTIES ENVIRONMENT "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data")
add_executable(clock_check clock_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # sequencer clock
target_link_libraries(clock_check creator_win)
add_test(NAME clock_check COMMAND clock_check)
set_tests_properties(clock_check PROPERTIES ENVIRONMENT "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data")
add_executable(midi_check midi_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # MIDI out and in (44, 46)
target_link_libraries(midi_check creator_win)
add_test(NAME midi_check COMMAND midi_check)
set_tests_properties(midi_check PROPERTIES ENVIRONMENT
    "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data;CREATOR_MIDI_LOG=${CMAKE_CURRENT_BINARY_DIR}/midi_check.log")
add_executable(script_wait_check script_wait_check.c)
target_link_libraries(script_wait_check creator_win)
add_test(NAME script_wait_check COMMAND script_wait_check)
set_tests_properties(script_wait_check PROPERTIES TIMEOUT 10)
add_executable(midi_log_check midi_log_check.c)
target_link_libraries(midi_log_check creator_win)
add_test(NAME midi_log_check COMMAND midi_log_check)
set_tests_properties(midi_log_check PROPERTIES TIMEOUT 15)
# Only the explicit --loopback mode may access a cable.
add_executable(midi_loopback midi_loopback.cpp ${RUNTIME_SOURCES} ${MEM_SOURCES})
target_link_libraries(midi_loopback creator_win)
add_test(NAME midi_fragments COMMAND midi_loopback --self-test)
set_tests_properties(midi_fragments PROPERTIES TIMEOUT 15)
add_executable(sequencer_check sequencer_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})
target_link_libraries(sequencer_check creator_win)
add_test(NAME sequencer_check COMMAND sequencer_check)
set_tests_properties(sequencer_check PROPERTIES ENVIRONMENT
    "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data;CREATOR_MIDI_LOG=${CMAKE_CURRENT_BINARY_DIR}/sequencer_check.log")
add_executable(key_check key_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})   # Windows keys -> ST keys (70)
target_link_libraries(key_check creator_win)
add_test(NAME key_check COMMAND key_check)

# Keep the ST metronome and MIDI device output silent in tests, including non-hidden
# executables such as clock_check. MIDI messages still reach the test log.
set_property(TEST stubs_check screen_check vdi_check gem_check song_check clock_check midi_check midi_fragments sequencer_check key_check
             APPEND PROPERTY ENVIRONMENT "CREATOR_SOUND=0" "CREATOR_MIDI_OUT=-" "CREATOR_MIDI_IN=-")

add_executable(register_check register_check.c ${RUNTIME_SOURCES} ${MEM_SOURCES})
target_link_libraries(register_check creator_helpers creator_win)
add_test(NAME register_check COMMAND register_check)
add_executable(note_edit_check note_edit_check.cpp ${RUNTIME_SOURCES} ${MEM_SOURCES})
target_link_libraries(note_edit_check creator_helpers creator_win)
add_test(NAME note_edit_check COMMAND note_edit_check)
set_tests_properties(note_edit_check PROPERTIES TIMEOUT 20 ENVIRONMENT
    "CREATOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data;CREATOR_SOUND=0;CREATOR_MIDI_OUT=-;CREATOR_MIDI_IN=-")
add_test(NAME standalone_check COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:creator>"
         -P "${CMAKE_CURRENT_SOURCE_DIR}/standalone.cmake")
set_tests_properties(standalone_check PROPERTIES TIMEOUT 60)

add_test(NAME html_guide_check COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:creator>"
         "-DGUIDE=${guide}" -P "${CMAKE_CURRENT_SOURCE_DIR}/html_guide.cmake")
set_tests_properties(html_guide_check PROPERTIES TIMEOUT 20)
