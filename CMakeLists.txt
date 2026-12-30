cmake_minimum_required(VERSION 3.16)
project(lk C)

set(CMAKE_C_STANDARD 11)

if(APPLE AND NOT CMAKE_OSX_SYSROOT)
    execute_process(
        COMMAND xcrun --show-sdk-path
        OUTPUT_VARIABLE CMAKE_OSX_SYSROOT
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
endif()
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(LK_INSTALL_PATH "/usr/local" CACHE PATH "Install prefix for lk")
option(LK_ASAN "Enable AddressSanitizer" OFF)

add_compile_options(
    -Wall -Wextra -pedantic
    "$<$<CONFIG:Debug>:-O0;-g>"
    "$<$<CONFIG:Release>:-O2>"
)

# Strict C11 hides POSIX functions (popen, usleep) in glibc unless asked for
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_definitions(_DEFAULT_SOURCE)
endif()

if(LK_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)

    # Recycled blocks never reach free(), which would hide use-after-free from the sanitizer
    add_compile_definitions(MEM_MAX_RECYCLED=1)

    # Lets tests/gc/run.sh collect at bad moments
    add_compile_definitions(LK_GC_STRESS)
endif()

# Core library (object library avoids double-compiling for future shared lib use)
file(GLOB RT_SOURCES CONFIGURE_DEPENDS "src/rt/*.c")
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS "src/*.c")
list(REMOVE_ITEM CORE_SOURCES "${CMAKE_SOURCE_DIR}/src/main.c")

add_library(lkcore OBJECT ${CORE_SOURCES} ${RT_SOURCES})
target_include_directories(lkcore PUBLIC
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/rt
)

# Main executable
add_executable(lk src/main.c $<TARGET_OBJECTS:lkcore>)
target_include_directories(lk PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/rt
)
target_compile_definitions(lk PRIVATE LK_INSTALL_PATH="${LK_INSTALL_PATH}")

# The language is called Madi now, and lk is its old name. Both run the same program
add_custom_command(TARGET lk POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink lk $<TARGET_FILE_DIR:lk>/madi
    BYPRODUCTS ${CMAKE_BINARY_DIR}/madi
)

# Extensions use functions from the executable that loads them
set_target_properties(lk PROPERTIES ENABLE_EXPORTS ON)

if(CMAKE_SYSTEM_NAME MATCHES "Darwin|Linux")
    target_link_libraries(lk dl)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(lk m)
endif()

# Web requests (src/ext/web.c), which is only loaded by programs that make them
find_package(CURL)
if(CURL_FOUND)
    add_library(lk-web MODULE src/ext/web.c)
    target_include_directories(lk-web PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/rt
    )
    target_link_libraries(lk-web PRIVATE lk CURL::libcurl)
    set_target_properties(lk-web PROPERTIES SUFFIX ".so")
    install(TARGETS lk-web DESTINATION lib/lk)
else()
    message(STATUS "Building without web requests, which need the development files of libcurl")
endif()

# Build .lk stdlib libraries (equivalent to `make lib`)
add_custom_target(stdlib
    COMMAND lk -l ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/buildlibs.lk
    DEPENDS lk
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Building lk stdlib libraries"
)

# Install
install(TARGETS lk DESTINATION bin)
install(FILES ${CMAKE_BINARY_DIR}/madi DESTINATION bin)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/stdlib/ DESTINATION lib/lk)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/include/ DESTINATION include/lk)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/docs DESTINATION lib/lk)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/skills DESTINATION lib/lk)
install(FILES LICENSE THIRD-PARTY-NOTICES.md DESTINATION share/doc/lk)

# Tests
enable_testing()

# C unit tests (tests/unit/**/*.c) — one executable per file, linked against lkcore
file(GLOB_RECURSE UNIT_TESTS CONFIGURE_DEPENDS "tests/unit/*.c")
foreach(test_src ${UNIT_TESTS})
    get_filename_component(test_name ${test_src} NAME_WE)
    file(RELATIVE_PATH test_rel ${CMAKE_SOURCE_DIR}/tests/unit ${test_src})
    string(REGEX REPLACE "\\.c$" "" test_id ${test_rel})
    add_executable(${test_name} ${test_src} $<TARGET_OBJECTS:lkcore>)
    target_include_directories(${test_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/tests/unit
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/rt
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(${test_name} m dl)
    endif()
    add_test(NAME unit/${test_id} COMMAND ${test_name})
endforeach()

# Language tests (tests/lang/*.lk) — run via the interpreter
file(GLOB_RECURSE LK_TESTS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tests/lang/*.lk")
foreach(test_file ${LK_TESTS})
    get_filename_component(test_name ${test_file} NAME_WE)
    get_filename_component(test_dir ${test_file} DIRECTORY)
    add_test(
        NAME lang/${test_name}
        COMMAND sh ${CMAKE_SOURCE_DIR}/tests/lang/run.sh $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib ${test_file}
        WORKING_DIRECTORY ${test_dir}
    )

    # So that one that never ends fails. The slowest take over a minute with the asan preset, and longer next to others
    set_tests_properties(lang/${test_name} PROPERTIES TIMEOUT 300)

    # Usually only what runs more than once becomes compact steps, see src/exec.h. Here everything does, while the debug
    # preset tests going from one to the other
    if(LK_ASAN)
        set_tests_properties(lang/${test_name} PROPERTIES ENVIRONMENT LK_RUNS=0)
    endif()
endforeach()

# Random programs, compared with a model of Link in Python
find_package(Python3 COMPONENTS Interpreter)

if(Python3_FOUND)
    add_test(
        NAME model
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/model/model.py $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib
    )

    # The examples in the documentation and in the skill for AI models
    file(GLOB PAGES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/docs/*.md" "${CMAKE_SOURCE_DIR}/skills/*/SKILL.md")
    add_test(
        NAME docs
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/docs/run.py $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib ${PAGES}
    )

    # Like the model, for recordings, replays and pasts
    add_test(
        NAME replay
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/replay/replay.py $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib 1 60
    )

    # What lk try finds in random programs has to replay the same
    add_test(
        NAME tries
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/replay/tries.py $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib 1 10
    )

    if(LK_ASAN)
        set_tests_properties(model replay tries PROPERTIES ENVIRONMENT LK_RUNS=0)
    endif()
endif()

# Commands (lk record and lk replay)
add_test(
    NAME commands
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/commands/run.sh $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib
)

if(CURL_FOUND)
    add_test(
        NAME web
        COMMAND sh ${CMAKE_SOURCE_DIR}/tests/web/run.sh $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib
    )
endif()

# These wait for a moment here and there, which goes wrong on a busy computer
set_tests_properties(commands PROPERTIES RUN_SERIAL TRUE)

if(CURL_FOUND)
    set_tests_properties(web PROPERTIES RUN_SERIAL TRUE)
endif()

# Playground (the Link side of it)
add_test(
    NAME playground
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/playground/run.sh $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/playground
)

# Takes half of the time by itself, so it starts first when tests run next to each other
set_tests_properties(playground PROPERTIES COST 1000)

# Examples (extra/*.lk and examples/*.lk)
add_test(
    NAME examples
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/examples/run.sh $<TARGET_FILE:lk> ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/extra ${CMAKE_SOURCE_DIR}/examples
)
