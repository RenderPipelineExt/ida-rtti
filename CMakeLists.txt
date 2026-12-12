cmake_minimum_required(VERSION 4.5)
project(IdaRtti LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(cmake/IdaSdk.cmake)
include(cmake/IdaRttiOptions.cmake)

add_subdirectory(IdaRtti)

set(sharedCompileCommands "${CMAKE_SOURCE_DIR}/build/compile_commands.json")

if(NOT CMAKE_BINARY_DIR STREQUAL "${CMAKE_SOURCE_DIR}/build")
  file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/build")
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/compile_commands.json" "${sharedCompileCommands}" SYMBOLIC)
endif()
