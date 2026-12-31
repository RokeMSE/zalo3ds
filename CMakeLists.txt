# Host tools and tests. The console build uses the Makefile.
cmake_minimum_required(VERSION 3.16)
project(zalo3ds CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(CURL REQUIRED)
find_package(JPEG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

option(SANITIZE "Address and undefined behaviour checks" OFF)
if(SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

file(GLOB CORE core/*.cpp)
add_library(core STATIC ${CORE})
target_compile_options(core PRIVATE -Wall -Wextra)
target_link_libraries(core PUBLIC CURL::libcurl JPEG::JPEG ZLIB::ZLIB mbedcrypto Threads::Threads)

file(GLOB UI ui/*.cpp)
add_executable(tests tests/test.cpp ${UI})
target_link_libraries(tests core)

add_executable(shot host/shot.cpp ${UI})
target_link_libraries(shot core)
