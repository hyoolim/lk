cmake_minimum_required(VERSION 3.16)
project(madi C)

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

set(MADI_INSTALL_PATH "/usr/local" CACHE PATH "Install prefix for madi")
option(MADI_ASAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(MADI_GCOV "Keep which lines of the C code run, see make coverage-c" OFF)

add_compile_options(
    -Wall -Wextra -pedantic
    "$<$<CONFIG:Debug>:-O0;-g>"
    "$<$<CONFIG:Release>:-O2>"
)

# Strict C11 hides POSIX functions (popen, usleep) in glibc unless asked for
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_definitions(_DEFAULT_SOURCE)
endif()

if(MADI_ASAN)
    # Without the last one, undefined behavior is only printed and no test fails
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)

    # Methods are declared with the type of their object, such as madi_str_t *, and called with madi_obj_t *. Only
    # clang knows about this one
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
        add_compile_options(-fno-sanitize=function)
    endif()

    # Recycled blocks never reach free(), which would hide use-after-free from the sanitizer
    add_compile_definitions(MEM_MAX_RECYCLED=1)

    # Lets tests/gc/run.sh collect at bad moments
    add_compile_definitions(MADI_GC_STRESS)
endif()

# Some tests run many programs at the same time, and all of them count
if(MADI_GCOV)
    add_compile_options(--coverage -fprofile-update=atomic)
    add_link_options(--coverage)
endif()

# Core library (object library avoids double-compiling for future shared lib use)
file(GLOB RT_SOURCES CONFIGURE_DEPENDS "src/rt/*.c")
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS "src/*.c")
list(REMOVE_ITEM CORE_SOURCES "${CMAKE_SOURCE_DIR}/src/main.c")

add_library(madicore OBJECT ${CORE_SOURCES} ${RT_SOURCES})
target_include_directories(madicore PUBLIC
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/rt
)

# Which version this is, for recordings. Looks every time, but only builds something again if it changed
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/version)
add_custom_target(madi-version
    COMMAND ${CMAKE_SOURCE_DIR}/version.sh ${CMAKE_BINARY_DIR}/version/madi_version.h
    BYPRODUCTS ${CMAKE_BINARY_DIR}/version/madi_version.h
    COMMENT "Looking up the version"
)
add_dependencies(madicore madi-version)
set_source_files_properties(src/machine.c PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR}/version)

# Main executable
add_executable(madi src/main.c $<TARGET_OBJECTS:madicore>)
target_include_directories(madi PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/rt
)
target_compile_definitions(madi PRIVATE MADI_INSTALL_PATH="${MADI_INSTALL_PATH}")

# Extensions use functions from the executable that loads them
set_target_properties(madi PROPERTIES ENABLE_EXPORTS ON)

if(CMAKE_SYSTEM_NAME MATCHES "Darwin|Linux")
    target_link_libraries(madi dl)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(madi m)
endif()

# For isolate, which runs a file on another core
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(madi Threads::Threads)

# Web requests (src/ext/web.c), and connections to databases and others (src/ext/connection.c). Each is only loaded by
# programs that make them. They look for libcurl when they need it
foreach(extension web connection)
    add_library(madi-${extension} MODULE src/ext/${extension}.c src/ext/curl.c)
    target_include_directories(madi-${extension} PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/rt
    )
    target_link_libraries(madi-${extension} PRIVATE madi ${CMAKE_DL_LIBS})
    set_target_properties(madi-${extension} PROPERTIES SUFFIX ".so")
    install(TARGETS madi-${extension} DESTINATION lib/madi)
endforeach()

# Signatures with RSA and ES256 (src/ext/sign.c), which are made by what the computer has for that
add_library(madi-sign MODULE src/ext/sign.c)
target_include_directories(madi-sign PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/rt
)
target_link_libraries(madi-sign PRIVATE madi ${CMAKE_DL_LIBS})

if(APPLE)
    target_link_libraries(madi-sign PRIVATE "-framework CoreFoundation" "-framework Security")
endif()

set_target_properties(madi-sign PROPERTIES SUFFIX ".so")
install(TARGETS madi-sign DESTINATION lib/madi)

