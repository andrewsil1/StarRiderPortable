# A separate directory confines Debug flag changes to the observation helper.
# MSVC's default /RTC1 conflicts with /O2; the core and test driver retain it.
if(MSVC)
 string(REGEX REPLACE "/RTC[1su]+" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
endif()
add_library(startup_cache_comparison STATIC ../startup_cache_comparison.cpp)
target_link_libraries(startup_cache_comparison PRIVATE starrider_build_config)
target_include_directories(startup_cache_comparison PRIVATE "${PROJECT_SOURCE_DIR}/src/shared")
if(MSVC)
 target_compile_options(startup_cache_comparison PRIVATE /O2 /Ob2)
else()
 target_compile_options(startup_cache_comparison PRIVATE -O2)
endif()
