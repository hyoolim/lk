cmake_minimum_required(VERSION 3.22)
project(madi C)

get_filename_component(ROOT ${CMAKE_SOURCE_DIR}/../../../../../.. ABSOLUTE)
file(GLOB SOURCES CONFIGURE_DEPENDS ${ROOT}/src/*.c ${ROOT}/src/rt/*.c)
list(REMOVE_ITEM SOURCES ${ROOT}/src/main.c)
add_library(madi SHARED ${SOURCES} ${ROOT}/ui/host.c host_java.c)
target_include_directories(madi PRIVATE ${ROOT}/include ${ROOT}/src ${ROOT}/src/rt ${ROOT}/ui ${CMAKE_BINARY_DIR}/version)

# Numbers have to come out the same as on other machines, or a recording doesn't
target_compile_options(madi PRIVATE -std=gnu11 -O2 -ffp-contract=off)
target_compile_definitions(madi PRIVATE MADI_INSTALL_PATH="")
target_link_libraries(madi m dl)

file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/version)
add_custom_target(madi-version
    COMMAND ${ROOT}/version.sh ${CMAKE_BINARY_DIR}/version/madi_version.h
    BYPRODUCTS ${CMAKE_BINARY_DIR}/version/madi_version.h
)
add_dependencies(madi madi-version)
