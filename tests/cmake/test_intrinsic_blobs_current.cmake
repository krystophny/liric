# Regenerates the intrinsic blob headers from the stub assembly and fails when
# a committed header differs.
if(NOT DEFINED GEN OR NOT DEFINED CLANG OR NOT DEFINED SOURCE_DIR OR NOT DEFINED WORKDIR)
    message(FATAL_ERROR "GEN, CLANG, SOURCE_DIR, and WORKDIR are required")
endif()

file(MAKE_DIRECTORY "${WORKDIR}")

foreach(spec
        "x86_64|lr_x64blob_|X86_64|"
        "aarch64|lr_a64blob_|AARCH64|"
        "riscv64|lr_rvblob_|RISCV64|-march=rv64gc;-mabi=lp64d;-mno-relax")
    string(REPLACE "|" ";" parts "${spec}")
    list(GET parts 0 arch)
    list(GET parts 1 prefix)
    list(GET parts 2 upper)
    list(LENGTH parts nparts)
    set(flags "")
    if(nparts GREATER 3)
        list(SUBLIST parts 3 -1 flags)
    endif()
    set(src "src/platform/platform_intrinsic_stubs_${arch}_linux.S")
    set(hdr "src/platform/platform_intrinsic_blobs_${arch}.h")
    set(obj "${WORKDIR}/${arch}.o")
    execute_process(
        COMMAND "${CLANG}" "--target=${arch}-linux-gnu" ${flags} -c "${src}" -o "${obj}"
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE rc ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "assembling ${src} failed:\n${err}")
    endif()
    execute_process(
        COMMAND "${GEN}" "${obj}" "${prefix}"
                "LIRIC_PLATFORM_INTRINSIC_BLOBS_${upper}_H" "${src}"
        RESULT_VARIABLE rc OUTPUT_VARIABLE generated ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "liric_stub_blobs failed for ${src}:\n${err}")
    endif()
    file(READ "${SOURCE_DIR}/${hdr}" committed)
    if(NOT generated STREQUAL committed)
        file(WRITE "${WORKDIR}/platform_intrinsic_blobs_${arch}.h" "${generated}")
        message(FATAL_ERROR "${hdr} is stale; regenerated copy: "
                "${WORKDIR}/platform_intrinsic_blobs_${arch}.h")
    endif()
endforeach()
