cmake_minimum_required(VERSION 3.25)
project(dusk_seed CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(RANDO_SRC "" CACHE PATH "Dusklight Randomizer v1.0.5 checkout")
set(DUSKLIGHT_DIR "" CACHE PATH "Dusklight v2.0.2 checkout")
find_package(Git REQUIRED)
# Match the game build's python3 on PATH (the ARM exporter needs PyYAML).
find_program(DUSK_SHADER_PYTHON python3 REQUIRED)
include(FetchContent)
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "armv6k")
    set(on_device ON)
    enable_language(C)
    set(DEVKITPRO "$ENV{DEVKITPRO}" CACHE PATH "devkitPro SDK root")
    if(NOT EXISTS "${DEVKITPRO}/libctru/include/3ds.h")
        message(FATAL_ERROR "Set DEVKITPRO to an SDK with libctru")
    endif()
    add_compile_options(-O2 -ffunction-sections -fdata-sections -mword-relocations)
    FetchContent_Declare(fmt URL https://codeload.github.com/fmtlib/fmt/tar.gz/refs/tags/12.2.0
        URL_HASH SHA256=8b852bb5aa6e7d8564f9e81394055395dd1d1936d38dfd3a17792a02bebd7af0)
    FetchContent_MakeAvailable(fmt)
else()
    find_package(fmt CONFIG REQUIRED)
endif()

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
execute_process(COMMAND "${DUSK_SHADER_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/prepare.py"
    "${tree}" "${DUSKLIGHT_DIR}" COMMAND_ERROR_IS_FATAL ANY)

# Override upstream's git fetches with the same release archives, hash checked.
if(on_device)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS arm.py)
    execute_process(COMMAND "${DUSK_SHADER_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/arm.py" "${tree}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
FetchContent_Declare(yaml-cpp URL https://codeload.github.com/jbeder/yaml-cpp/tar.gz/refs/tags/yaml-cpp-0.9.0
    URL_HASH SHA256=25cb043240f828a8c51beb830569634bc7ac603978e0f69d6b63558dadefd49a)
FetchContent_Declare(base64pp URL https://codeload.github.com/matheusgomes28/base64pp/tar.gz/refs/tags/v0.2.0-rc0
    URL_HASH SHA256=eeebb5c5fc306d1e62a019233b8b5db4217313cb4073dc095f1a92e35ba98a60)
FetchContent_Declare(battery-embed URL https://codeload.github.com/TwilitRealm/embed/tar.gz/refs/tags/twilit-v2
    URL_HASH SHA256=b8eb8514cc8a267d74ab3caa057489175f1b2595c8fc924e8b226b072e9d9af1)
add_subdirectory("${tree}" generator-build)
target_sources(dusk_seed PRIVATE "${tree}/src/stages.cpp" "${tree}/src/writer.cpp")
target_include_directories(dusk_seed PRIVATE "${tree}" "${DUSKLIGHT_DIR}/sdk/include"
    "${DUSKLIGHT_DIR}/extern/aurora/include" "${DUSKLIGHT_DIR}/extern/aurora/include/dolphin"
    "${DUSKLIGHT_DIR}/include")
target_compile_definitions(dusk_seed PRIVATE RANDOMIZER_ONLY TARGET_PC=1
    FULL_RANDOMIZER_VERSION="v1.0.5-HEAD-275ed87" RANDO_DATA_PATH="generator/data/" SOURCE_PATH_SIZE=0)
set_target_properties(dusk_seed PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
if(on_device)
    FetchContent_Declare(qrgen URL https://codeload.github.com/nayuki/QR-Code-generator/tar.gz/refs/tags/v1.8.0
        URL_HASH SHA256=2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60)
    FetchContent_Declare(quirc URL https://codeload.github.com/dlbeer/quirc/tar.gz/refs/tags/v1.2
        URL_HASH SHA256=73c12ea33d337ec38fb81218c7674f57dba7ec0570bddd5c7f7a977c0deb64c5)
    FetchContent_MakeAvailable(qrgen quirc)
    target_sources(dusk_seed PRIVATE sharing.cpp "${qrgen_SOURCE_DIR}/c/qrcodegen.c"
        "${quirc_SOURCE_DIR}/lib/quirc.c" "${quirc_SOURCE_DIR}/lib/identify.c"
        "${quirc_SOURCE_DIR}/lib/decode.c" "${quirc_SOURCE_DIR}/lib/version_db.c")
    target_include_directories(dusk_seed PRIVATE "${qrgen_SOURCE_DIR}/c" "${quirc_SOURCE_DIR}/lib")
    set(native "${CMAKE_CURRENT_SOURCE_DIR}/../../../../Source/platforms/3ds")
    target_sources(dusk_seed PRIVATE device.cpp settings.cpp pack.cpp logic.cpp)
    # The desktop SDK's endian.h doesn't recognise little-endian ARM32.
    target_include_directories(dusk_seed BEFORE PRIVATE "${native}/../../include"
        "${native}/runtime" "${DEVKITPRO}/libctru/include")
    target_link_libraries(dusk_seed PRIVATE ctru m)
    if(DUSK_RANDO_INTEGRATED)
        # Isolate the generator's standalone codec from the runtime's versions.
        target_compile_options(dusk_seed PRIVATE -Os)
        target_compile_definitions(dusk_seed PRIVATE getStageID=generatorStageID
            getStageObjCRC32=generatorStageObjCRC32 nameLookupOverride=generatorNameLookup
            allStages=generatorStages allStageMessageGroups=generatorStageMessageGroups)
        return()
    endif()
    target_sources(dusk_seed PRIVATE "${native}/native/game_source.cpp")
    target_link_directories(dusk_seed PRIVATE "${DEVKITPRO}/libctru/lib")
    target_link_options(dusk_seed PRIVATE -specs=3dsx.specs -Wl,--gc-sections)
    set_target_properties(dusk_seed PROPERTIES SUFFIX ".elf")
    find_program(SMDHTOOL smdhtool HINTS "${DEVKITPRO}/tools/bin" REQUIRED)
    find_program(THREEDSXTOOL 3dsxtool HINTS "${DEVKITPRO}/tools/bin" REQUIRED)
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/dusk_seed.3dsx"
        COMMAND "${SMDHTOOL}" --create "Dusklight Seeds" "Generate and choose a randomizer run"
            "3DS port" "${DEVKITPRO}/libctru/default_icon.png" "${CMAKE_CURRENT_BINARY_DIR}/dusk_seed.smdh"
        COMMAND "${THREEDSXTOOL}" "$<TARGET_FILE:dusk_seed>" "${CMAKE_CURRENT_BINARY_DIR}/dusk_seed.3dsx"
            "--smdh=${CMAKE_CURRENT_BINARY_DIR}/dusk_seed.smdh" DEPENDS dusk_seed VERBATIM)
    add_custom_target(seed_3dsx ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/dusk_seed.3dsx")
else()
    target_sources(dusk_seed PRIVATE main.cpp)
endif()
