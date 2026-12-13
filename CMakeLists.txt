cmake_minimum_required(VERSION 3.13)

set(HL_VERSION_MAJOR 2)
set(HL_VERSION_MINOR 0)
set(HL_VERSION_PATCH 0)
set(HL_VERSION ${HL_VERSION_MAJOR}.${HL_VERSION_MINOR}.${HL_VERSION_PATCH})

cmake_policy(SET CMP0042 NEW)
if (${CMAKE_VERSION} VERSION_GREATER_EQUAL 3.24)
	cmake_policy(VERSION 3.24)
endif()

if(WIN32)
    set(CMAKE_SYSTEM_VERSION 10.0)
endif()
project(hashlink)

include(GNUInstallDirs)
include(FindPkgConfig)
include(CTest)

set(WITH_VM_DEFAULT ON)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm|aarch64" AND (NOT CMAKE_OSX_ARCHITECTURES MATCHES "x86_64"))
    set(WITH_VM_DEFAULT OFF)
endif()

option(WITH_VM "Whether to build the Hashlink virtual machine" ${WITH_VM_DEFAULT})
# declared here as the tests need it before libs/ is added; its download needs CMake 3.18
if(CMAKE_VERSION VERSION_LESS 3.18)
    set(WITH_HARFBUZZ_DEFAULT OFF)
else()
    set(WITH_HARFBUZZ_DEFAULT ON)
endif()
option(WITH_HARFBUZZ "Build harfbuzz.hdll." ${WITH_HARFBUZZ_DEFAULT})
# the same for the Opus decoder of fmt.hdll
option(WITH_OPUS "Build Ogg Opus decoding into fmt.hdll." ${WITH_HARFBUZZ_DEFAULT})
option(BUILD_SHARED_LIBS "Build using shared libraries" ON)
if(BUILD_SHARED_LIBS)
    # ensure third-party static libs are built with PIC
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()
if(ANDROID)
    set(_DOWNLOAD_DEPENDENCIES ON)
else()
    set(_DOWNLOAD_DEPENDENCIES OFF)
endif()
option(DOWNLOAD_DEPENDENCIES "Download & build third-party dependencies" ${_DOWNLOAD_DEPENDENCIES})
option(WITH_SYSTEM_PCRE2 "Link libhl against system installation of pcre2" OFF)

