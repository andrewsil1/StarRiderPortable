# FFmpeg 6+ development libraries. Windows SDK: set FFMPEG_ROOT to the
# extracted package containing include/, lib/ and bin/. Linux uses pkg-config.
set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}" CACHE PATH "FFmpeg shared development SDK")
if(WIN32 OR FFMPEG_ROOT)
    # An explicit SDK is a target boundary, not a preference over host packages.
    set(_FFmpeg_SEARCH_OPTIONS)
    if(FFMPEG_ROOT)
        list(APPEND _FFmpeg_SEARCH_OPTIONS NO_DEFAULT_PATH)
    endif()
    find_path(FFmpeg_INCLUDE_DIR libavformat/avformat.h HINTS "${FFMPEG_ROOT}/include"
        PATH_SUFFIXES "${CMAKE_LIBRARY_ARCHITECTURE}" ${_FFmpeg_SEARCH_OPTIONS})
    foreach(component avformat avcodec avutil swscale swresample)
        find_library(FFmpeg_${component}_LIBRARY NAMES ${component} HINTS
            "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib/${CMAKE_LIBRARY_ARCHITECTURE}" ${_FFmpeg_SEARCH_OPTIONS})
        list(APPEND FFmpeg_REQUIRED_LIBRARIES FFmpeg_${component}_LIBRARY)
    endforeach()
    include(FindPackageHandleStandardArgs)
    find_package_handle_standard_args(FFmpeg REQUIRED_VARS FFmpeg_INCLUDE_DIR ${FFmpeg_REQUIRED_LIBRARIES})
    add_library(FFmpeg::FFmpeg INTERFACE IMPORTED)
    set_property(TARGET FFmpeg::FFmpeg PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${FFmpeg_INCLUDE_DIR}")
    foreach(component avformat avcodec avutil swscale swresample)
        set_property(TARGET FFmpeg::FFmpeg APPEND PROPERTY INTERFACE_LINK_LIBRARIES "${FFmpeg_${component}_LIBRARY}")
    endforeach()
    # DLLs are copied beside every consumer so ctest and direct launch both work.
    if(WIN32)
        file(GLOB FFmpeg_RUNTIME_DLLS "${FFMPEG_ROOT}/bin/*.dll")
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFmpeg REQUIRED IMPORTED_TARGET libavformat>=60 libavcodec>=60
        libavutil>=58 libswscale>=7 libswresample>=4)
    add_library(FFmpeg::FFmpeg ALIAS PkgConfig::FFmpeg)
endif()
