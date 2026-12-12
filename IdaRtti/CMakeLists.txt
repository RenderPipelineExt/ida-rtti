add_library(IdaRtti SHARED
  Source/Annotate.cpp
  Source/Cache.cpp
  Source/ClassList.cpp
  Source/Image.cpp
  Source/Itanium.cpp
  Source/Model.cpp
  Source/Msvc.cpp
  Source/Plugin.cpp
  Source/VTables.cpp
)

file(READ Resources/Icon.png iconHex HEX)
string(LENGTH "${iconHex}" iconHexLength)
math(EXPR iconSize "${iconHexLength} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," iconBytes "${iconHex}")
configure_file(Resources/IconData.hpp.in Generated/IconData.hpp @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS Resources/Icon.png)

target_include_directories(IdaRtti PRIVATE Source "${CMAKE_CURRENT_BINARY_DIR}/Generated")
target_link_libraries(IdaRtti PRIVATE idasdk::plugin IdaRtti::Options)

set_target_properties(IdaRtti PROPERTIES
  PREFIX ""
  OUTPUT_NAME ida-rtti
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)

if(IDA_NT)
  target_link_options(IdaRtti PRIVATE /SUBSYSTEM:WINDOWS /MANIFEST:NO)
else()
  target_link_options(IdaRtti PRIVATE
    -static-libstdc++
    -static-libgcc
    -Wl,--no-undefined
    -Wl,--exclude-libs,ALL
    -Wl,--gc-sections
    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/Exports.map"
  )
  target_compile_options(IdaRtti PRIVATE -ffunction-sections -fdata-sections)
  set_property(TARGET IdaRtti APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Exports.map")
endif()

install(FILES $<TARGET_FILE:IdaRtti> DESTINATION plugins)
