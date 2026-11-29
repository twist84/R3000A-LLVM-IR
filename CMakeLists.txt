cmake_minimum_required(VERSION 3.25)

project(R3000A_LLVM_IR
    VERSION 0.1.0
    DESCRIPTION "Experimental PlayStation R3000A static recompilation"
    LANGUAGES CXX)

set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# The parent checkout supplies the shared lifter. Standalone builds use the
# same pinned shared revision without fetching the parent's submodules.
if(NOT TARGET mips_ir_lifter)
    include(FetchContent)
    FetchContent_Declare(mips_shared
        GIT_REPOSITORY https://github.com/twist84/MIPS-To-LLVM-IR-To-C.git
        GIT_TAG f25fa3ebed9bab5d598904f892e1c5a4f478df60
        GIT_SUBMODULES ""
        SOURCE_SUBDIR common)
    FetchContent_MakeAvailable(mips_shared)
endif()

add_library(r3000a_ir_lifter
    src/r3000a/cpu.cpp
    src/r3000a/memory_map.cpp
    src/r3000a/ir_lifter.cpp
    src/r3000a/cpu_ir_generator.cpp)

target_include_directories(r3000a_ir_lifter
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_link_libraries(r3000a_ir_lifter PUBLIC mips_ir_lifter)

if(MSVC)
    target_compile_options(r3000a_ir_lifter PRIVATE /W4 /permissive-)
else()
    target_compile_options(r3000a_ir_lifter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(r3000a-lift
    src/tools/r3000a_lift_main.cpp)

target_link_libraries(r3000a-lift PRIVATE r3000a_ir_lifter)

add_executable(r3000a-ps1-lift
    src/tools/r3000a_ps1_lift_main.cpp)

target_link_libraries(r3000a-ps1-lift PRIVATE r3000a_ir_lifter)
