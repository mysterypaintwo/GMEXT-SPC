# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
project(gmext_spc CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(SPC_SOURCES src/apu.cpp src/sdsp.cpp src/spc_file.cpp src/loudness.cpp src/loop_finder.cpp src/seek_job.cpp src/sfx_mixer.cpp src/gm_api.cpp)
find_package(Threads REQUIRED)

add_library(SPC SHARED ${SPC_SOURCES})
target_link_libraries(SPC PRIVATE Threads::Threads)
set_target_properties(SPC PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# File names are the ones the GameMaker extension looks for.
if(APPLE)
  set_target_properties(SPC PROPERTIES OUTPUT_NAME SPC INSTALL_NAME_DIR "@rpath")
elseif(WIN32)
  set_target_properties(SPC PROPERTIES PREFIX "" OUTPUT_NAME SPC_x64)
  if(MINGW)
    target_link_options(SPC PRIVATE -static -s)
  endif()
else()
  set_target_properties(SPC PROPERTIES PREFIX "" OUTPUT_NAME SPC)
  target_link_options(SPC PRIVATE -static-libstdc++ -static-libgcc -s)
endif()

option(SPC_TESTS "Build the test programs" OFF)
if(SPC_TESTS)
  add_executable(cpu_vectors tests/cpu_vectors.cpp)
  add_executable(api_test tests/api_test.cpp ${SPC_SOURCES})
  target_link_libraries(api_test PRIVATE Threads::Threads)
  add_executable(sfx_test tests/sfx_test.cpp ${SPC_SOURCES})
  target_link_libraries(sfx_test PRIVATE Threads::Threads)
endif()
