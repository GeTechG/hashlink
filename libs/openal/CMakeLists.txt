add_library(openal.hdll openal.c)

option(WITH_STATIC_OPENAL "Link openal.hdll to static openal-soft" OFF)

set(OPENAL_DEFAULT_FIND_LIBRARY_SUFFIXES ${CMAKE_FIND_LIBRARY_SUFFIXES})

if (WITH_STATIC_OPENAL)
    target_compile_definitions(openal.hdll PRIVATE OPENAL_STATIC)
    set(CMAKE_FIND_LIBRARY_SUFFIXES ${CMAKE_STATIC_LIBRARY_SUFFIX})
endif()

if(WIN32)
    if(MSVC)
        set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /SAFESEH:NO")
    endif()

    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        find_library(OPENAL_LIBRARY OpenAL32 PATHS ${INCLUDES_BASE_DIR}/openal/libs/Win64)
        install(FILES ${INCLUDES_BASE_DIR}/openal/bin/Win64/soft_oal.dll TYPE BIN RENAME OpenAL32.dll)
    else()
        find_library(OPENAL_LIBRARY OpenAL32 PATHS ${INCLUDES_BASE_DIR}/openal/libs/Win32)
        install(FILES ${INCLUDES_BASE_DIR}/openal/bin/Win32/soft_oal.dll TYPE BIN RENAME OpenAL32.dll)
    endif()

    set(OPENAL_INCLUDE_DIR ${INCLUDES_BASE_DIR}/openal/include)
    add_library(OpenAL::OpenAL SHARED IMPORTED)
    set_target_properties(OpenAL::OpenAL PROPERTIES
        IMPORTED_IMPLIB ${OPENAL_LIBRARY}
        INTERFACE_INCLUDE_DIRECTORIES ${OPENAL_INCLUDE_DIR}
    )
elseif(DOWNLOAD_DEPENDENCIES)
	FetchContent_Declare(openal-soft
        URL https://github.com/kcat/openal-soft/archive/refs/tags/1.24.3.tar.gz
        URL_HASH SHA256=7e1fecdeb45e7f78722b776c5cf30bd33934b961d7fd2a11e0494e064cc631ce
        EXCLUDE_FROM_ALL
    )

    set(ALSOFT_EXAMPLES OFF CACHE INTERNAL "")
    set(ALSOFT_UTILS OFF CACHE INTERNAL "")
    if (WITH_STATIC_OPENAL)
        set(LIBTYPE STATIC)
    endif()
    # OpenAL-soft links its system libraries (OpenSLES on Android) as shared ones
    set(CMAKE_FIND_LIBRARY_SUFFIXES ${OPENAL_DEFAULT_FIND_LIBRARY_SUFFIXES})
    if (ANDROID)
        set(ALSOFT_REQUIRE_OPENSL ON CACHE INTERNAL "")
        # No desktop backends nor RTKit: pkg-config is not confined to the NDK sysroot and
        # would build them against the host's headers (PipeWire, D-Bus)
        foreach(backend PIPEWIRE PULSEAUDIO ALSA OSS SOLARIS SNDIO JACK PORTAUDIO)
            set(ALSOFT_BACKEND_${backend} OFF CACHE INTERNAL "")
        endforeach()
        set(ALSOFT_RTKIT OFF CACHE INTERNAL "")
    endif()

    FetchContent_MakeAvailable(openal-soft)
    install(
    TARGETS
        OpenAL
    LIBRARY
    RUNTIME
)
    if(NOT APPLE)
        # find the bundled libopenal next to openal.hdll
        set_target_properties(openal.hdll PROPERTIES INSTALL_RPATH "$ORIGIN")
    endif()
else()
    find_package(OpenAL REQUIRED)
endif()

set_as_hdll(openal)

target_link_libraries(openal.hdll
    libhl
    OpenAL::OpenAL
)

install(
    TARGETS
        openal.hdll
    DESTINATION ${HDLL_DESTINATION}
)
