#pragma once

#include <cstdint>

namespace r3000a
{
// address_error maps to AdEL/AdES; bus_error maps to IBE/DBE.
enum class e_bus_result : uint8_t
{
    ok,
    address_error,
    bus_error
};

// Reads return width bytes in the low bits, in PS1 little-endian order.
using t_bus_read = e_bus_result (*)(void* context, uint32_t address,
                                    uint8_t width, uint32_t* value);
using t_bus_fetch = e_bus_result (*)(void* context, uint32_t address,
                                     uint8_t width, uint32_t* value);
// byte_enable marks logical byte lanes in the aligned containing word. The
// bus implementation applies PS1-specific device and partial-write behavior.
using t_bus_write = e_bus_result (*)(void* context, uint32_t address,
                                     uint8_t width, uint32_t value,
                                     uint8_t byte_enable);

struct s_bus
{
    void* m_context = nullptr;
    t_bus_read m_read = nullptr;
    t_bus_write m_write = nullptr;
    t_bus_fetch m_fetch = nullptr;
};

enum class e_exception_code : uint8_t
{
    interrupt = 0,
    address_load = 4,
    address_store = 5,
    instruction_bus_error = 6,
    data_bus_error = 7,
    syscall = 8,
    breakpoint = 9,
    reserved_instruction = 10,
    coprocessor_unusable = 11,
    overflow = 12
};

enum class e_step_result : uint8_t
{
    completed,
    exception,
    unsupported_instruction,
    no_bus
};

struct s_delayed_gpr_write
{
    uint32_t m_value = 0u;
    uint8_t m_register = 0u;
    bool m_valid = false;
};

struct s_cpu_exception
{
    e_exception_code m_code = e_exception_code::reserved_instruction;
    uint32_t m_pc = 0u;
    uint32_t m_instruction = 0u;
    uint32_t m_bad_vaddr = 0u;
    uint8_t m_coprocessor = 0u;
    bool m_in_delay_slot = false;
    bool m_valid = false;
};

struct s_cpu_state
{
    uint32_t m_gpr[32]{};
    uint32_t m_hi = 0u;
    uint32_t m_lo = 0u;
    uint32_t m_cop0[16]{};

    // m_pc is the instruction to execute. m_next_pc is the sequential
    // address, or the branch destination while m_in_delay_slot is true.
    uint32_t m_pc = 0u;
    uint32_t m_next_pc = 4u;
    uint32_t m_branch_pc = 0u;
    bool m_in_delay_slot = false;
    bool m_branch_taken = false;

    // R3000 load results become visible after the following instruction.
    s_delayed_gpr_write m_load_delay{};
    s_cpu_exception m_exception{};
};

class c_cpu
{
public:
    static constexpr uint32_t k_cop0_status = 12u;
    static constexpr uint32_t k_cop0_cause = 13u;
    static constexpr uint32_t k_cop0_epc = 14u;
    static constexpr uint32_t k_cop0_prid = 15u;
    static constexpr uint32_t k_status_interrupt_enable = 1u << 0u;
    static constexpr uint32_t k_status_interrupt_mask = 0x0000ff00u;
    static constexpr uint32_t k_cause_software_pending = 0x00000300u;
    static constexpr uint32_t k_cause_hardware_pending = 0x0000fc00u;
    static constexpr uint32_t k_status_bev = 1u << 22u;

    c_cpu();
    void reset(uint32_t entry = 0u);
    void bind_bus(const s_bus& bus);
    // Bits 0-5 are CPU interrupt input levels for Cause.IP bits 10-15.
    // The system layer gates sources; the PS1 normally uses line 0.
    void set_hardware_interrupt_lines(uint8_t pending_lines);

    const s_cpu_state& state() const;
    s_cpu_state& state();

    // Execute one R3000A instruction. A returned exception has already
    // updated COP0 state and redirected PC to the PS1 exception vector.
    // Unimplemented but valid operations return unsupported_instruction
    // without advancing state, so a future fallback can resume at m_pc.
    e_step_result step(uint32_t* opcode = nullptr);

    // Shared slow-path hooks used by generated LLVM IR.
    e_step_result ir_check_interrupt(uint32_t pc);
    e_step_result ir_read(uint32_t pc, uint32_t instruction,
                          uint32_t address, uint8_t width, uint32_t* value);
    e_step_result ir_write(uint32_t pc, uint32_t instruction,
                           uint32_t address, uint8_t width, uint32_t value,
                           uint8_t byte_enable);
    e_step_result ir_raise_exception(uint32_t pc, uint32_t instruction,
                                     e_exception_code code);

private:
    bool read_memory(uint32_t pc, uint32_t instruction, uint32_t address,
                     uint8_t width, uint32_t* value);
    bool write_memory(uint32_t pc, uint32_t instruction, uint32_t address,
                      uint8_t width, uint32_t value, uint8_t byte_enable);
    void stage_gpr_write(uint32_t reg, uint32_t value);
    void stage_delayed_gpr_write(uint32_t reg, uint32_t value);
    void retire_instruction();
    void take_exception(uint32_t pc, uint32_t instruction,
                        e_exception_code code, uint32_t bad_vaddr = 0u,
                        uint8_t coprocessor = 0u);
    void advance_pc(uint32_t pc);
    void schedule_branch(uint32_t pc, uint32_t target, bool taken);

    s_cpu_state m_state{};
    s_bus m_bus{};
    bool m_step_gpr_write_valid = false;
    uint8_t m_step_gpr_write_register = 0u;
    uint32_t m_step_gpr_write_value = 0u;
    s_delayed_gpr_write m_step_load{};
};
}
