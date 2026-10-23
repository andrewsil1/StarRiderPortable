# GCC's parallel LTO wrapper generates a makefile containing its tool paths.
# Spaces in those paths are not escaped by GCC 13; serial LTO avoids that
# generated makefile while retaining link-time optimization. A rules override
# also reaches CMake's isolated IPO capability test, unlike target link flags.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER MATCHES "[ \t]")
  list(TRANSFORM CMAKE_CXX_COMPILE_OPTIONS_IPO REPLACE "^-flto(=.*)?$" "-flto=1")
endif()