# Databases (src/ext/database.c), which are only loaded by programs that have one. SQLite is in there too
add_library(madi-sqlite OBJECT src/ext/sqlite/sqlite3.c)
set_target_properties(madi-sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
target_compile_definitions(madi-sqlite PRIVATE
    SQLITE_DQS=0 # "tea" is only a name and never a text, so a misspelled one is an error
    SQLITE_THREADSAFE=2 # Each isolate can have databases of its own
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_MATH_FUNCTIONS
)

# It has tests of its own, and is slow enough. Without -O it would also be the slowest part of the debug preset
target_compile_options(madi-sqlite PRIVATE -w -O2 $<$<BOOL:${MADI_ASAN}>:-fno-sanitize=all>)

add_library(madi-database MODULE src/ext/database.c $<TARGET_OBJECTS:madi-sqlite>)
target_include_directories(madi-database PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/rt
    ${CMAKE_SOURCE_DIR}/src/ext/sqlite
)
target_link_libraries(madi-database PRIVATE madi)
set_target_properties(madi-database PROPERTIES SUFFIX ".so")
install(TARGETS madi-database DESTINATION lib/madi)

# The window that shows apps with screens on a Mac (ui/mac), which is a program of its own. Madi doesn't need it for
# anything else, so it's left out if there's no Swift, or one that's too old
if(APPLE AND NOT MADI_ASAN AND NOT MADI_GCOV)
    execute_process(COMMAND xcrun --find swiftc OUTPUT_VARIABLE SWIFTC OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(
        COMMAND xcrun --show-sdk-version OUTPUT_VARIABLE MAC_SDK OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    )

    if(SWIFTC AND MAC_SDK VERSION_GREATER_EQUAL 15)
        file(GLOB WINDOW_SOURCES CONFIGURE_DEPENDS "ui/apple/*.swift" "ui/mac/*.swift")
        set(WINDOW_ARCH ${CMAKE_OSX_ARCHITECTURES})

        if(NOT WINDOW_ARCH)
            set(WINDOW_ARCH ${CMAKE_HOST_SYSTEM_PROCESSOR})
        endif()

        add_custom_command(
            OUTPUT madi-window
            COMMAND xcrun swiftc -parse-as-library -swift-version 5 "$<IF:$<CONFIG:Debug>,-Onone,-O>"
                -target ${WINDOW_ARCH}-apple-macosx15.0 -module-name MadiWindow ${WINDOW_SOURCES}
                -Xlinker -sectcreate -Xlinker __TEXT -Xlinker __info_plist -Xlinker ${CMAKE_SOURCE_DIR}/ui/mac/Info.plist
                -o madi-window
            DEPENDS ${WINDOW_SOURCES} ui/mac/Info.plist
            COMMENT "Building the window for apps"
            VERBATIM
        )
        add_custom_target(window ALL DEPENDS madi-window)
        install(PROGRAMS ${CMAKE_BINARY_DIR}/madi-window DESTINATION lib/madi)
    else()
        message(STATUS "Building without a window for apps, which needs Swift and the SDK of macOS 15 or later")
    endif()
endif()

# Build .madi stdlib libraries (equivalent to `make lib`)
add_custom_target(stdlib
    COMMAND madi -l ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/buildlibs.madi
    DEPENDS madi
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Building madi stdlib libraries"
)

# Install
install(TARGETS madi DESTINATION bin)

# A file that has another name now would still be loaded if the old one stayed
install(CODE [[
    file(GLOB old "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/madi/*.madi")

    if(old)
        file(REMOVE ${old})
    endif()
]])

install(DIRECTORY ${CMAKE_SOURCE_DIR}/stdlib/ DESTINATION lib/madi)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/include/ DESTINATION include/madi)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/docs DESTINATION lib/madi)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/skills DESTINATION lib/madi)

# What madi run needs for apps with screens
install(FILES ui/window.madi DESTINATION lib/madi/ui)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/ui/languages DESTINATION lib/madi/ui)
install(
    FILES playground/live.madi playground/draw.madi playground/earlier.madi playground/sample.madi playground/calendar.madi
    DESTINATION lib/madi/playground
)
install(FILES logo/app-icon.svg DESTINATION lib/madi/logo)
install(FILES LICENSE THIRD-PARTY-NOTICES.md DESTINATION share/doc/madi)

# Tests
enable_testing()

