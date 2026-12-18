cmake_minimum_required(VERSION 3.11)
project(liric VERSION 0.1.0 LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# openlibm hand-written asm contains R_X86_64_32S relocations incompatible
# with PIE executables; disable PIE globally for all executables.
if(UNIX AND NOT APPLE)
    add_link_options($<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-no-pie>)
endif()

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_C_FLAGS_RELEASE "-O2 -g -fno-omit-frame-pointer -DNDEBUG"
    CACHE STRING "Release C flags" FORCE)
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-O2 -g -fno-omit-frame-pointer -DNDEBUG"
    CACHE STRING "RelWithDebInfo C flags" FORCE)

option(LIRIC_ENABLE_LTO "Enable interprocedural optimization (LTO/IPO)" OFF)
option(LIRIC_LFORTRAN_NO_LTO
    "Disable IPO for the liric libraries that LFortran links"
    ON)
if(LIRIC_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT LIRIC_IPO_SUPPORTED OUTPUT LIRIC_IPO_ERROR)
    if(LIRIC_IPO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO TRUE)
    else()
        message(WARNING "LTO requested but unsupported: ${LIRIC_IPO_ERROR}")
    endif()
endif()

add_compile_options(-Wall -Wextra -Wpedantic -Werror)

option(WITH_REAL_LLVM_BACKEND "Enable real LLVM C API backend for mode 'llvm'" OFF)
set(LIRIC_LLVM_CONFIG_EXE "" CACHE FILEPATH "Path to llvm-config for real LLVM backend")
if(NOT LIRIC_LLVM_CONFIG_EXE)
    if(EXISTS "/opt/homebrew/opt/llvm@20/bin/llvm-config")
        set(LIRIC_LLVM_CONFIG_EXE "/opt/homebrew/opt/llvm@20/bin/llvm-config")
    elseif(EXISTS "/usr/local/opt/llvm@20/bin/llvm-config")
        set(LIRIC_LLVM_CONFIG_EXE "/usr/local/opt/llvm@20/bin/llvm-config")
    endif()
endif()
set(LIRIC_LLVM_COMPAT_MIN_MAJOR "11")
set(LIRIC_HAVE_LLVM_C_LLJIT 0)
set(LIRIC_HAVE_LLVM_ORC_LLJIT_GET_DATALAYOUT_STR 0)

set(LIRIC_REAL_LLVM_INCLUDE_DIR "")
set(LIRIC_REAL_LLVM_CFLAGS_LIST "")
set(LIRIC_REAL_LLVM_LDFLAGS_LIST "")
set(LIRIC_REAL_LLVM_LIBS_LIST "")
set(LIRIC_REAL_LLVM_SYSTEM_LIBS_LIST "")
set(LIRIC_BACKEND_LLVM_VERSION "")
set(LIRIC_BACKEND_LLVM_VERSION_MAJOR "0")

