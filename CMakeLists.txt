cmake_minimum_required(VERSION 3.25)

project(R3000A_LLVM_IR
    VERSION 0.1.0
    DESCRIPTION "Experimental PlayStation R3000A static recompilation"
    LANGUAGES CXX)

add_library(r3000a_ir_lifter
    src/r3000a/cpu.cpp
    src/r3000a/memory_map.cpp
    src/r3000a/ir_lifter.cpp
    src/r3000a/cpu_ir_generator.cpp)

target_include_directories(r3000a_ir_lifter
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_compile_features(r3000a_ir_lifter PUBLIC cxx_std_23)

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
