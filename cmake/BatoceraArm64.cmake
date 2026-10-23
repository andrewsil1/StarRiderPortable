# Uses the separately provisioned local SDKs. Keep the invocation path (which
# may be a no-space symlink) rather than resolving it back to the physical path.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
get_filename_component(_starrider_local "${CMAKE_CURRENT_LIST_DIR}/../local" ABSOLUTE)
set(CMAKE_SYSROOT "${_starrider_local}/arm64-sdk")
set(CMAKE_CXX_COMPILER "${_starrider_local}/arm64-sdk/usr/bin/aarch64-linux-gnu-g++-13")
set(CMAKE_EXE_LINKER_FLAGS "-Wl,--unresolved-symbols=ignore-in-shared-libs")
set(CMAKE_FIND_ROOT_PATH "${_starrider_local}/arm64-runtime" "${_starrider_local}/arm64-sdk/usr/aarch64-linux-gnu")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)