if(WITH_REAL_LLVM_BACKEND)
    if(LIRIC_LLVM_CONFIG_EXE)
        set(LLVM_BACKEND_CONFIG_EXE "${LIRIC_LLVM_CONFIG_EXE}")
    else()
        find_program(LLVM_BACKEND_CONFIG_EXE llvm-config)
    endif()
    if(NOT LLVM_BACKEND_CONFIG_EXE)
        message(FATAL_ERROR "WITH_REAL_LLVM_BACKEND=ON requires llvm-config (or set LIRIC_LLVM_CONFIG_EXE)")
    endif()

    execute_process(
        COMMAND ${LLVM_BACKEND_CONFIG_EXE} --version
        OUTPUT_VARIABLE LIRIC_BACKEND_LLVM_VERSION
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    string(REGEX MATCH "^[0-9]+" LIRIC_BACKEND_LLVM_VERSION_MAJOR "${LIRIC_BACKEND_LLVM_VERSION}")
    if(NOT LIRIC_BACKEND_LLVM_VERSION_MAJOR)
        message(FATAL_ERROR "Could not parse LLVM major version from: ${LIRIC_BACKEND_LLVM_VERSION}")
    endif()
    string(REGEX MATCH "^[0-9]+\\.([0-9]+)" _ver_match "${LIRIC_BACKEND_LLVM_VERSION}")
    set(LIRIC_BACKEND_LLVM_VERSION_MINOR "${CMAKE_MATCH_1}")
    if(NOT LIRIC_BACKEND_LLVM_VERSION_MINOR)
        set(LIRIC_BACKEND_LLVM_VERSION_MINOR 0)
    endif()
    math(EXPR LIRIC_BACKEND_LLVM_VERSION_NUM
        "${LIRIC_BACKEND_LLVM_VERSION_MAJOR} * 100 + ${LIRIC_BACKEND_LLVM_VERSION_MINOR}")

    execute_process(
        COMMAND ${LLVM_BACKEND_CONFIG_EXE} --includedir
        OUTPUT_VARIABLE LIRIC_REAL_LLVM_INCLUDE_DIR
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND ${LLVM_BACKEND_CONFIG_EXE} --cflags
        OUTPUT_VARIABLE LIRIC_REAL_LLVM_CFLAGS
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND ${LLVM_BACKEND_CONFIG_EXE} --ldflags
        OUTPUT_VARIABLE LIRIC_REAL_LLVM_LDFLAGS
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND ${LLVM_BACKEND_CONFIG_EXE} --libs all
        OUTPUT_VARIABLE LIRIC_REAL_LLVM_LIBS
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND ${LLVM_BACKEND_CONFIG_EXE} --system-libs
        OUTPUT_VARIABLE LIRIC_REAL_LLVM_SYSTEM_LIBS
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )

    separate_arguments(LIRIC_REAL_LLVM_CFLAGS_LIST NATIVE_COMMAND "${LIRIC_REAL_LLVM_CFLAGS}")
    separate_arguments(LIRIC_REAL_LLVM_LDFLAGS_LIST NATIVE_COMMAND "${LIRIC_REAL_LLVM_LDFLAGS}")
    separate_arguments(LIRIC_REAL_LLVM_LIBS_LIST NATIVE_COMMAND "${LIRIC_REAL_LLVM_LIBS}")
    separate_arguments(LIRIC_REAL_LLVM_SYSTEM_LIBS_LIST NATIVE_COMMAND "${LIRIC_REAL_LLVM_SYSTEM_LIBS}")

    if(EXISTS "${LIRIC_REAL_LLVM_INCLUDE_DIR}/llvm-c/LLJIT.h")
        set(LIRIC_HAVE_LLVM_C_LLJIT 1)
        file(READ "${LIRIC_REAL_LLVM_INCLUDE_DIR}/llvm-c/LLJIT.h"
            LIRIC_LLJIT_C_HEADER)
        if(LIRIC_LLJIT_C_HEADER MATCHES "LLVMOrcLLJITGetDataLayoutStr")
            set(LIRIC_HAVE_LLVM_ORC_LLJIT_GET_DATALAYOUT_STR 1)
        endif()
        unset(LIRIC_LLJIT_C_HEADER)
    endif()

    message(STATUS "Real LLVM backend enabled (llvm-config=${LLVM_BACKEND_CONFIG_EXE}, version=${LIRIC_BACKEND_LLVM_VERSION})")
endif()

option(WITH_LLVM_COMPAT "Build LLVM C++ compatibility layer tests" OFF)
if(WITH_REAL_LLVM_BACKEND AND WITH_LLVM_COMPAT)
    if(LIRIC_BACKEND_LLVM_VERSION_MAJOR LESS LIRIC_LLVM_COMPAT_MIN_MAJOR)
        message(FATAL_ERROR
            "Unsupported configuration: WITH_REAL_LLVM_BACKEND=ON and WITH_LLVM_COMPAT=ON "
            "requires LLVM >= ${LIRIC_LLVM_COMPAT_MIN_MAJOR}, but detected LLVM "
            "${LIRIC_BACKEND_LLVM_VERSION}. Reconfigure with -DWITH_LLVM_COMPAT=OFF for this LLVM version."
        )
    endif()
endif()

if(UNIX AND NOT APPLE)
    add_link_options("$<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-rdynamic>")
endif()

# --- OpenLibm: standalone math library (sin, cos, exp, log, sqrt, pow, ...) ---
include(FetchContent)
FetchContent_Declare(openlibm
    GIT_REPOSITORY https://github.com/JuliaMath/openlibm.git
    GIT_TAG        v0.8.8
    GIT_SHALLOW    TRUE
)
# OpenLibm uses Make, not CMake; populate without configuring.
if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()
FetchContent_Populate(openlibm)
if(POLICY CMP0169)
    cmake_policy(SET CMP0169 NEW)
endif()

file(GLOB OPENLIBM_SRC_C "${openlibm_SOURCE_DIR}/src/*.c")
foreach(_f s_ccos s_ccosf s_csin s_csinf s_ctan s_ctanf)
    list(REMOVE_ITEM OPENLIBM_SRC_C "${openlibm_SOURCE_DIR}/src/${_f}.c")
endforeach()
# OpenLibm long-double files that use #error "Unsupported long double format"
# when LDBL_MANT_DIG is not 64 (ld80) or 113 (ld128). On macOS arm64,
# long double == double (LDBL_MANT_DIG == 53), so these must be excluded.
# Also exclude complex long-double functions that use MACHEPL.
set(_openlibm_ld_exclude
    s_cbrtl s_cosl s_frexpl s_nextafterl s_nexttoward s_rintl
    s_scalbnl s_sincosl s_sinl s_tanl
    s_casinl s_ctanl s_csinl s_ccosl s_cexpl s_clogl s_catanl
    s_cpowl s_csqrtl s_catanhl s_ceill s_floorl s_truncl
    s_modfl s_fmal s_nanl
)
if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    foreach(_f ${_openlibm_ld_exclude})
        list(REMOVE_ITEM OPENLIBM_SRC_C "${openlibm_SOURCE_DIR}/src/${_f}.c")
    endforeach()
endif()

set(OPENLIBM_ARCH_C "")
set(OPENLIBM_ARCH_ASM "")
set(OPENLIBM_ARCH_INCLUDE_DIR "")
set(OPENLIBM_LD_INCLUDE_DIR "")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
    set(OPENLIBM_ARCH_INCLUDE_DIR "${openlibm_SOURCE_DIR}/amd64")
    set(OPENLIBM_LD_INCLUDE_DIR "${openlibm_SOURCE_DIR}/ld80")
    file(GLOB OPENLIBM_ARCH_C "${openlibm_SOURCE_DIR}/amd64/*.c")
    if(NOT WIN32)
        file(GLOB OPENLIBM_ARCH_ASM "${openlibm_SOURCE_DIR}/amd64/*.S")
    endif()
    # ld80/Make.files: only these files are part of the build
    set(OPENLIBM_LD_C
        "${openlibm_SOURCE_DIR}/ld80/invtrig.c"
        "${openlibm_SOURCE_DIR}/ld80/e_acoshl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_atanhl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_coshl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_expl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_lgammal_r.c"
        "${openlibm_SOURCE_DIR}/ld80/e_log10l.c"
        "${openlibm_SOURCE_DIR}/ld80/e_log2l.c"
        "${openlibm_SOURCE_DIR}/ld80/e_logl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_powl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_sinhl.c"
        "${openlibm_SOURCE_DIR}/ld80/e_tgammal.c"
        "${openlibm_SOURCE_DIR}/ld80/k_cosl.c"
        "${openlibm_SOURCE_DIR}/ld80/k_sinl.c"
        "${openlibm_SOURCE_DIR}/ld80/k_tanl.c"
        "${openlibm_SOURCE_DIR}/ld80/s_asinhl.c"
        "${openlibm_SOURCE_DIR}/ld80/s_erfl.c"
        "${openlibm_SOURCE_DIR}/ld80/s_exp2l.c"
        "${openlibm_SOURCE_DIR}/ld80/s_expm1l.c"
        "${openlibm_SOURCE_DIR}/ld80/s_log1pl.c"
        "${openlibm_SOURCE_DIR}/ld80/s_nanl.c"
        "${openlibm_SOURCE_DIR}/ld80/s_tanhl.c"
    )
    list(APPEND OPENLIBM_ARCH_C ${OPENLIBM_LD_C})
    # Remove src/ C files that have amd64 asm replacements
    foreach(_asm_file ${OPENLIBM_ARCH_ASM})
        get_filename_component(_stem "${_asm_file}" NAME_WE)
        list(REMOVE_ITEM OPENLIBM_SRC_C "${openlibm_SOURCE_DIR}/src/${_stem}.c")
    endforeach()
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(OPENLIBM_ARCH_INCLUDE_DIR "${openlibm_SOURCE_DIR}/aarch64")
    set(OPENLIBM_LD_INCLUDE_DIR "${openlibm_SOURCE_DIR}/ld128")
    file(GLOB OPENLIBM_ARCH_C "${openlibm_SOURCE_DIR}/aarch64/*.c")
    file(GLOB OPENLIBM_LD_C "${openlibm_SOURCE_DIR}/ld128/*.c")
    # Exclude ld128 files needing BSD machine/ieee.h or with C99 issues
    list(FILTER OPENLIBM_LD_C EXCLUDE REGEX "s_remquol\\.c|s_truncl\\.c|s_nextafterl\\.c")
    list(APPEND OPENLIBM_ARCH_C ${OPENLIBM_LD_C})
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "riscv64")
    set(OPENLIBM_ARCH_INCLUDE_DIR "${openlibm_SOURCE_DIR}/riscv64")
    set(OPENLIBM_LD_INCLUDE_DIR "${openlibm_SOURCE_DIR}/ld128")
    file(GLOB OPENLIBM_ARCH_C "${openlibm_SOURCE_DIR}/riscv64/*.c")
    file(GLOB OPENLIBM_LD_C "${openlibm_SOURCE_DIR}/ld128/*.c")
    list(FILTER OPENLIBM_LD_C EXCLUDE REGEX "s_remquol\\.c|s_truncl\\.c|s_nextafterl\\.c")
    list(APPEND OPENLIBM_ARCH_C ${OPENLIBM_LD_C})
