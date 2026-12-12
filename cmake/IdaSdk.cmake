set(IDA_SDK_DIR "$ENV{IDASDK}" CACHE PATH "IDA SDK checkout, either its root or its src folder")

foreach(candidate "${IDA_SDK_DIR}/src" "${IDA_SDK_DIR}")
  if(EXISTS "${candidate}/include/pro.h")
    set(IDASDK "${candidate}")
    break()
  endif()
endforeach()

if(NOT IDASDK)
  message(FATAL_ERROR "No IDA SDK at '${IDA_SDK_DIR}'. Pass -DIDA_SDK_DIR=<sdk> or set IDASDK.")
endif()

set(idasdk_DIR "${IDASDK}/cmake")
find_package(idasdk CONFIG REQUIRED)

if(IDA_SDK_VERSION_NUM LESS 950)
  message(FATAL_ERROR "IdaRtti needs the IDA 9.5 SDK or newer, found ${IDA_SDK_VERSION}")
endif()

if(NOT IDA_X64 OR NOT (IDA_NT OR IDA_LINUX))
  message(FATAL_ERROR "IdaRtti targets Windows x64 and Linux x64, not ${IDA_LIB_SUFFIX}")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
