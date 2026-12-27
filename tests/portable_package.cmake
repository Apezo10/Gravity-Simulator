# Install only the distributable component, then move it to a path containing
# spaces. Use an unrelated cwd and remove the compiler from PATH on Windows.
set(stage "${BUILD_DIRECTORY}/portable-package-stage")
set(relocated "${BUILD_DIRECTORY}/relocated package")
file(REMOVE_RECURSE "${stage}" "${relocated}")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIRECTORY}"
    --config "${CONFIGURATION}" --component Runtime --prefix "${stage}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Install failed: ${output}\n${error}")
endif()
file(RENAME "${stage}" "${relocated}")
if(WIN32)
    set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
endif()
execute_process(COMMAND "${relocated}/${EXECUTABLE_NAME}" --check-assets
    WORKING_DIRECTORY "${BUILD_DIRECTORY}" TIMEOUT 15
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Relocated app failed (${result}): ${output}\n${error}")
endif()
# A missing package asset must fail, rather than fall back to the source font.
execute_process(COMMAND "${relocated}/${EXECUTABLE_NAME}" --save-directory
    WORKING_DIRECTORY "${BUILD_DIRECTORY}" RESULT_VARIABLE result OUTPUT_VARIABLE normalRoot)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Could not query the default save directory")
endif()
execute_process(COMMAND "${relocated}/${EXECUTABLE_NAME}" --save-directory
    WORKING_DIRECTORY "${relocated}" RESULT_VARIABLE result OUTPUT_VARIABLE otherRoot)
if(NOT result STREQUAL "0" OR NOT normalRoot STREQUAL otherRoot)
    message(FATAL_ERROR "Default save directory depends on working directory")
endif()
foreach(mode IN ITEMS flag marker)
    set(arguments --portable --save-directory)
    if(mode STREQUAL "marker")
        file(WRITE "${relocated}/portable.txt" "")
        set(arguments --save-directory)
    endif()
    execute_process(COMMAND "${relocated}/${EXECUTABLE_NAME}" ${arguments}
        WORKING_DIRECTORY "${BUILD_DIRECTORY}" RESULT_VARIABLE result OUTPUT_VARIABLE portableRoot)
    string(STRIP "${portableRoot}" portableRoot)
    string(REPLACE "\\" "/" portableRoot "${portableRoot}")
    if(NOT result STREQUAL "0" OR NOT portableRoot STREQUAL "${relocated}/saves")
        message(FATAL_ERROR "Portable ${mode} did not resolve saves beside the executable: ${portableRoot}")
    endif()
endforeach()
file(REMOVE "${relocated}/portable.txt")
file(RENAME "${relocated}/assets/tuffy.ttf" "${relocated}/assets/tuffy.hidden")
execute_process(COMMAND "${relocated}/${EXECUTABLE_NAME}" --check-assets
    WORKING_DIRECTORY "${BUILD_DIRECTORY}" TIMEOUT 15
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
file(RENAME "${relocated}/assets/tuffy.hidden" "${relocated}/assets/tuffy.ttf")
if(NOT result STREQUAL "1" OR NOT error MATCHES "Could not load the font")
    message(FATAL_ERROR "Missing asset did not produce the expected failure (${result}): ${output}\n${error}")
endif()