endif()

set(OPENLIBM_ALL_SOURCES ${OPENLIBM_SRC_C} ${OPENLIBM_ARCH_C} ${OPENLIBM_ARCH_ASM})

set(OPENLIBM_INCLUDE_DIRS
    "${openlibm_SOURCE_DIR}/include"
    "${openlibm_SOURCE_DIR}/src"
    "${openlibm_SOURCE_DIR}"
)
if(OPENLIBM_ARCH_INCLUDE_DIR)
    list(APPEND OPENLIBM_INCLUDE_DIRS "${OPENLIBM_ARCH_INCLUDE_DIR}")
endif()
if(OPENLIBM_LD_INCLUDE_DIR)
    list(APPEND OPENLIBM_INCLUDE_DIRS "${OPENLIBM_LD_INCLUDE_DIR}")
endif()

set(OPENLIBM_COMPILE_FLAGS
    -std=c99 -fno-builtin -fno-strict-aliasing -O3 -w
    -D__BSD_VISIBLE -DASSEMBLER
)
# Position-independent code: required on macOS, optional on Linux
if(NOT APPLE)
    list(APPEND OPENLIBM_COMPILE_FLAGS -fno-pic -fno-pie -fno-stack-protector)
endif()
# --- end OpenLibm setup ---

# --- SLEEF: SIMD-vectorized math (AVX2, NEON) ---
option(WITH_SLEEF "Build with SLEEF SIMD math library" ON)
if(WITH_SLEEF)
    FetchContent_Declare(sleef
        GIT_REPOSITORY https://github.com/shibatch/sleef.git
        GIT_TAG        3.9.0
        GIT_SHALLOW    TRUE
    )
    set(SLEEF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(SLEEF_BUILD_DFT OFF CACHE BOOL "" FORCE)
    set(SLEEF_BUILD_SCALAR_LIB OFF CACHE BOOL "" FORCE)
    set(SLEEF_BUILD_GNUABI_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS_SAVED "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    # SLEEF does not compile cleanly with -Werror; temporarily remove it.
    get_directory_property(_saved_compile_opts COMPILE_OPTIONS)
    # Default Release dependencies use -g0, scoped to this directory only.
    # CMAKE_C_FLAGS_RELEASE deliberately
    # carries -g so liric's own objects stay symbolizable, but that variable also
    # reaches the FetchContent sub-build, and libsleef.a then carries 32,686,902
    # bytes of .debug_info (66 MB archive). Every executable that links a member
    # of it inherits ~1.6 MB of DWARF for math kernels nobody steps into in a
    # ffc backtrace - the ffc W0 debug-info diet measured this and filed it as
    # lazy-fortran/liric#535. COMPILE_OPTIONS are appended after
    # CMAKE_C_FLAGS_<CONFIG>, so this -g0 is the winning spelling inside the
    # sleef tree while liric's own -g is untouched (see the restore below).
    # Explicit debug profiles and sanitizer builds retain dependency symbols.
    set(_sleef_compile_options
        "$<$<NOT:$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>>:-g0>")
    set(_liric_sanitizer_flags "${CMAKE_C_FLAGS}"
        "${CMAKE_C_FLAGS_RELEASE}" "${CMAKE_C_FLAGS_RELWITHDEBINFO}"
        "${CMAKE_C_FLAGS_DEBUG}" "${CMAKE_C_FLAGS_MINSIZEREL}")
    if(_liric_sanitizer_flags MATCHES "-fsanitize=")
        set(_sleef_compile_options "")
    endif()
    set_directory_properties(PROPERTIES COMPILE_OPTIONS "${_sleef_compile_options}")
    FetchContent_MakeAvailable(sleef)
    set_directory_properties(PROPERTIES COMPILE_OPTIONS "${_saved_compile_opts}")
    set(BUILD_SHARED_LIBS "${BUILD_SHARED_LIBS_SAVED}" CACHE BOOL "" FORCE)
endif()
# --- end SLEEF setup ---

set(LIRIC_LIB_SOURCES
    src/arena.c
    src/ir.c
    src/tls.c
    src/lr_float128.c
    src/ll_lexer.c
    src/ll_parser.c
    src/frontend_common.c
    src/compile_mode.c
    src/bc_decode.c
    src/frontend_registry.c
    src/wasm_decode.c
    src/wasm_to_ir.c
    src/target_registry.c
    src/target_common.c
    src/target_x86_64.c
    src/target_aarch64.c
    src/target_riscv64.c
    src/jit.c
    src/liric.c
    src/compiler.c
    src/liric_compat.c
    src/llvm_c_shim.c
    src/llvm_compat_c.c
    src/session.c
    src/session_abi.c
    src/module_emit.c
    src/llvm_backend.c
    src/objfile.c
    src/objfile_macho.c
    src/objfile_elf.c
    src/sha256.c
    src/llvm_stubs.c
    src/platform/platform_intrinsics.c
    src/platform/platform_os.c
    src/runtime_archive.c
)
add_library(liric STATIC ${LIRIC_LIB_SOURCES})
target_include_directories(liric PUBLIC include)
target_include_directories(liric PRIVATE src)
# Embed OpenLibm objects into libliric.a
target_sources(liric PRIVATE ${OPENLIBM_ALL_SOURCES})
set_source_files_properties(${OPENLIBM_ALL_SOURCES} TARGET_DIRECTORY liric
    PROPERTIES COMPILE_OPTIONS "${OPENLIBM_COMPILE_FLAGS}"
              INCLUDE_DIRECTORIES "${OPENLIBM_INCLUDE_DIRS}"
)
if(WITH_SLEEF)
    target_link_libraries(liric PRIVATE sleef)
endif()
if(WITH_REAL_LLVM_BACKEND)
    target_include_directories(liric PRIVATE "${LIRIC_REAL_LLVM_INCLUDE_DIR}")
    target_compile_options(liric PRIVATE ${LIRIC_REAL_LLVM_CFLAGS_LIST})
    target_compile_definitions(liric PRIVATE
        LIRIC_HAVE_REAL_LLVM_BACKEND=1
        LIRIC_HAVE_LLVM_C_LLJIT=${LIRIC_HAVE_LLVM_C_LLJIT}
        LIRIC_BACKEND_LLVM_VERSION_MAJOR=${LIRIC_BACKEND_LLVM_VERSION_MAJOR}
        LIRIC_BACKEND_LLVM_VERSION_NUM=${LIRIC_BACKEND_LLVM_VERSION_NUM}
        LIRIC_HAVE_LLVM_ORC_LLJIT_GET_DATALAYOUT_STR=${LIRIC_HAVE_LLVM_ORC_LLJIT_GET_DATALAYOUT_STR}
    )
    target_link_options(liric PUBLIC ${LIRIC_REAL_LLVM_LDFLAGS_LIST})
    target_link_libraries(liric PRIVATE
        ${LIRIC_REAL_LLVM_LIBS_LIST}
        ${LIRIC_REAL_LLVM_SYSTEM_LIBS_LIST}
        stdc++
    )
endif()

# Build a second library without the real LLVM backend for downstream consumers
# (e.g. lfortran WITH_LIRIC) that must not link libLLVM.
if(WITH_REAL_LLVM_BACKEND)
    add_library(liric_nollvm STATIC ${LIRIC_LIB_SOURCES})
    target_include_directories(liric_nollvm PUBLIC include)
    target_include_directories(liric_nollvm PRIVATE src)
    target_sources(liric_nollvm PRIVATE ${OPENLIBM_ALL_SOURCES})
    set_source_files_properties(${OPENLIBM_ALL_SOURCES} TARGET_DIRECTORY liric_nollvm
        PROPERTIES COMPILE_OPTIONS "${OPENLIBM_COMPILE_FLAGS}"
                  INCLUDE_DIRECTORIES "${OPENLIBM_INCLUDE_DIRS}"
    )
    if(WITH_SLEEF)
        target_link_libraries(liric_nollvm PRIVATE sleef)
    endif()
    if(LIRIC_LFORTRAN_NO_LTO)
        set_property(TARGET liric_nollvm PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
        set_property(TARGET liric_nollvm PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE FALSE)
        set_property(TARGET liric_nollvm PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO FALSE)
        target_compile_options(liric_nollvm PRIVATE -fno-lto)
    endif()
endif()

add_executable(liric_bin tools/liric_main.c)
set_target_properties(liric_bin PROPERTIES OUTPUT_NAME liric)
set(LIRIC_PLATFORM_LIBS)
find_package(Threads REQUIRED)
if(UNIX AND NOT APPLE)
    list(APPEND LIRIC_PLATFORM_LIBS dl)
endif()
if(UNIX)
    list(APPEND LIRIC_PLATFORM_LIBS m)
endif()
list(APPEND LIRIC_PLATFORM_LIBS Threads::Threads)
target_link_libraries(liric_bin PRIVATE liric ${LIRIC_PLATFORM_LIBS})
target_include_directories(liric_bin PRIVATE src)

if(LIRIC_LFORTRAN_NO_LTO)
    set_property(TARGET liric PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
    set_property(TARGET liric PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE FALSE)
    set_property(TARGET liric PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO FALSE)
    target_compile_options(liric PRIVATE -fno-lto)
endif()

add_executable(liric_runtime_archive tools/liric_runtime_archive.c)
target_link_libraries(liric_runtime_archive PRIVATE liric ${LIRIC_PLATFORM_LIBS})
target_include_directories(liric_runtime_archive PRIVATE src)

add_executable(liric_stub_blobs tools/liric_stub_blobs.c)

add_custom_target(
    source_tree_purge_generated ALL
    COMMAND ${CMAKE_COMMAND}
        -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
        -DMODE=purge
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_source_tree_generated_artifacts.cmake
    COMMENT "Purge generated artifacts leaked into source tree"
)

enable_testing()
set(LIRIC_CTEST_WORK_ROOT "${CMAKE_CURRENT_BINARY_DIR}/ctest_work")
file(MAKE_DIRECTORY "${LIRIC_CTEST_WORK_ROOT}")

add_executable(test_liric
    tests/test_main.c
    tests/test_lexer.c
    tests/test_parser.c
    tests/test_codegen.c
    tests/test_targets.c
    tests/test_target_common.c
    tests/test_header_shared.c
    tests/test_jit.c
    tests/test_e2e.c
    tests/test_bc.c
    tests/test_wasm.c
    tests/test_builder.c
    tests/test_session.c
    tests/test_merge.c
    tests/test_objfile.c
    tests/test_platform_os.c
    tests/test_llvm_c_shim.c
)
target_link_libraries(test_liric PRIVATE liric ${LIRIC_PLATFORM_LIBS})
target_include_directories(test_liric PRIVATE src)
target_compile_definitions(test_liric PRIVATE
    LIRIC_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
if(WITH_REAL_LLVM_BACKEND)
    target_compile_definitions(test_liric PRIVATE
        LIRIC_HAVE_REAL_LLVM_BACKEND=1
        LIRIC_HAVE_LLVM_C_LLJIT=${LIRIC_HAVE_LLVM_C_LLJIT}
        LIRIC_BACKEND_LLVM_VERSION_MAJOR=${LIRIC_BACKEND_LLVM_VERSION_MAJOR}
    )
endif()
add_test(NAME liric_tests COMMAND test_liric)

add_executable(test_tls tests/test_tls.c)
target_link_libraries(test_tls PRIVATE liric ${LIRIC_PLATFORM_LIBS})
target_include_directories(test_tls PRIVATE src)
target_compile_definitions(test_tls PRIVATE
    LIRIC_TLS_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/thread_local_storage.ll")
add_test(NAME tls_storage_isel COMMAND test_tls)
set_tests_properties(tls_storage_isel PROPERTIES ENVIRONMENT "LIRIC_COMPILE_MODE=isel")
add_test(NAME tls_storage_roundtrip COMMAND test_tls --roundtrip)

add_test(NAME tls_storage_object COMMAND ${CMAKE_COMMAND}
    -DTEST_TLS=$<TARGET_FILE:test_tls> -DCC=${CMAKE_C_COMPILER}
    -DDRIVER=${CMAKE_CURRENT_SOURCE_DIR}/tests/tls_object_driver.c
    -DEXTERNAL_FIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/thread_local_external.ll
    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tls-object-test
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_tls_object.cmake)

find_program(LIRIC_TLS_LLVM_AS NAMES llvm-as llvm-as-21 llvm-as-20 llvm-as-19)
if(LIRIC_TLS_LLVM_AS)
    add_test(NAME tls_storage_bitcode COMMAND ${CMAKE_COMMAND}
        -DTEST_TLS=$<TARGET_FILE:test_tls> -DLLVM_AS=${LIRIC_TLS_LLVM_AS}
        -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/thread_local_storage.ll
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tls-bitcode-test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_tls_bitcode.cmake)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
    add_test(NAME tls_storage_executable COMMAND ${CMAKE_COMMAND}
        -DTEST_TLS=$<TARGET_FILE:test_tls>
        -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/thread_local_openmp.ll
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tls-executable-test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_tls_executable.cmake)
endif()

add_executable(test_public_session tests/test_public_session.c)
target_link_libraries(test_public_session PRIVATE liric ${LIRIC_PLATFORM_LIBS})
target_include_directories(test_public_session PRIVATE src)
add_test(NAME public_session_c_oracle COMMAND test_public_session)

if(UNIX)
    add_executable(test_tmpdir_session tests/test_tmpdir_session.c)
    target_link_libraries(test_tmpdir_session PRIVATE liric ${LIRIC_PLATFORM_LIBS})
    target_include_directories(test_tmpdir_session PRIVATE src)
    target_compile_definitions(test_tmpdir_session PRIVATE
        LIRIC_TEST_C_COMPILER="${CMAKE_C_COMPILER}")
    add_test(NAME tmpdir_session_c_oracle
        COMMAND test_tmpdir_session "${LIRIC_CTEST_WORK_ROOT}")
    add_executable(test_tmpfile_stream tests/test_tmpfile_stream.c)
    target_link_libraries(test_tmpfile_stream PRIVATE liric ${LIRIC_PLATFORM_LIBS})
    target_include_directories(test_tmpfile_stream PRIVATE src)
    add_test(NAME tmpfile_stream_c_oracle
        COMMAND test_tmpfile_stream "${LIRIC_CTEST_WORK_ROOT}")
    file(MAKE_DIRECTORY "${LIRIC_CTEST_WORK_ROOT}/public_session_scratch")
    set_tests_properties(public_session_c_oracle PROPERTIES ENVIRONMENT
        "TMPDIR=${LIRIC_CTEST_WORK_ROOT}/public_session_scratch")
endif()

add_test(
    NAME cmake_install_public_session_oracle
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
        -DPREFIX=${LIRIC_CTEST_WORK_ROOT}/cmake_install_public_session/prefix
        -DC_COMPILER=${CMAKE_C_COMPILER}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_cmake_install_public_session.cmake
)

add_test(
    NAME liric_cli_output_flag_auto_obj_no_main
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:liric_bin>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/no_main.ll
        -DOUT=${LIRIC_CTEST_WORK_ROOT}/liric_cli_emit_obj_test.o
        -DMODE=auto_object
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_obj_mode.cmake
)

add_test(
    NAME liric_cli_output_flag_o_suffix_forces_obj
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:liric_bin>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
        -DOUT=${LIRIC_CTEST_WORK_ROOT}/liric_cli_emit_obj_forced.o
        -DMODE=force_object_suffix
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_obj_mode.cmake
)

add_test(
    NAME liric_cli_default_emits_exe
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:liric_bin>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
        -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_default_emits_exe
        -DMODE=default
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_mode.cmake
)

add_test(
    NAME liric_cli_output_flag_emits_exe
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:liric_bin>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
        -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_output_flag_emits_exe
        -DOUT=${LIRIC_CTEST_WORK_ROOT}/liric_cli_output_flag_emits_exe/liric_cli_custom_out
        -DMODE=output
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_mode.cmake
)

add_test(
    NAME liric_cli_output_flag_jit_conflict
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:liric_bin>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
        -DOUT=${LIRIC_CTEST_WORK_ROOT}/liric_cli_emit_obj_conflict.o
        -DMODE=conflict
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_obj_mode.cmake
)

add_test(
    NAME liric_cli_legacy_emit_obj_rejected
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:liric_bin>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
        -DOUT=${LIRIC_CTEST_WORK_ROOT}/liric_cli_emit_obj_legacy.o
        -DMODE=legacy_flag_rejected
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_obj_mode.cmake
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|aarch64|arm64")
    add_test(
        NAME liric_cli_obj_powi_negative_exponent_link
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_obj_powi_neg.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_obj_powi_negative_exponent_link
            -DCC=${CMAKE_C_COMPILER}
            -DNM=${CMAKE_NM}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_obj_link_run.cmake
    )

    add_test(
        NAME liric_cli_obj_bitcount_intrinsics_link
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_obj_bitcount.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_obj_bitcount_intrinsics_link
            -DCC=${CMAKE_C_COMPILER}
            -DNM=${CMAKE_NM}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_obj_link_run.cmake
    )

    add_test(
        NAME liric_cli_exe_intrinsic_math
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_exec_math.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_intrinsic_math
            -DEXPECT_RC=20
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_run.cmake
    )

    add_test(
        NAME liric_cli_exe_intrinsic_funnel_shift
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_funnel_shift.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_intrinsic_funnel_shift
            -DEXPECT_RC=0
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_run.cmake
    )

    add_test(
        NAME liric_cli_exe_intrinsic_mem
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_exec_mem.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_intrinsic_mem
            -DEXPECT_RC=130
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_run.cmake
    )

    add_test(
        NAME liric_cli_exe_intrinsic_va_end_unsuffixed
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_exec_va_end_unsuffixed.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_intrinsic_va_end_unsuffixed
            -DEXPECT_RC=77
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_run.cmake
    )

    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
        add_test(
            NAME liric_cli_exe_issue512_dual_phi
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/issue_512_dual_phi.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_issue512_dual_phi
                -DEXPECT_RC=3
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_exe_run.cmake
        )
    endif()

    if(WITH_REAL_LLVM_BACKEND)
        add_test(
            NAME liric_cli_llvm_backend_roundtrip_ret42
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_llvm_backend_roundtrip_ret42
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_llvm_backend_run.cmake
        )

        add_test(
            NAME liric_cli_llvm_backend_roundtrip_dup_decl
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/llvm_roundtrip_dup_decl.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_llvm_backend_roundtrip_dup_decl
                -DCC=${CMAKE_C_COMPILER}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_llvm_backend_obj_run.cmake
        )

        add_test(
            NAME liric_cli_llvm_backend_roundtrip_mem
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/llvm_roundtrip_mem.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_llvm_backend_roundtrip_mem
                -DCC=${CMAKE_C_COMPILER}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_llvm_backend_obj_run.cmake
        )
    endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(QEMU_RISCV64_EXE qemu-riscv64)
    if(QEMU_RISCV64_EXE)
        add_test(
            NAME liric_cli_exe_riscv64im_qemu_ret42
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/ret_42.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64im_qemu_ret42
                -DTARGET=riscv64im
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_riscv64im_qemu_add_immediates
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_add_imm_42.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64im_qemu_add_immediates
                -DTARGET=riscv64im
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_riscv64gc_qemu_fp
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_fp_ret_9.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64gc_qemu_fp
                -DTARGET=riscv64gc
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=9
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_riscv64gc_qemu_alloca_select
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_alloca_select_42.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64gc_qemu_alloca_select
                -DTARGET=riscv64gc
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_riscv64gc_qemu_nested_calls
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_nested_calls_42.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64gc_qemu_nested_calls
                -DTARGET=riscv64gc
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )
        # A lost return address loops forever.
        set_tests_properties(liric_cli_exe_riscv64gc_qemu_nested_calls PROPERTIES TIMEOUT 30)

        add_test(
            NAME liric_cli_exe_riscv64gc_qemu_intrinsic_funnel_minmax
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_intrinsic_funnel_minmax.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64gc_qemu_intrinsic_funnel_minmax
                -DTARGET=riscv64gc
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_riscv64gc_qemu_intrinsic_math
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_intrinsic_math.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64gc_qemu_intrinsic_math
                -DTARGET=riscv64gc
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_riscv64gc_qemu_intrinsic_trig
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_intrinsic_trig.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_riscv64gc_qemu_intrinsic_trig
                -DTARGET=riscv64gc
                -DQEMU=${QEMU_RISCV64_EXE}
                -DEXPECT_RC=42
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )
    endif()

    find_program(QEMU_AARCH64_EXE qemu-aarch64)
    if(QEMU_AARCH64_EXE)
        add_test(
            NAME liric_cli_exe_aarch64_qemu_bitcount_intrinsics
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_obj_bitcount.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_aarch64_qemu_bitcount_intrinsics
                -DTARGET=aarch64
                -DQEMU=${QEMU_AARCH64_EXE}
                -DEXPECT_RC=0
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )

        add_test(
            NAME liric_cli_exe_aarch64_qemu_funnel_shift
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:liric_bin>
                -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/intrinsic_funnel_shift.ll
                -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/liric_cli_exe_aarch64_qemu_funnel_shift
                -DTARGET=aarch64
                -DQEMU=${QEMU_AARCH64_EXE}
                -DEXPECT_RC=0
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_qemu_run.cmake
        )
    endif()

    add_test(
        NAME liric_cli_exe_riscv64im_rejects_fp
        COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:liric_bin>
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/ll/riscv_fp_ret_9.ll
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}
            -DTARGET=riscv64im
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_cli_riscv_emit_fail.cmake
    )
endif()

find_program(LIRIC_BLOB_CLANG NAMES clang)
if(LIRIC_BLOB_CLANG)
    add_test(
        NAME intrinsic_blobs_current
        COMMAND ${CMAKE_COMMAND}
            -DGEN=$<TARGET_FILE:liric_stub_blobs>
            -DCLANG=${LIRIC_BLOB_CLANG}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}/intrinsic_blobs_current
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_intrinsic_blobs_current.cmake
    )
endif()

add_test(
    NAME llvm_backend_compat_policy
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DWORKDIR=${LIRIC_CTEST_WORK_ROOT}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_llvm_backend_compat_policy.cmake
)


if(CMAKE_NM AND NOT WITH_REAL_LLVM_BACKEND)
    add_test(
        NAME liric_static_archive_no_llvm_undef
        COMMAND ${CMAKE_COMMAND}
            -DNM_EXE=${CMAKE_NM}
            -DARCHIVE=$<TARGET_FILE:liric>
            -DHAVE_LLVM_BITCODE=OFF
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_liric_static_archive_symbols.cmake
    )
    add_test(
        NAME llvm_target_init_stubs_defined
        COMMAND ${CMAKE_COMMAND}
            -DNM_EXE=${CMAKE_NM}
            -DARCHIVE=$<TARGET_FILE:liric>
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_llvm_target_init_stubs.cmake
    )
endif()

include(GNUInstallDirs)
install(TARGETS liric ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES
    include/liric/liric.h
    include/liric/liric_ir_shared.h
    include/liric/liric_session.h
    include/liric/liric_types.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/liric
)
install(TARGETS liric_bin RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(WITH_LLVM_COMPAT)
    enable_language(CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    add_executable(test_llvm_compat tests/test_llvm_compat.cpp)
    target_include_directories(test_llvm_compat PRIVATE include/liric src)
    if(WITH_REAL_LLVM_BACKEND)
        target_link_libraries(test_llvm_compat PRIVATE liric_nollvm ${LIRIC_PLATFORM_LIBS} stdc++)
    else()
        target_link_libraries(test_llvm_compat PRIVATE liric ${LIRIC_PLATFORM_LIBS} stdc++)
    endif()
    target_compile_options(test_llvm_compat PRIVATE
        -Wall -Wextra -Wpedantic -Wno-unused-parameter
        -Wno-error=attributes
    )
    add_test(NAME llvm_compat_tests COMMAND test_llvm_compat)

    if(WITH_REAL_LLVM_BACKEND)
        add_executable(test_llvm_backend_roundtrip tests/test_llvm_backend_roundtrip.cpp)
        target_include_directories(test_llvm_backend_roundtrip PRIVATE include/liric src)
        target_link_libraries(test_llvm_backend_roundtrip PRIVATE liric ${LIRIC_PLATFORM_LIBS} stdc++)
        target_compile_definitions(test_llvm_backend_roundtrip PRIVATE
            LIRIC_BACKEND_LLVM_VERSION_MAJOR=${LIRIC_BACKEND_LLVM_VERSION_MAJOR}
        )
        target_compile_options(test_llvm_backend_roundtrip PRIVATE
            -Wall -Wextra -Wpedantic
            -Wno-error=attributes
        )
        add_test(NAME llvm_backend_roundtrip_tests COMMAND test_llvm_backend_roundtrip)
    endif()
endif()

# Strict test sandbox policy:
# - every test runs in an isolated work directory under ${LIRIC_CTEST_WORK_ROOT}
# - source tree is purged before test run and verified clean after test run
get_property(LIRIC_ALL_TESTS DIRECTORY PROPERTY TESTS)
foreach(LIRIC_TEST_NAME IN LISTS LIRIC_ALL_TESTS)
    string(MAKE_C_IDENTIFIER "${LIRIC_TEST_NAME}" LIRIC_TEST_DIR_ID)
    set(LIRIC_TEST_WORK_DIR "${LIRIC_CTEST_WORK_ROOT}/${LIRIC_TEST_DIR_ID}")
    file(MAKE_DIRECTORY "${LIRIC_TEST_WORK_DIR}")
    set_tests_properties("${LIRIC_TEST_NAME}" PROPERTIES
        WORKING_DIRECTORY "${LIRIC_TEST_WORK_DIR}"
    )
    set_property(TEST "${LIRIC_TEST_NAME}" APPEND PROPERTY
        FIXTURES_REQUIRED liric_source_tree_sandbox
    )
endforeach()

add_test(
    NAME source_tree_generated_artifacts_purge_before
    COMMAND ${CMAKE_COMMAND}
        -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
        -DMODE=purge
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_source_tree_generated_artifacts.cmake
)
set_tests_properties(source_tree_generated_artifacts_purge_before PROPERTIES
    FIXTURES_SETUP liric_source_tree_sandbox
    WORKING_DIRECTORY "${LIRIC_CTEST_WORK_ROOT}/source_tree_generated_artifacts_purge_before"
)
file(MAKE_DIRECTORY "${LIRIC_CTEST_WORK_ROOT}/source_tree_generated_artifacts_purge_before")

add_test(
    NAME source_tree_generated_artifacts_guard
    COMMAND ${CMAKE_COMMAND}
        -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
        -DMODE=verify
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_source_tree_generated_artifacts.cmake
)
set_tests_properties(source_tree_generated_artifacts_guard PROPERTIES
    FIXTURES_CLEANUP liric_source_tree_sandbox
    WORKING_DIRECTORY "${LIRIC_CTEST_WORK_ROOT}/source_tree_generated_artifacts_guard"
)
file(MAKE_DIRECTORY "${LIRIC_CTEST_WORK_ROOT}/source_tree_generated_artifacts_guard")
