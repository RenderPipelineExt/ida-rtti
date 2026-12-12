set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

if(NOT XWIN_DIR)
  set(XWIN_DIR "$ENV{XWIN_DIR}")
endif()

if(NOT XWIN_DIR OR NOT EXISTS "${XWIN_DIR}/crt/include/vcruntime.h")
  message(FATAL_ERROR
    "No xwin splat at '${XWIN_DIR}'. Run `xwin --accept-license splat --output <dir>` and pass "
    "-DXWIN_DIR=<dir> or set XWIN_DIR.")
endif()

set(XWIN_DIR "${XWIN_DIR}" CACHE PATH "MSVC CRT and Windows SDK splatted by xwin")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES XWIN_DIR)

set(CMAKE_C_COMPILER clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_LINKER lld-link)
set(CMAKE_AR llvm-lib)
set(CMAKE_RC_COMPILER llvm-rc)
set(CMAKE_MT llvm-mt)

set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)

set(CMAKE_C_COMPILER_TARGET x86_64-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)

set(xwinFlags "")
foreach(include crt/include sdk/include/ucrt sdk/include/um sdk/include/shared)
  string(APPEND xwinFlags " /imsvc \"${XWIN_DIR}/${include}\"")
endforeach()

set(xwinLinkFlags "")
foreach(library crt/lib/x86_64 sdk/lib/um/x86_64 sdk/lib/ucrt/x86_64)
  string(APPEND xwinLinkFlags " /libpath:\"${XWIN_DIR}/${library}\"")
endforeach()

set(CMAKE_C_FLAGS_INIT "${xwinFlags}")
set(CMAKE_CXX_FLAGS_INIT "${xwinFlags}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${xwinLinkFlags}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${xwinLinkFlags}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${xwinLinkFlags}")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE NEVER)
