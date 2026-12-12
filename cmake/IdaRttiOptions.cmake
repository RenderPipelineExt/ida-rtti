set(CMAKE_COMPILE_WARNING_AS_ERROR ON)

add_library(IdaRtti.Options INTERFACE)
add_library(IdaRtti::Options ALIAS IdaRtti.Options)

target_compile_features(IdaRtti.Options INTERFACE cxx_std_23)
target_compile_definitions(IdaRtti.Options INTERFACE NO_OBSOLETE_FUNCS)

if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(IdaRtti.Options INTERFACE
    /W4
    /permissive-
    /Zc:__cplusplus
  )
else()
  target_compile_options(IdaRtti.Options INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wsign-conversion
    -fno-exceptions
  )
endif()