if(MSVC)
    if (CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
        set (CMAKE_INSTALL_PREFIX "C:/HaxeToolkit/hashlink" CACHE PATH "default install path" FORCE)
    endif()
endif()
option(FLAT_INSTALL_TREE "Flat install tree" ${MSVC})
if(FLAT_INSTALL_TREE)
    set(CMAKE_INSTALL_BINDIR .)
    set(CMAKE_INSTALL_LIBDIR .)
endif()
# force Unicode over Multi-byte
if(MSVC)
    add_definitions(-DUNICODE -D_UNICODE)
    add_compile_options(/permissive-)
endif()

if (MINGW)
    add_compile_options(-municode)
    add_link_options(-municode)
endif()

list(APPEND CMAKE_MODULE_PATH
    ${CMAKE_CURRENT_SOURCE_DIR}/other/cmake
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_C_VISIBILITY_PRESET hidden)

# put output in "bin"

set(OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${OUTPUT_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${OUTPUT_DIR})

# avoid the extra "Debug", "Release" directories
foreach( OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES} )
    string( TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG )
    set( CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${OUTPUT_DIR} )
    set( CMAKE_LIBRARY_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${OUTPUT_DIR} )
    set( CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${OUTPUT_DIR} )
endforeach()

file(GLOB pcre_srcs
    include/pcre/pcre2_auto_possess.c
    include/pcre/pcre2_chartables.c
    include/pcre/pcre2_compile.c
    include/pcre/pcre2_config.c
    include/pcre/pcre2_context.c
    include/pcre/pcre2_convert.c
    include/pcre/pcre2_dfa_match.c
    include/pcre/pcre2_error.c
    include/pcre/pcre2_extuni.c
    include/pcre/pcre2_find_bracket.c
    include/pcre/pcre2_jit_compile.c
    include/pcre/pcre2_maketables.c
    include/pcre/pcre2_match_data.c
    include/pcre/pcre2_match.c
    include/pcre/pcre2_newline.c
    include/pcre/pcre2_ord2utf.c
    include/pcre/pcre2_pattern_info.c
    include/pcre/pcre2_script_run.c
    include/pcre/pcre2_serialize.c
    include/pcre/pcre2_string_utils.c
    include/pcre/pcre2_study.c
    include/pcre/pcre2_substitute.c
    include/pcre/pcre2_substring.c
    include/pcre/pcre2_tables.c
    include/pcre/pcre2_ucd.c
    include/pcre/pcre2_valid_utf.c
    include/pcre/pcre2_xclass.c
)

file(GLOB std_srcs
    src/std/array.c
    src/std/buffer.c
    src/std/bytes.c
    src/std/cast.c
    src/std/date.c
    src/std/debug.c
    src/std/error.c
    src/std/file.c
    src/std/fun.c
    src/std/maps.c
    src/std/math.c
    src/std/obj.c
    src/std/random.c
    src/std/regexp.c
    src/std/socket.c
    src/std/string.c
    src/std/sys.c
    src/std/track.c
    src/std/types.c
    src/std/ucs2.c
    src/std/thread.c
    src/std/process.c
)

if(CMAKE_SYSTEM_NAME MATCHES "Darwin")
    list(APPEND std_srcs
        include/mdbg/mdbg.c
        include/mdbg/mach_excServer.c
        include/mdbg/mach_excUser.c
    )
endif()

if(ANDROID)
    list(APPEND std_srcs
        src/std/sys_android.c
    )
endif()

if(IOS_PLATFORM)
    list(APPEND std_srcs
        src/std/sys_ios.m
    )
endif()

add_library(libhl
    src/gc.c
    ${std_srcs}
)

# The Linux x86_64 JIT stack walker follows native frame pointers.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
    target_compile_options(libhl PRIVATE -fno-omit-frame-pointer)
endif()

target_include_directories(libhl
    PUBLIC src
)

# C11 / C++11 are required for features such as unicode strings
target_compile_features(libhl PUBLIC cxx_std_11 c_std_11)

set(public_headers
    src/hl.h
    src/hl_ffi.h
    src/hlc.h
)

set_target_properties(libhl
    PROPERTIES
    PUBLIC_HEADER "${public_headers}"
)

if(MSVC)
    set_target_properties(libhl
        PROPERTIES
        OUTPUT_NAME libhl
    )
else()
    set_target_properties(libhl
        PROPERTIES
        OUTPUT_NAME hl
    )
endif()

set_target_properties(libhl
    PROPERTIES
    VERSION ${HL_VERSION}
    SOVERSION ${HL_VERSION_MAJOR}
    COMPILE_DEFINITIONS "_USRDLL;LIBHL_EXPORTS;PCRE2_CODE_UNIT_WIDTH=16"
)

if(WITH_SYSTEM_PCRE2)
    target_link_libraries(libhl pcre2-16)
else()
    target_sources(libhl PRIVATE ${pcre_srcs})
    target_include_directories(libhl PRIVATE include/pcre)
    target_compile_definitions(libhl PRIVATE HAVE_CONFIG_H PCRE2_STATIC)
endif()

if(APPLE)
    target_include_directories(libhl PRIVATE include)
endif()

if(WIN32)
    target_link_libraries(libhl ws2_32 user32 winmm)
else()
    target_link_libraries(libhl m ${CMAKE_DL_LIBS})

    if(ANDROID)
        target_link_libraries(libhl log)
    else()
        target_link_libraries(libhl pthread)
    endif()
endif()

if (WITH_VM)
    add_executable(hl
        src/code.c
        src/jit.c
        src/jit_emit.c
        src/jit_regs.c
        src/jit_x86_64.c
        src/jit_dump.c
        src/main.c
        src/module.c
        src/reload.c
        src/debugger.c
        src/profile.c
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
        target_compile_options(hl PRIVATE -fno-omit-frame-pointer)
    endif()
    # flat package: hl may be copied to <prefix>/bin with libs in <prefix>/lib
    if(FLAT_INSTALL_TREE)
        set(HL_RPATH_LIBDIR lib)
    else()
        set(HL_RPATH_LIBDIR ${CMAKE_INSTALL_LIBDIR})
    endif()
    if(APPLE)
        set_target_properties(hl PROPERTIES
            INSTALL_RPATH "@executable_path;@executable_path/../${HL_RPATH_LIBDIR}"
        )
    elseif (UNIX)
        set_target_properties(hl PROPERTIES
            INSTALL_RPATH "$ORIGIN;$ORIGIN/../${HL_RPATH_LIBDIR}"
        )
    endif()

    target_link_libraries(hl libhl)

    if (WIN32)
        target_link_libraries(hl user32)
    endif()
endif()

if(BUILD_TESTING)

    find_program(
        HAXE_COMPILER
        haxe
    )

    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
        SET(HAXE_HL_FLAGS -D hl-legacy32)
    endif()

    if(MINGW)
        set(HLC_LIBRARIES dbghelp)
    endif()

    #####################
    # hello.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main HelloWorld
    )
    add_custom_target(hello.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello.hl
    )

    #####################
    # threads.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main Threads
    )
    add_custom_target(threads.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads.hl
    )

    #####################
    # manyargs.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/manyargs.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/manyargs.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main ManyArgs
    )
    add_custom_target(manyargs.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/manyargs.hl
    )

    #####################
    # nativeclosure.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/nativeclosure.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/nativeclosure.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main NativeClosure
    )
    add_custom_target(nativeclosure.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/nativeclosure.hl
    )

    #####################
    # i64tofloat.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/i64tofloat.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/i64tofloat.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main I64ToFloat
    )
    add_custom_target(i64tofloat.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/i64tofloat.hl
    )

    #####################
    # stacksymbol.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main StackSymbol
    )
    add_custom_target(stacksymbol.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol.hl
    )

    #####################
    # todyn.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/todyn.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/todyn.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main ToDyn
    )
    add_custom_target(todyn.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/todyn.hl
    )

    #####################
    # jitcodegen.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/jitcodegen.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/jitcodegen.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main JitCodegen
    )
    add_custom_target(jitcodegen.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/jitcodegen.hl
    )

    #####################
    # closuresingle.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/closuresingle.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/closuresingle.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main ClosureSingle
    )
    add_custom_target(closuresingle.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/closuresingle.hl
    )

    #####################
    # dyncall.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/dyncall.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/dyncall.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main DynCall
    )
    add_custom_target(dyncall.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/dyncall.hl
    )

    #####################
    # surrogate.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/surrogate.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/surrogate.hl
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main Surrogate
    )
    add_custom_target(surrogate.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/surrogate.hl
    )

    #####################
    # reload.hl (hot reload : the other files are the same program built with other defines, see Reload.hx)

    set(RELOAD_v1 -D v1)
    set(RELOAD_v2 -D v2)
    set(RELOAD_bad -D v2 -D bad)
    set(RELOAD_v3 -D v3)
    set(RELOAD_v4 -D v4)
    set(RELOAD_many -D v4 -D many)
    set(RELOAD_v5 -D v4 -D v5)
    set(RELOAD_v6 -D v4 -D v5 -D v6)
    set(RELOAD_some -D v4 -D v5 -D v6 -D some)
    set(RELOAD_v7 -D v4 -D v5 -D v6 -D v7 --macro "addGlobalMetadata('Type','@:build(Strings.failing())')")
    set(RELOAD_STRICT_FLAGS -D strict_reload --macro "addGlobalMetadata('Type','@:build(Strings.reloadHook())')")
    set(RELOAD_strict_base ${RELOAD_STRICT_FLAGS})
    set(RELOAD_strict_layout ${RELOAD_STRICT_FLAGS} -D strict_body -D strict_layout)
    set(RELOAD_strict_signature ${RELOAD_STRICT_FLAGS} -D strict_signature)
    set(RELOAD_strict_nested ${RELOAD_STRICT_FLAGS} -D strict_nested)
    set(RELOAD_strict_native ${RELOAD_STRICT_FLAGS} -D strict_native)
    set(RELOAD_strict_string ${RELOAD_STRICT_FLAGS} -D strict_string)
    set(RELOAD_strict_bytes ${RELOAD_STRICT_FLAGS} -D strict_string -D strict_bytes)
    set(RELOAD_strict_body ${RELOAD_strict_bytes} -D strict_body)
    set(RELOAD_strict_body_again ${RELOAD_strict_body} -D strict_body_again)
    set(RELOAD_PATCHES)
    set(RELOAD_STRICT_FIXTURES)
    foreach(v v1 v2 bad v3 v4 many v5 v6 some v7
              strict_base strict_layout strict_signature strict_nested strict_native
              strict_string strict_bytes strict_body strict_body_again)
        add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_${v}.hl
            COMMAND ${HAXE_COMPILER}
                ${HAXE_HL_FLAGS}
                ${RELOAD_${v}}
                -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_${v}.hl
                -cp ${CMAKE_SOURCE_DIR}/other/tests -main Reload
            DEPENDS ${CMAKE_SOURCE_DIR}/other/tests/Reload.hx
            VERBATIM
        )
        if(v MATCHES "^strict_")
            list(APPEND RELOAD_STRICT_FIXTURES ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_${v}.hl)
        elseif(NOT v STREQUAL v1)
            list(APPEND RELOAD_PATCHES ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_${v}.hl)
        endif()
    endforeach()
    add_custom_target(reload.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_v1.hl ${RELOAD_PATCHES}
            ${RELOAD_STRICT_FIXTURES}
    )

    #####################
    # plugin.hl (HL plugins need Haxe 5)

    execute_process(COMMAND ${HAXE_COMPILER} --version
        OUTPUT_VARIABLE HAXE_VERSION ERROR_VARIABLE HAXE_VERSION)
    if(HAXE_VERSION MATCHES "^[5-9]")
        foreach(name plugin host deep reload)
            add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_${name}.hl
                COMMAND ${HAXE_COMPILER}
                    ${HAXE_HL_FLAGS}
                    --cwd ${CMAKE_SOURCE_DIR}/other/tests/plugin ${name}.hxml
                    -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_${name}.hl
            )
        endforeach()
        # the same program with another body of value(), applied as a hot reload patch (see PluginReload.hx)
        add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_reload_v2.hl
            COMMAND ${HAXE_COMPILER}
                ${HAXE_HL_FLAGS}
                --cwd ${CMAKE_SOURCE_DIR}/other/tests/plugin reload.hxml -D v2
                -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_reload_v2.hl
        )
        add_custom_target(plugin.hl ALL
            DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_plugin.hl
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_host.hl
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_deep.hl
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_reload.hl
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_reload_v2.hl
        )
    endif()

    #####################
    # uvsample.hl

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample.hl
        COMMAND ${HAXE_COMPILER}
            ${HAXE_HL_FLAGS}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample.hl
            -cp ${CMAKE_SOURCE_DIR}/other/uvsample -main UVSample
    )
    add_custom_target(uvsample.hl ALL
        DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample.hl
    )

    #####################
    # harfbuzztest.hl

    if(WITH_HARFBUZZ)
        add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest.hl
            COMMAND ${HAXE_COMPILER}
                ${HAXE_HL_FLAGS}
                -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest.hl
                -cp ${CMAKE_SOURCE_DIR}/other/tests -cp ${CMAKE_SOURCE_DIR}/libs/harfbuzz -main HarfbuzzTest
        )
        add_custom_target(harfbuzztest.hl ALL
            DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest.hl
        )
    endif()

    #####################
    # opustest.hl

    # WITH_FMT is declared in libs/, after the tests: undefined means its default, on
    if(WITH_OPUS AND (NOT DEFINED WITH_FMT OR WITH_FMT))
        set(OPUS_TESTS ON)
    endif()
    if(OPUS_TESTS)
        add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest.hl
            COMMAND ${HAXE_COMPILER}
                ${HAXE_HL_FLAGS}
                -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest.hl
                -cp ${CMAKE_SOURCE_DIR}/other/tests -main OpusTest
        )
        add_custom_target(opustest.hl ALL
            DEPENDS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest.hl
        )
    endif()

    #####################
    # hello.c

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello/hello.c
        COMMAND ${HAXE_COMPILER}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello/hello.c
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main HelloWorld
    )
    add_executable(hello
        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello/hello.c
    )
    set_target_properties(hello
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello
    )
    target_include_directories(hello
        PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello
    )
    target_link_libraries(hello
        libhl
        ${HLC_LIBRARIES}
    )

    #####################
    # threads.c

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads/threads.c
        COMMAND ${HAXE_COMPILER}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads/threads.c
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main Threads
    )
    add_executable(threads
        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads/threads.c
    )
    set_target_properties(threads
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads
    )
    target_include_directories(threads
        PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads
    )
    target_link_libraries(threads
        libhl
        ${HLC_LIBRARIES}
    )

    #####################
    # stacksymbol.c

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol/stacksymbol.c
        COMMAND ${HAXE_COMPILER}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol/stacksymbol.c
            -cp ${CMAKE_SOURCE_DIR}/other/tests -main StackSymbol
    )
    add_executable(stacksymbol
        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol/stacksymbol.c
    )
    set_target_properties(stacksymbol
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol
    )
    target_include_directories(stacksymbol
        PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol
    )
    target_link_libraries(stacksymbol
        libhl
        ${HLC_LIBRARIES}
    )

    #####################
    # uvsample.c

    add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample/uvsample.c
        COMMAND ${HAXE_COMPILER}
            -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample/uvsample.c
            -cp ${CMAKE_SOURCE_DIR}/other/uvsample -main UVSample
    )
    add_executable(uvsample
        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample/uvsample.c
    )
    set_target_properties(uvsample
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample
    )
    target_include_directories(uvsample
        PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample
    )
    target_link_libraries(uvsample
        libhl
        uv.hdll
        ${HLC_LIBRARIES}
    )

    #####################
    # harfbuzztest.c

    if(WITH_HARFBUZZ)
        add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest/harfbuzztest.c
            COMMAND ${HAXE_COMPILER}
                -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest/harfbuzztest.c
                -cp ${CMAKE_SOURCE_DIR}/other/tests -cp ${CMAKE_SOURCE_DIR}/libs/harfbuzz -main HarfbuzzTest
        )
        add_executable(harfbuzztest
            ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest/harfbuzztest.c
        )
        set_target_properties(harfbuzztest
            PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest
        )
        target_include_directories(harfbuzztest
            PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest
        )
        target_link_libraries(harfbuzztest
            libhl
            harfbuzz.hdll
            ${HLC_LIBRARIES}
        )
    endif()

    #####################
    # opustest.c

    if(OPUS_TESTS)
        add_custom_command(OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest/opustest.c
            COMMAND ${HAXE_COMPILER}
                -hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest/opustest.c
                -cp ${CMAKE_SOURCE_DIR}/other/tests -main OpusTest
        )
        add_executable(opustest
            ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest/opustest.c
        )
        set_target_properties(opustest
            PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest
        )
        target_include_directories(opustest
            PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest
        )
        target_link_libraries(opustest
            libhl
            fmt.hdll
            ${HLC_LIBRARIES}
        )
    endif()

    #####################
    # header_macro_clashes.c

    add_executable(header_macro_clashes
        ${CMAKE_SOURCE_DIR}/other/tests/header_macro_clashes/header_macro_clashes.c
    )
    set_target_properties(header_macro_clashes
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/
    )
    target_link_libraries(header_macro_clashes
        libhl
        ${HLC_LIBRARIES}
    )

    #####################
    # from_utf8.c

    add_executable(from_utf8
        ${CMAKE_SOURCE_DIR}/other/tests/from_utf8.c
    )
    set_target_properties(from_utf8
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/
    )
    target_link_libraries(from_utf8
        libhl
    )

    #####################
    # Tests
    if (WITH_VM)
        add_test(NAME version
            COMMAND hl --version
        )
        set_tests_properties(version
            PROPERTIES
            PASS_REGULAR_EXPRESSION "${HL_VERSION}"
        )

        add_test(NAME hello.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/hello.hl
        )
        add_test(NAME threads.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/threads.hl
        )
        add_test(NAME manyargs.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/manyargs.hl
        )
        add_test(NAME nativeclosure.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/nativeclosure.hl
        )
        add_test(NAME i64tofloat.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/i64tofloat.hl
        )
        add_test(NAME stacksymbol.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/stacksymbol.hl
        )
        add_test(NAME todyn.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/todyn.hl
        )
        add_test(NAME jitcodegen.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/jitcodegen.hl
        )
        add_test(NAME closuresingle.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/closuresingle.hl
        )
        add_test(NAME dyncall.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/dyncall.hl
        )
        add_test(NAME surrogate.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/surrogate.hl
        )
        add_test(NAME reload.hl
            COMMAND hl --hot-reload ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_v1.hl
                ${RELOAD_PATCHES}
        )
        set_tests_properties(reload.hl
            PROPERTIES
            PASS_REGULAR_EXPRESSION "refused=true value=181 roots=0.*before=181 reloaded=true value=182.*added=old3old4 reloaded=true added=new3new4.*many=false 0 added=new3new4.*\\[HotReload\\] 1 changes[\r\n]+string=true added=new5!true.*class=true added=new65true value=182.*some=true 3000 again=true 0[\r\n]+(\\[HotReload\\] Type [^\r\n]+ has changed[\r\n]+)*\\[HotReload\\] [0-9]+ changes[\r\n]+failing=init failed again=false added=new7new5!true"
        )
        add_test(NAME reload-strict.hl
            COMMAND hl --hot-reload ${RELOAD_STRICT_FIXTURES}
        )
        add_test(NAME reload-strict-disabled.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/reload_strict_base.hl
        )
        if(TARGET plugin.hl)
            add_test(NAME plugin.hl
                COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_host.hl
                    ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_plugin.hl
                    ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_deep.hl
            )
            add_test(NAME plugin_reload.hl
                COMMAND hl --hot-reload ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_reload.hl
                    ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_plugin.hl
                    ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/plugin_reload_v2.hl
            )
        endif()
        add_test(NAME uvsample.hl
            COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/uvsample.hl 6001
        )
        if(WITH_HARFBUZZ)
            add_test(NAME harfbuzztest.hl
                COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/harfbuzztest.hl ${CMAKE_SOURCE_DIR}/other/tests/fonts
            )
        endif()
        if(OPUS_TESTS)
            add_test(NAME opustest.hl
                COMMAND hl ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/test/opustest.hl ${CMAKE_SOURCE_DIR}/other/tests/opus
            )
        endif()
    endif()

    add_test(NAME hello
        COMMAND hello
    )
    add_test(NAME threads
        COMMAND threads
    )
    add_test(NAME stacksymbol
        COMMAND stacksymbol
    )
    add_test(NAME uvsample
        COMMAND uvsample 6002
    )
    if(WITH_HARFBUZZ)
        add_test(NAME harfbuzztest
            COMMAND harfbuzztest ${CMAKE_SOURCE_DIR}/other/tests/fonts
        )
    endif()
    if(OPUS_TESTS)
        add_test(NAME opustest
            COMMAND opustest ${CMAKE_SOURCE_DIR}/other/tests/opus
        )
    endif()
    add_test(NAME from_utf8
        COMMAND from_utf8
    )
