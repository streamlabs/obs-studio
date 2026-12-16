cmake_minimum_required(VERSION 3.28...3.30)

option(ENABLE_QSV11 "Build Intel QSV11 Hardware Encoder." TRUE)
if(NOT ENABLE_QSV11)
  target_disable_feature(obs-qsv11 "Intel QSV11 Hardware Encoder")
  return()
endif()

add_library(obs-qsv11 MODULE)
add_library(OBS::qsv11 ALIAS obs-qsv11)

if(CMAKE_VS_PLATFORM_NAME STREQUAL "x64" AND CMAKE_VS_PLATFORM_TOOLSET STREQUAL "v143")
  # The 2026-10-23sl1 dispatcher uses an MSVC regex symbol missing from v143.
  # Build its pinned revision without importing oneVPL's top-level packaging rules.
  include(FetchContent)
  FetchContent_Declare(
    libvpl
    URL https://github.com/intel/libvpl/archive/025d43d086a3e663184cb49febe86152bf05409f.tar.gz
    URL_HASH SHA256=5314d04c5894fe0b464d1afe1c356d34a4685e9e8e08fa30ddff3392d0e7de41
    SOURCE_SUBDIR
    api
    EXCLUDE_FROM_ALL
    SYSTEM
  )
  block()
    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_EXPERIMENTAL ON)
    set(BUILD_TESTS OFF)
    FetchContent_MakeAvailable(libvpl)
    add_subdirectory("${libvpl_SOURCE_DIR}/libvpl" "${libvpl_BINARY_DIR}/dispatcher" EXCLUDE_FROM_ALL SYSTEM)
    target_compile_options(VPL PRIVATE /GS /guard:cf)
    add_library(VPL::VPL ALIAS VPL)
  endblock()
else()
  find_package(VPL 2.9 REQUIRED)
endif()

if(OS_LINUX)
  find_package(Libva REQUIRED)
endif()

target_sources(
  obs-qsv11
  PRIVATE
    $<$<PLATFORM_ID:Linux>:common_utils_linux.cpp>
    $<$<PLATFORM_ID:Windows>:common_directx11.cpp>
    $<$<PLATFORM_ID:Windows>:common_directx11.h>
    $<$<PLATFORM_ID:Windows>:common_utils_windows.cpp>
    common_utils.cpp
    common_utils.h
    obs-qsv11-plugin-main.c
    obs-qsv11.c
    QSV_Encoder.cpp
    QSV_Encoder.h
    QSV_Encoder_Internal.cpp
    QSV_Encoder_Internal.h
)

target_compile_options(
  obs-qsv11
  PRIVATE
    $<$<COMPILE_LANG_AND_ID:C,GNU,Clang>:-Wno-error=switch>
    $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-Wno-error=switch>
)

target_link_libraries(
  obs-qsv11
  PRIVATE
    OBS::libobs
    VPL::VPL
    $<$<PLATFORM_ID:Linux>:Libva::va>
    $<$<PLATFORM_ID:Linux>:Libva::drm>
    $<$<PLATFORM_ID:Windows>:d3d11>
    $<$<PLATFORM_ID:Windows>:dxgi>
    $<$<PLATFORM_ID:Windows>:dxguid>
)

target_link_options(obs-qsv11 PRIVATE $<$<PLATFORM_ID:Windows>:/IGNORE:4099>)

if(OS_WINDOWS)
  add_subdirectory(obs-qsv-test)

  configure_file(cmake/windows/obs-module.rc.in obs-qsv11.rc)
  target_sources(obs-qsv11 PRIVATE obs-qsv11.rc)
endif()

set_target_properties_obs(obs-qsv11 PROPERTIES FOLDER plugins/obs-qsv11 PREFIX "")
