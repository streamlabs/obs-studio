include(FetchContent)

# Match OSN's framework version. Keep Catch2 static and local to the test build.
set(BUILD_SHARED_LIBS OFF)
set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
set(CATCH_DEVELOPMENT_BUILD OFF CACHE BOOL "" FORCE)
FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.11.0 EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(Catch2)
if(OS_WINDOWS)
  # OBS defines _UNICODE globally, but this console target uses the main CRT entry point.
  target_compile_definitions(Catch2WithMain PRIVATE DO_NOT_USE_WMAIN)
endif()
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

add_executable(
  libobs_unit_tests
  test-basic-lifecycle.cpp
  test-properties.cpp
  test-capture-status.cpp
  test-audio-config.cpp
  test-audio-routing.cpp
  audio-monitor-test.c
  test-wasapi-buffer.cpp
  test-color-grade-lut.cpp
  test-filter-effects.cpp
  test-util.cpp
  test-recording-split.cpp
  test-process-pipe.cpp
  test-deque.cpp
  test-dstr.cpp
  test-calldata.cpp
  test-integer.cpp
  test-encoder-timing.cpp
  test-encoder-size.cpp
  test-image-file.cpp
  test-module-loading.cpp
  test-math.cpp
  test-crc32.cpp
  test-media-helpers.cpp
  test-color.cpp
  test-unicode.cpp
  test-lexer.cpp
  test-declarations.cpp
  ../../plugins/obs-filters/color-grade-lut.c
)
add_dependencies(tests libobs_unit_tests)
set_source_files_properties(
  audio-monitor-test.c
  PROPERTIES INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:OBS::caption,INTERFACE_INCLUDE_DIRECTORIES>;${Uthash_INCLUDE_DIR}"
)
add_library(obs-test-failure MODULE module-load-failure.c)
target_link_libraries(obs-test-failure PRIVATE OBS::libobs)
set_target_properties(
  obs-test-failure
  PROPERTIES
    PREFIX ""
    FOLDER "Tests and Examples"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixtures/$<CONFIG>"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixtures/$<CONFIG>"
)
if(OS_MACOS)
  # The macOS loader expects an extensionless binary inside a .plugin bundle.
  set_target_properties(obs-test-failure PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION plugin)
endif()
add_dependencies(libobs_unit_tests obs-test-failure)
target_compile_definitions(libobs_unit_tests PRIVATE OBS_TEST_MODULE_DIRECTORY="$<TARGET_FILE_DIR:obs-test-failure>")
target_compile_definitions(libobs_unit_tests PRIVATE OBS_TEST_DATA_PATH="${CMAKE_SOURCE_DIR}/libobs/data/")
target_compile_definitions(
  libobs_unit_tests
  PRIVATE OBS_TEST_FILTER_DATA_PATH="${CMAKE_SOURCE_DIR}/plugins/obs-filters/data/"
)
target_compile_definitions(
  libobs_unit_tests
  PRIVATE OBS_TEST_LUT_DIRECTORY="${CMAKE_SOURCE_DIR}/plugins/obs-filters/data/LUTs/"
)
if(TARGET obs-transitions)
  add_dependencies(libobs_unit_tests obs-transitions)
  target_compile_definitions(
    libobs_unit_tests
    PRIVATE
      OBS_TEST_TRANSITIONS_MODULE="$<TARGET_FILE:obs-transitions>"
      OBS_TEST_TRANSITIONS_DATA_PATH="${CMAKE_SOURCE_DIR}/plugins/obs-transitions/data/"
  )
endif()
if(TARGET obs-outputs)
  add_dependencies(libobs_unit_tests obs-outputs)
  target_sources(libobs_unit_tests PRIVATE test-rtmp-restart.cpp rtmp-test-state.c)
  set_source_files_properties(rtmp-test-state.c PROPERTIES COMPILE_DEFINITIONS "USE_MBEDTLS;CRYPTO")
  target_include_directories(
    libobs_unit_tests
    SYSTEM
    PRIVATE "$<TARGET_PROPERTY:MbedTLS::mbedtls,INTERFACE_INCLUDE_DIRECTORIES>"
  )
  target_compile_definitions(
    libobs_unit_tests
    PRIVATE
      OBS_TEST_RTMP_MODULE="$<TARGET_FILE:obs-outputs>"
      OBS_TEST_RTMP_DATA_PATH="${CMAKE_SOURCE_DIR}/plugins/obs-outputs/data/"
  )
