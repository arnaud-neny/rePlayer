cmake_minimum_required(VERSION 3.10)
project(mvx_x64 CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB MVX_SOURCES src/*.cpp)           # one source file per original .obj (mvxWin_portable.cpp is a no-op on Windows)
add_library(mvx STATIC ${MVX_SOURCES})
target_include_directories(mvx PUBLIC include src)
if(WIN32)
  target_link_libraries(mvx PUBLIC msacm32)   # real ACM (MSVC also picks it up through #pragma comment)
endif()

# The DSP code reproduces the original's floating-point results bit-for-bit, which REQUIRES strict IEEE semantics:
# no fast-math, no fused multiply-add contraction.
if(MSVC)
  target_compile_options(mvx PRIVATE /fp:precise /fp:except-)   # never /fp:fast
else()
  target_compile_options(mvx PRIVATE -ffp-contract=off -fno-fast-math)
endif()

add_executable(mvx_test64 tests/driver64.cpp)     # reads a song on stdin, writes rendered float32 stereo to stdout
target_link_libraries(mvx_test64 PRIVATE mvx)
