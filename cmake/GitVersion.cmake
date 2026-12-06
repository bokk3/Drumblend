# Derives the product version from the most recent git tag of the form vMAJOR.MINOR.PATCH (SPEC BLD-01).
# out_version: MAJOR.MINOR.PATCH (for CMake/plug-in metadata)
# out_full:    human-readable version incl. commit distance/hash/dirty flag (for About box and state)
function(drumblend_get_version out_version out_full)
    set(version "0.1.0")
    set(full "0.1.0-dev")

    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --tags --match "v[0-9]*" --dirty --always
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE describe
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
            RESULT_VARIABLE result)

        if(result EQUAL 0 AND describe)
            if(describe MATCHES "^v([0-9]+\\.[0-9]+\\.[0-9]+)")
                set(version "${CMAKE_MATCH_1}")
                string(REGEX REPLACE "^v" "" full "${describe}")
            else()
                set(full "${version}-dev+${describe}")
            endif()
        endif()
    endif()

    set(${out_version} "${version}" PARENT_SCOPE)
    set(${out_full} "${full}" PARENT_SCOPE)
endfunction()
