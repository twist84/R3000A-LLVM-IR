#pragma once

#include "r3000a/cpu.h"
#include "r3000a/ir_lifter.h"

#include <cstdint>
#include <string>

namespace r3000a
{
bool r3000a_generate_ps1_ir(const s_r3000a_ir_module& module,
                            const std::string& symbol, std::string* output);

// Runtime helpers referenced by generated modules. Generated code operates
// directly on c_cpu::state() and calls these at interrupt, bus, and exception
// boundaries.
extern "C" s_cpu_state* r3000a_ir_state(c_cpu* cpu);
extern "C" uint32_t r3000a_ir_check_interrupt(c_cpu* cpu, uint32_t pc);
extern "C" uint32_t r3000a_ir_read(c_cpu* cpu, uint32_t pc,
                                   uint32_t instruction, uint32_t address,
                                   uint32_t width, uint32_t* value);
extern "C" uint32_t r3000a_ir_write(c_cpu* cpu, uint32_t pc,
                                    uint32_t instruction, uint32_t address,
                                    uint32_t width, uint32_t value,
                                    uint32_t byte_enable);
extern "C" uint32_t r3000a_ir_raise_exception(c_cpu* cpu, uint32_t pc,
                                              uint32_t instruction,
                                              uint32_t code);
}
