cmake_minimum_required(VERSION 3.25)
project(dusk_seed CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(RANDO_SRC "" CACHE PATH "Dusklight Randomizer v1.0.5 checkout")
set(DUSKLIGHT_DIR "" CACHE PATH "Dusklight v2.0.2 checkout")
find_package(Git REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(fmt CONFIG REQUIRED)

function(check_revision dir revision)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse HEAD
        OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    if(NOT head STREQUAL revision)
        message(FATAL_ERROR "Expected ${dir} at ${revision}, got ${head}")
    endif()
endfunction()
check_revision("${RANDO_SRC}" 275ed8740969f9f418d187f3a333f558cd399874)
check_revision("${DUSKLIGHT_DIR}" b245c6bef8b4a370afb2453104a585dd41c97676)

# Work only on an export of the pinned tree. Never configure the mod in place:
# its top-level CMake generates files inside its source directory.
set(tree "${CMAKE_CURRENT_BINARY_DIR}/upstream")
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${RANDO_SRC}" archive HEAD CMakeLists.txt generator src
    OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/rando.tar" COMMAND_ERROR_IS_FATAL ANY)
file(ARCHIVE_EXTRACT INPUT "${CMAKE_CURRENT_BINARY_DIR}/rando.tar" DESTINATION "${tree}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS prepare.py)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/prepare.py"
    "${tree}" "${DUSKLIGHT_DIR}" COMMAND_ERROR_IS_FATAL ANY)

# Override upstream's git fetches with the same release archives, hash checked.
include(FetchContent)
FetchContent_Declare(yaml-cpp URL https://codeload.github.com/jbeder/yaml-cpp/tar.gz/refs/tags/yaml-cpp-0.9.0
    URL_HASH SHA256=25cb043240f828a8c51beb830569634bc7ac603978e0f69d6b63558dadefd49a)
FetchContent_Declare(base64pp URL https://codeload.github.com/matheusgomes28/base64pp/tar.gz/refs/tags/v0.2.0-rc0
    URL_HASH SHA256=eeebb5c5fc306d1e62a019233b8b5db4217313cb4073dc095f1a92e35ba98a60)
FetchContent_Declare(battery-embed URL https://codeload.github.com/TwilitRealm/embed/tar.gz/refs/tags/twilit-v2
    URL_HASH SHA256=b8eb8514cc8a267d74ab3caa057489175f1b2595c8fc924e8b226b072e9d9af1)
add_subdirectory("${tree}" generator-build)
target_sources(dusk_seed PRIVATE main.cpp "${tree}/src/stages.cpp" "${tree}/src/writer.cpp")
target_include_directories(dusk_seed PRIVATE "${tree}" "${DUSKLIGHT_DIR}/sdk/include"
    "${DUSKLIGHT_DIR}/extern/aurora/include" "${DUSKLIGHT_DIR}/extern/aurora/include/dolphin"
    "${DUSKLIGHT_DIR}/include")
target_compile_definitions(dusk_seed PRIVATE RANDOMIZER_ONLY TARGET_PC=1
    FULL_RANDOMIZER_VERSION="v1.0.5-HEAD-275ed87" RANDO_DATA_PATH="generator/data/" SOURCE_PATH_SIZE=0)
set_target_properties(dusk_seed PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
