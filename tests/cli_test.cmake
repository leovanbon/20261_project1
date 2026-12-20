string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef id)
set(work "${CMAKE_CURRENT_BINARY_DIR}/cli-test-${id}")
file(MAKE_DIRECTORY "${work}/selected" "${work}/all")
string(REPEAT "AB" 2048 letters)
file(WRITE "${work}/repeated text.txt" "${letters}")
file(WRITE "${work}/small.txt" "ABABABAB")
set(archive "${work}/files.marc")

function(run expected)
    execute_process(
        COMMAND "${MARC}" ${ARGN}
        RESULT_VARIABLE status
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
    )
    if(NOT status STREQUAL expected)
        message(FATAL_ERROR "marc ${ARGN} returned ${status}, expected ${expected}\n${output}${error}")
    endif()
    set(output "${output}" PARENT_SCOPE)
endfunction()

run(0 --help)
run(2 inspect --text)
run(0 create "${archive}" "${work}/repeated text.txt" "${work}/small.txt")
run(0 list "${archive}")
if(NOT output MATCHES "repeated text.txt.*DEFLATE-style"
   OR NOT output MATCHES "small.txt.*Store")
    message(FATAL_ERROR "Archive listing did not show both effective methods\n${output}")
endif()

run(1 extract "${archive}" "${work}/selected" "repeated text.txt" missing)
if(EXISTS "${work}/selected/repeated text.txt")
    message(FATAL_ERROR "Extract wrote a file before checking all requested names")
endif()

run(0 extract "${archive}" "${work}/selected" "repeated text.txt")
if(NOT EXISTS "${work}/selected/repeated text.txt" OR EXISTS "${work}/selected/small.txt")
    message(FATAL_ERROR "Selected extraction did not write exactly the requested file")
endif()
run(1 extract "${archive}" "${work}/selected" "repeated text.txt")
run(0 extract "${archive}" "${work}/all")
foreach(name IN ITEMS "repeated text.txt" "small.txt")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${work}/${name}" "${work}/all/${name}"
                    COMMAND_ERROR_IS_FATAL ANY)
endforeach()

run(0 inspect --text ABABABAB)
set(text_trace "${output}")
run(0 inspect "${work}/small.txt")
if(NOT output STREQUAL text_trace
   OR NOT output MATCHES "match distance=2 length=6"
   OR NOT output MATCHES "04 41 42 02 00 03"
   OR NOT output MATCHES "11100011 01100110")
    message(FATAL_ERROR "Unexpected compression trace\n${output}")
endif()

file(REMOVE_RECURSE "${work}")