# C unit tests (tests/unit/**/*.c) — one executable per file, linked against madicore
file(GLOB_RECURSE UNIT_TESTS CONFIGURE_DEPENDS "tests/unit/*.c")
foreach(test_src ${UNIT_TESTS})
    get_filename_component(test_name ${test_src} NAME_WE)
    file(RELATIVE_PATH test_rel ${CMAKE_SOURCE_DIR}/tests/unit ${test_src})
    string(REGEX REPLACE "\\.c$" "" test_id ${test_rel})
    add_executable(${test_name} ${test_src} $<TARGET_OBJECTS:madicore>)
    target_include_directories(${test_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/tests/unit
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/rt
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(${test_name} m dl)
    endif()
    target_link_libraries(${test_name} Threads::Threads)
    add_test(NAME unit/${test_id} COMMAND ${test_name})
endforeach()

# Language tests (tests/lang/*.madi) — run via the interpreter
file(GLOB_RECURSE MADI_TESTS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tests/lang/*.madi")
foreach(test_file ${MADI_TESTS})
    get_filename_component(test_name ${test_file} NAME_WE)
    get_filename_component(test_dir ${test_file} DIRECTORY)
    add_test(
        NAME lang/${test_name}
        COMMAND sh ${CMAKE_SOURCE_DIR}/tests/lang/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib ${test_file}
        WORKING_DIRECTORY ${test_dir}
    )

    # So that one that never ends fails. The slowest take over a minute with the asan preset, and longer next to others
    set_tests_properties(lang/${test_name} PROPERTIES TIMEOUT 600)

    # Usually only what runs more than once becomes compact steps, see src/exec.h. Here everything does, while the debug
    # preset tests going from one to the other
    if(MADI_ASAN)
        set_tests_properties(lang/${test_name} PROPERTIES ENVIRONMENT MADI_RUNS=0)
    endif()
endforeach()

# The examples in the documentation and in the skill for AI models
file(GLOB PAGES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/docs/*.md" "${CMAKE_SOURCE_DIR}/skills/*/SKILL.md")

foreach(page ${PAGES})
    get_filename_component(page_name ${page} NAME_WE)
    add_test(
        NAME docs/${page_name}
        COMMAND madi -l ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/tests/docs/run.madi $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib ${page}
    )
endforeach()

# The website with the documentation. Its examples are in the tests above
add_test(
    NAME website
    COMMAND madi -l ${CMAKE_SOURCE_DIR}/stdlib test ${CMAKE_SOURCE_DIR}/website
)

# Random programs, compared with a model of Madi in Python
find_package(Python3 COMPONENTS Interpreter)

if(Python3_FOUND)
    add_test(
        NAME model
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/model/model.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
    )

    add_test(
        NAME pack
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/pack/pack.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
    )

    # The same programs with compact steps, without them, and changing halfway
    add_test(
        NAME steps
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/steps/steps.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
    )

    # What an editor asks madi server, and what it should answer
    add_test(
        NAME server
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/server/server.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
    )

    # Like the model, for recordings, replays and pasts
    add_test(
        NAME replay
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/replay/replay.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib 1 60
    )

    # What madi try finds in random programs has to replay the same
    add_test(
        NAME tries
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/replay/tries.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib 1 10
    )

    # Numbers have to be the same on every machine, or a recording from another one replays differently
    add_test(
        NAME machines
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/machines/compare.py $<TARGET_FILE:madi> -l ${CMAKE_SOURCE_DIR}/stdlib
    )

    # What madi shorten leaves of random recordings has to go wrong in the same way
    add_test(
        NAME shorten
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/replay/shorten.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib 1 20
    )

    if(MADI_ASAN)
        set_tests_properties(model replay tries shorten PROPERTIES ENVIRONMENT MADI_RUNS=0)
    endif()
endif()

# Commands (madi record and madi replay)
add_test(
    NAME commands
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/commands/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)

add_test(
    NAME web
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/web/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)
add_test(
    NAME api
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/api/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)
add_test(
    NAME web-ai
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/web/ai.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)
add_test(
    NAME telemetry
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/telemetry/telemetry.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)
add_test(
    NAME connection
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/connection/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)
add_test(
    NAME replay-services
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/replay/services.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)
add_test(
    NAME pages
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/pages/pages.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib
)

# These wait for a moment here and there, which goes wrong on a busy computer
set_tests_properties(commands web api telemetry connection replay-services pages PROPERTIES RUN_SERIAL TRUE)

# Random programs with a database. They take real time too, but it doesn't matter how much
add_test(
    NAME database
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/database/database.py $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib 1 12
)

# Playground (the Madi side of it)
add_test(
    NAME playground
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/playground/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/playground
)

# Takes half of the time by itself, so it starts first when tests run next to each other
set_tests_properties(playground PROPERTIES COST 1000)

# These take minutes on a slow computer, so they come next
set_tests_properties(website docs/websites docs/library docs/SKILL replay steps tries shorten lang/try PROPERTIES COST 500)

# Apps for the web and iOS (the Madi side of them)
add_test(
    NAME ui
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/ui/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}
)

# Examples (extra/*.madi and examples/*.madi)
add_test(
    NAME examples
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/examples/run.sh $<TARGET_FILE:madi> ${CMAKE_SOURCE_DIR}/stdlib ${CMAKE_SOURCE_DIR}/extra ${CMAKE_SOURCE_DIR}/examples
)