endif()
if(OS_WINDOWS)
  target_sources(libobs_unit_tests PRIVATE test-file-opening-windows.cpp)
  target_sources(
    libobs_unit_tests
    PRIVATE test-decoder-selection-windows.cpp ../../shared/media-playback/media-playback/decoder-selection.c
  )
  target_link_libraries(libobs_unit_tests PRIVATE FFmpeg::avcodec FFmpeg::avutil)
  add_dependencies(libobs_unit_tests OBS::libobs-d3d11)
  target_compile_definitions(
    libobs_unit_tests
    PRIVATE
      OBS_TEST_D3D11_MODULE="$<TARGET_FILE:OBS::libobs-d3d11>"
      OBS_TEST_AUDIO_GRAPHICS_MODULE="$<TARGET_FILE:OBS::libobs-d3d11>"
  )
  if(TARGET win-capture)
    target_sources(libobs_unit_tests PRIVATE test-screen-capture-windows.cpp)
    add_dependencies(libobs_unit_tests win-capture)
    target_compile_definitions(
      libobs_unit_tests
      PRIVATE
        OBS_TEST_WIN_CAPTURE_MODULE="$<TARGET_FILE:win-capture>"
        OBS_TEST_WIN_CAPTURE_DATA_PATH="${CMAKE_SOURCE_DIR}/plugins/win-capture/data/"
        OBS_TEST_DEPENDENCY_DIRECTORY="$<TARGET_FILE_DIR:FFmpeg::avformat>"
    )
  endif()
else()
  target_sources(libobs_unit_tests PRIVATE test-file-opening-posix.cpp)
  add_dependencies(libobs_unit_tests OBS::libobs-opengl)
  target_compile_definitions(
    libobs_unit_tests
    PRIVATE OBS_TEST_AUDIO_GRAPHICS_MODULE="$<TARGET_FILE:OBS::libobs-opengl>"
  )
  # Compile the private converter to test its flags as well as the exported platform wrappers.
  target_sources(libobs_unit_tests PRIVATE ../../libobs/util/utf8.c)
endif()
target_link_libraries(libobs_unit_tests PRIVATE OBS::libobs Catch2::Catch2WithMain)
# Exercise header-only container assertions even with the CI RelWithDebInfo configuration.
if(MSVC)
  target_compile_options(libobs_unit_tests PRIVATE /UNDEBUG)
else()
  target_compile_options(libobs_unit_tests PRIVATE -UNDEBUG)
endif()
# Use plain CMake properties: set_target_properties_obs() would also install this test executable.
set_target_properties(libobs_unit_tests PROPERTIES FOLDER "Tests and Examples")

set(test_dl_paths "$<TARGET_FILE_DIR:OBS::libobs>" "$<TARGET_FILE_DIR:FFmpeg::avformat>")
set(test_framework_paths)
if(OS_WINDOWS)
  list(APPEND test_dl_paths "$<TARGET_FILE_DIR:OBS::w32-pthreads>")
  # Installing the DLL blocklist affects the entire process for its lifetime.
  add_executable(obs-dll-blocklist-test test-dll-blocklist-windows.cpp)
  target_link_libraries(obs-dll-blocklist-test PRIVATE OBS::libobs Catch2::Catch2WithMain)
  target_compile_definitions(obs-dll-blocklist-test PRIVATE OBS_TEST_DLL="$<TARGET_FILE:obs-test-failure>")
  set_target_properties(obs-dll-blocklist-test PROPERTIES FOLDER "Tests and Examples")
  add_dependencies(obs-dll-blocklist-test obs-test-failure)
  add_dependencies(tests obs-dll-blocklist-test)
  catch_discover_tests(
    obs-dll-blocklist-test
    DL_PATHS ${test_dl_paths}
    PROPERTIES LABELS libobs TIMEOUT 30
  )
elseif(OS_MACOS)
  list(APPEND test_framework_paths "$<TARGET_BUNDLE_DIR:OBS::libobs>/..")
  add_custom_command(
    TARGET libobs_unit_tests
    POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - "$<TARGET_FILE:libobs_unit_tests>"
    COMMENT "Ad-hoc signing libobs tests before Catch2 discovery"
    VERBATIM
  )
endif()

catch_discover_tests(
  libobs_unit_tests
  TEST_PREFIX "libobs_unit_tests::"
  DL_PATHS ${test_dl_paths}
  DL_FRAMEWORK_PATHS ${test_framework_paths}
  PROPERTIES LABELS libobs TIMEOUT 30
)