endif()

#####################
# Packaging

set(CPACK_OUTPUT_FILE_PREFIX ${OUTPUT_DIR})

set(CPACK_PACKAGE_VENDOR "Haxe Foundation")
set(CPACK_PACKAGE_VERSION_MAJOR ${HL_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR ${HL_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH ${HL_VERSION_PATCH})

if(WIN32)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR "TGZ")
endif()

set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")

set(HDLL_DESTINATION
    ${CMAKE_INSTALL_LIBDIR}
)

set(INSTALL_TARGETS libhl)
if (WITH_VM)
    list(APPEND INSTALL_TARGETS hl)
endif()

install(
    TARGETS
        ${INSTALL_TARGETS}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(
    FILES src/hlc_main.c
    TYPE INCLUDE
)

# uninstall target
# https://gitlab.kitware.com/cmake/community/wikis/FAQ#can-i-do-make-uninstall-with-cmake
if(NOT TARGET uninstall)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/other/cmake/cmake_uninstall.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake"
        IMMEDIATE @ONLY)

    add_custom_target(uninstall
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake)
endif()


if(
    NOT DEFINED ENV{APPVEYOR_REPO_TAG_NAME}
    AND
    DEFINED ENV{APPVEYOR_REPO_COMMIT}
)
    string(SUBSTRING $ENV{APPVEYOR_REPO_COMMIT} 0 7 short_commit)
endif()

if(NOT DEFINED ENV{TRAVIS_TAG} AND DEFINED ENV{TRAVIS_COMMIT})
    string(SUBSTRING $ENV{TRAVIS_COMMIT} 0 7 short_commit)
endif()

if(DEFINED short_commit)
    set(CPACK_PACKAGE_VERSION "${HL_VERSION}+${short_commit}")
endif()


include(CPack)

add_subdirectory(libs)
