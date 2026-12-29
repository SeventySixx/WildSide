# libarchive and the compression libraries it reads with, for the installer: the ROM may come in an archive. All are
# fetched at fixed versions and checksums and built once, while configuring, into a folder of their own.
include(FetchContent)
enable_language(C)

set(WS_ARCHIVE_DIR ${CMAKE_BINARY_DIR}/_archive)
set(WS_ARCHIVE_PREFIX ${WS_ARCHIVE_DIR}/prefix)

# The sources are only fetched: SOURCE_SUBDIR names nothing, so they are not added to this build.
function(ws_fetch name url hash)
    FetchContent_Declare(${name} URL ${url} URL_HASH SHA256=${hash} SOURCE_SUBDIR none)
    FetchContent_MakeAvailable(${name})
    set(${name}_SOURCE_DIR ${${name}_SOURCE_DIR} PARENT_SCOPE)
endfunction()

ws_fetch(zlib https://github.com/madler/zlib/releases/download/v1.4/zlib-1.4.tar.gz
    02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584)
ws_fetch(bzip2 https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
    ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269)
ws_fetch(xz https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz
    7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789)
ws_fetch(libarchive https://github.com/libarchive/libarchive/releases/download/v3.8.12/libarchive-3.8.12.tar.gz
    6f7a14d9988277aa115ef9b6c83a4aaae8e0ff0aa5861ed1e743dbd81f4d7454)

function(ws_run what)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Cannot ${what}:\n${output}")
    endif()
endfunction()

# Builds and installs one library, unless this very version already is.
function(ws_library name version source)
    set(stamp ${WS_ARCHIVE_PREFIX}/${name}-${version}.built)
    if(EXISTS ${stamp})
        return()
    endif()
    message(STATUS "Building ${name} ${version}")
    set(build ${WS_ARCHIVE_DIR}/${name})
    ws_run("configure ${name}" ${CMAKE_COMMAND} -S ${source} -B ${build} -G ${CMAKE_GENERATOR}
        -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM} -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=${WS_ARCHIVE_PREFIX}
        -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF ${ARGN})
    ws_run("build ${name}" ${CMAKE_COMMAND} --build ${build})
    ws_run("install ${name}" ${CMAKE_COMMAND} --install ${build})
    file(TOUCH ${stamp})
endfunction()

# What a library has installed: its file name differs between systems and versions.
function(ws_installed variable)
    foreach(name IN LISTS ARGN)
        if(EXISTS ${WS_ARCHIVE_PREFIX}/lib/lib${name}.a)
            set(${variable} ${WS_ARCHIVE_PREFIX}/lib/lib${name}.a PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "None of ${ARGN} in ${WS_ARCHIVE_PREFIX}/lib")
endfunction()

ws_library(zlib 1.4 ${zlib_SOURCE_DIR} -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF)
ws_installed(WS_ZLIB zs zlibstatic z)
ws_library(bzip2 1.0.8 ${CMAKE_CURRENT_LIST_DIR}/bzip2 -DBZIP2_SOURCE=${bzip2_SOURCE_DIR})
ws_installed(WS_BZIP2 bz2)
ws_library(xz 5.8.5 ${xz_SOURCE_DIR} -DXZ_NLS=OFF -DXZ_DOC=OFF -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF
    -DXZ_TOOL_LZMADEC=OFF -DXZ_TOOL_LZMAINFO=OFF -DXZ_TOOL_SCRIPTS=OFF)
ws_installed(WS_LZMA lzma)

# Nothing of the system is taken in: the same formats everywhere.
set(off)
foreach(option WERROR TEST INSTALL_TOOLS TAR CPIO CAT UNZIP OPENSSL MBEDTLS NETTLE LIBB2 LZ4 LZO ZSTD LIBXML2 BSDXML
        EXPAT WIN32_XMLLITE PCREPOSIX PCRE2POSIX CNG ACL XATTR ICONV)
    list(APPEND off -DENABLE_${option}=OFF)
endforeach()
ws_library(libarchive 3.8.12 ${libarchive_SOURCE_DIR} ${off}
    -DZLIB_INCLUDE_DIR=${WS_ARCHIVE_PREFIX}/include -DZLIB_LIBRARY=${WS_ZLIB}
    -DBZIP2_INCLUDE_DIR=${WS_ARCHIVE_PREFIX}/include -DBZIP2_LIBRARIES=${WS_BZIP2} -DBZIP2_LIBRARY_RELEASE=${WS_BZIP2}
    -DLIBLZMA_INCLUDE_DIR=${WS_ARCHIVE_PREFIX}/include -DLIBLZMA_LIBRARY=${WS_LZMA})
ws_installed(WS_LIBARCHIVE archive_static archive)

add_library(ws_libarchive INTERFACE)
target_include_directories(ws_libarchive SYSTEM INTERFACE ${WS_ARCHIVE_PREFIX}/include)
target_compile_definitions(ws_libarchive INTERFACE LIBARCHIVE_STATIC)
target_link_libraries(ws_libarchive INTERFACE ${WS_LIBARCHIVE} ${WS_LZMA} ${WS_ZLIB} ${WS_BZIP2})
if(WIN32)
    target_link_libraries(ws_libarchive INTERFACE bcrypt)  # its random numbers
endif()
