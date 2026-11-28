#include "r3000a/cpu.h"

#include <bit>
#include <cstdint>
#include <limits>

namespace r3000a
{
namespace
{
struct s_fields
{
    uint32_t m_op;
    uint32_t m_rs;
    uint32_t m_rt;
    uint32_t m_rd;
    uint32_t m_sa;
    uint32_t m_function;
    uint32_t m_immediate;
};

s_fields decode_fields(uint32_t word)
{
    return {
        word >> 26u,
        (word >> 21u) & 31u,
        (word >> 16u) & 31u,
        (word >> 11u) & 31u,
        (word >> 6u) & 31u,
        word & 63u,
        word & 0xffffu
    };
}

int32_t as_signed(uint32_t value)
{
    return std::bit_cast<int32_t>(value);
}

int32_t sign_extend_16(uint32_t value)
{
    value &= 0xffffu;
    return (value & 0x8000u) != 0u
        ? static_cast<int32_t>(value) - 0x10000
        : static_cast<int32_t>(value);
}

uint32_t sign_extend_byte(uint32_t value)
{
    value &= 0xffu;
    return (value & 0x80u) != 0u ? value | 0xffffff00u : value;
}

uint32_t sign_extend_half(uint32_t value)
{
    value &= 0xffffu;
    return (value & 0x8000u) != 0u ? value | 0xffff0000u : value;
}

bool cop0_register_present(uint32_t reg)
{
    return reg == 3u || reg == 5u || reg == 6u || reg == 7u ||
           reg == 8u || reg == 9u || reg == 11u || reg == 12u ||
           reg == 13u || reg == 14u || reg == 15u;
}

bool cop0_register_writable(uint32_t reg)
{
    return reg == 3u || reg == 5u || reg == 7u || reg == 9u ||
           reg == 11u || reg == 12u || reg == 13u || reg == 14u;
}

bool is_control_transfer(const s_fields& f)
{
    if (f.m_op == 0u)
    {
        return f.m_function == 0x08u || f.m_function == 0x09u;
    }
    if (f.m_op == 1u || (f.m_op >= 2u && f.m_op <= 7u))
    {
        return true;
    }
    return f.m_op == 0x10u && f.m_rs == 8u;
}
}

c_cpu::c_cpu()
{
    reset();
}

void c_cpu::reset(uint32_t entry)
{
    m_state = {};
    m_state.m_pc = entry;
    m_state.m_next_pc = entry + 4u;
    m_state.m_cop0[k_cop0_prid] = 2u;
    m_step_gpr_write_valid = false;
    m_step_load = {};
}

void c_cpu::bind_bus(const s_bus& bus)
{
    m_bus = bus;
}

void c_cpu::set_hardware_interrupt_lines(uint8_t pending_lines)
{
    uint32_t& cause = m_state.m_cop0[k_cop0_cause];
    const uint32_t pending =
        (static_cast<uint32_t>(pending_lines) & 0x3fu) << 10u;
    cause = (cause & ~k_cause_hardware_pending) | pending;
}

const s_cpu_state& c_cpu::state() const
{
    return m_state;
}

s_cpu_state& c_cpu::state()
{
    return m_state;
}

void c_cpu::stage_gpr_write(uint32_t reg, uint32_t value)
{
    if (reg != 0u)
    {
        m_step_gpr_write_valid = true;
        m_step_gpr_write_register = static_cast<uint8_t>(reg);
        m_step_gpr_write_value = value;
    }
}

void c_cpu::stage_delayed_gpr_write(uint32_t reg, uint32_t value)
{
    if (reg != 0u)
    {
        m_step_load.m_valid = true;
        m_step_load.m_register = static_cast<uint8_t>(reg);
        m_step_load.m_value = value;
    }
}

void c_cpu::retire_instruction()
{
    // Older delayed writes retire before this instruction's ordinary result.
    // This preserves the younger instruction's write if both target one GPR.
    if (m_state.m_load_delay.m_valid)
    {
        m_state.m_gpr[m_state.m_load_delay.m_register] =
            m_state.m_load_delay.m_value;
    }
    if (m_step_gpr_write_valid)
    {
        m_state.m_gpr[m_step_gpr_write_register] = m_step_gpr_write_value;
    }

    m_state.m_load_delay = m_step_load;
    m_state.m_gpr[0] = 0u;
    m_step_gpr_write_valid = false;
    m_step_load = {};
}

bool c_cpu::read_memory(uint32_t pc, uint32_t instruction, uint32_t address,
                        uint8_t width, uint32_t* value)
{
    if ((m_state.m_cop0[k_cop0_status] & 2u) != 0u &&
        address >= 0x80000000u)
    {
        take_exception(pc, instruction, e_exception_code::address_load, address);
        return false;
    }
    if ((width == 2u && (address & 1u) != 0u) ||
        (width == 4u && (address & 3u) != 0u))
    {
        take_exception(pc, instruction, e_exception_code::address_load, address);
        return false;
    }
    if (m_bus.m_read == nullptr)
    {
        return false;
    }

    const e_bus_result result =
        m_bus.m_read(m_bus.m_context, address, width, value);
    if (result != e_bus_result::ok)
    {
        const e_exception_code code = result == e_bus_result::address_error
            ? e_exception_code::address_load : e_exception_code::data_bus_error;
        take_exception(pc, instruction, code, address);
        return false;
    }
    return true;
}

bool c_cpu::write_memory(uint32_t pc, uint32_t instruction, uint32_t address,
                         uint8_t width, uint32_t value, uint8_t byte_enable)
{
    if ((m_state.m_cop0[k_cop0_status] & 2u) != 0u &&
        address >= 0x80000000u)
    {
        take_exception(pc, instruction, e_exception_code::address_store, address);
        return false;
    }
    if ((width == 2u && (address & 1u) != 0u) ||
        (width == 4u && (address & 3u) != 0u))
    {
        take_exception(pc, instruction, e_exception_code::address_store, address);
        return false;
    }
    if (m_bus.m_write == nullptr)
    {
        return false;
    }

    const e_bus_result result =
        m_bus.m_write(m_bus.m_context, address, width, value, byte_enable);
    if (result != e_bus_result::ok)
    {
        const e_exception_code code = result == e_bus_result::address_error
            ? e_exception_code::address_store : e_exception_code::data_bus_error;
        take_exception(pc, instruction, code, address);
        return false;
    }
    return true;
}

void c_cpu::take_exception(uint32_t pc, uint32_t instruction,
                           e_exception_code code, uint32_t bad_vaddr,
                           uint8_t coprocessor)
{
    if (m_state.m_load_delay.m_valid)
    {
        m_state.m_gpr[m_state.m_load_delay.m_register] =
            m_state.m_load_delay.m_value;
    }
    m_state.m_gpr[0] = 0u;
    m_state.m_load_delay = {};
    m_step_load = {};
    m_step_gpr_write_valid = false;

    const bool in_delay_slot = m_state.m_in_delay_slot;
    uint32_t cause = m_state.m_cop0[k_cop0_cause] & 0x0000ff00u;
    cause |= (static_cast<uint32_t>(code) & 31u) << 2u;
    cause |= (static_cast<uint32_t>(coprocessor) & 3u) << 28u;
    if (in_delay_slot)
    {
        cause |= 1u << 31u;
        if (m_state.m_branch_taken)
        {
            m_state.m_cop0[6] = m_state.m_next_pc;
        }
    }

    m_state.m_exception = {};
    m_state.m_exception.m_code = code;
    m_state.m_exception.m_pc = pc;
    m_state.m_exception.m_instruction = instruction;
    m_state.m_exception.m_bad_vaddr = bad_vaddr;
    m_state.m_exception.m_coprocessor = coprocessor;
    m_state.m_exception.m_in_delay_slot = in_delay_slot;
    m_state.m_exception.m_valid = true;

    m_state.m_cop0[k_cop0_cause] = cause;
    m_state.m_cop0[k_cop0_epc] = in_delay_slot ? m_state.m_branch_pc : pc;
    if (code == e_exception_code::address_load ||
        code == e_exception_code::address_store)
    {
        m_state.m_cop0[8] = bad_vaddr;
    }

    uint32_t& status = m_state.m_cop0[k_cop0_status];
    status = (status & ~0x3fu) | ((status << 2u) & 0x3fu);
    const uint32_t vector = (status & k_status_bev) != 0u
        ? 0xbfc00180u : 0x80000080u;
    m_state.m_pc = vector;
    m_state.m_next_pc = vector + 4u;
    m_state.m_branch_pc = 0u;
    m_state.m_in_delay_slot = false;
    m_state.m_branch_taken = false;
}

void c_cpu::advance_pc(uint32_t pc)
{
    if (m_state.m_in_delay_slot)
    {
        m_state.m_pc = m_state.m_next_pc;
        m_state.m_next_pc += 4u;
        m_state.m_in_delay_slot = false;
        m_state.m_branch_pc = 0u;
        m_state.m_branch_taken = false;
    }
    else
    {
        m_state.m_pc = m_state.m_next_pc;
        m_state.m_next_pc = pc + 8u;
    }
}

void c_cpu::schedule_branch(uint32_t pc, uint32_t target, bool taken)
{
    m_state.m_pc = pc + 4u;
    m_state.m_next_pc = taken ? target : pc + 8u;
    m_state.m_branch_pc = pc;
    m_state.m_in_delay_slot = true;
    m_state.m_branch_taken = taken;
}

e_step_result c_cpu::step(uint32_t* opcode)
{
    const uint32_t pc = m_state.m_pc;
    if ((m_state.m_cop0[k_cop0_status] & 2u) != 0u &&
        pc >= 0x80000000u)
    {
        take_exception(pc, 0u, e_exception_code::address_load, pc);
        return e_step_result::exception;
    }
    if ((pc & 3u) != 0u)
    {
        take_exception(pc, 0u, e_exception_code::address_load, pc);
        return e_step_result::exception;
    }

    const uint32_t status = m_state.m_cop0[k_cop0_status];
    const uint32_t cause = m_state.m_cop0[k_cop0_cause];
    if ((status & k_status_interrupt_enable) != 0u &&
        (status & cause & k_status_interrupt_mask) != 0u)
    {
        take_exception(pc, 0u, e_exception_code::interrupt);
        return e_step_result::exception;
    }

    const t_bus_fetch fetch = m_bus.m_fetch != nullptr
        ? m_bus.m_fetch : m_bus.m_read;
    if (fetch == nullptr)
    {
        return e_step_result::no_bus;
    }

    uint32_t word = 0u;
    const e_bus_result fetch_result =
        fetch(m_bus.m_context, pc, 4u, &word);
    if (fetch_result != e_bus_result::ok)
    {
        const e_exception_code code = fetch_result == e_bus_result::address_error
            ? e_exception_code::address_load
            : e_exception_code::instruction_bus_error;
        take_exception(pc, 0u, code, pc);
        return e_step_result::exception;
    }
    if (opcode != nullptr)
    {
        *opcode = word;
    }

    const s_fields f = decode_fields(word);
    if (m_state.m_in_delay_slot && is_control_transfer(f))
    {
        return e_step_result::unsupported_instruction;
    }

    m_state.m_exception = {};
    m_step_gpr_write_valid = false;
    m_step_load = {};
    const uint32_t rs = m_state.m_gpr[f.m_rs];
    const uint32_t rt = m_state.m_gpr[f.m_rt];
    const int32_t simm = sign_extend_16(f.m_immediate);
    const uint32_t uimm = f.m_immediate;
    const uint32_t pc_plus_4 = pc + 4u;
    bool branch = false;
    bool branch_taken = false;
    uint32_t branch_target = pc + 8u;

    if (f.m_op == 0u)
    {
        uint32_t result = 0u;
        switch (f.m_function)
        {
        case 0x00u: result = rt << f.m_sa; stage_gpr_write(f.m_rd, result); break;
        case 0x02u: result = rt >> f.m_sa; stage_gpr_write(f.m_rd, result); break;
        case 0x03u:
            result = static_cast<uint32_t>(as_signed(rt) >> f.m_sa);
            stage_gpr_write(f.m_rd, result);
            break;
        case 0x04u: result = rt << (rs & 31u); stage_gpr_write(f.m_rd, result); break;
        case 0x06u: result = rt >> (rs & 31u); stage_gpr_write(f.m_rd, result); break;
        case 0x07u:
            result = static_cast<uint32_t>(as_signed(rt) >> (rs & 31u));
            stage_gpr_write(f.m_rd, result);
            break;
        case 0x08u:
            branch = true;
            branch_taken = true;
            branch_target = rs;
            break;
        case 0x09u:
            branch = true;
            branch_taken = true;
            branch_target = rs;
            stage_gpr_write(f.m_rd, pc + 8u);
            break;
        case 0x0cu: take_exception(pc, word, e_exception_code::syscall); return e_step_result::exception;
        case 0x0du: take_exception(pc, word, e_exception_code::breakpoint); return e_step_result::exception;
        case 0x10u: stage_gpr_write(f.m_rd, m_state.m_hi); break;
        case 0x11u: m_state.m_hi = rs; break;
        case 0x12u: stage_gpr_write(f.m_rd, m_state.m_lo); break;
        case 0x13u: m_state.m_lo = rs; break;
        case 0x18u:
        {
            const int64_t product = static_cast<int64_t>(as_signed(rs)) *
                                    static_cast<int64_t>(as_signed(rt));
            const uint64_t bits = static_cast<uint64_t>(product);
            m_state.m_lo = static_cast<uint32_t>(bits);
            m_state.m_hi = static_cast<uint32_t>(bits >> 32u);
            break;
        }
        case 0x19u:
        {
            const uint64_t product = static_cast<uint64_t>(rs) *
                                     static_cast<uint64_t>(rt);
            m_state.m_lo = static_cast<uint32_t>(product);
            m_state.m_hi = static_cast<uint32_t>(product >> 32u);
            break;
        }
        case 0x1au:
            if (rt == 0u)
            {
                m_state.m_lo = as_signed(rs) < 0 ? 1u : 0xffffffffu;
                m_state.m_hi = rs;
            }
            else if (rs == 0x80000000u && rt == 0xffffffffu)
            {
                m_state.m_lo = rs;
                m_state.m_hi = 0u;
            }
            else
            {
                m_state.m_lo = static_cast<uint32_t>(
                    as_signed(rs) / as_signed(rt));
                m_state.m_hi = static_cast<uint32_t>(
                    as_signed(rs) % as_signed(rt));
            }
            break;
        case 0x1bu:
            m_state.m_lo = rt == 0u ? 0xffffffffu : rs / rt;
            m_state.m_hi = rt == 0u ? rs : rs % rt;
            break;
        case 0x20u:
        case 0x22u:
        {
            const int64_t value = f.m_function == 0x20u
                ? static_cast<int64_t>(as_signed(rs)) +
                  static_cast<int64_t>(as_signed(rt))
                : static_cast<int64_t>(as_signed(rs)) -
                  static_cast<int64_t>(as_signed(rt));
            if (value < std::numeric_limits<int32_t>::min() ||
                value > std::numeric_limits<int32_t>::max())
            {
                take_exception(pc, word, e_exception_code::overflow);
                return e_step_result::exception;
            }
            stage_gpr_write(f.m_rd, static_cast<uint32_t>(value));
            break;
        }
        case 0x21u: stage_gpr_write(f.m_rd, rs + rt); break;
        case 0x23u: stage_gpr_write(f.m_rd, rs - rt); break;
        case 0x24u: stage_gpr_write(f.m_rd, rs & rt); break;
        case 0x25u: stage_gpr_write(f.m_rd, rs | rt); break;
        case 0x26u: stage_gpr_write(f.m_rd, rs ^ rt); break;
        case 0x27u: stage_gpr_write(f.m_rd, ~(rs | rt)); break;
        case 0x2au:
            stage_gpr_write(f.m_rd, as_signed(rs) <
                                      as_signed(rt) ? 1u : 0u);
            break;
        case 0x2bu: stage_gpr_write(f.m_rd, rs < rt ? 1u : 0u); break;
        default: take_exception(pc, word, e_exception_code::reserved_instruction); return e_step_result::exception;
        }
    }
    else if (f.m_op == 1u)
    {
        branch = true;
        const int32_t signed_rs = as_signed(rs);
        switch (f.m_rt)
        {
        case 0x00u: branch_taken = signed_rs < 0; break;
        case 0x01u: branch_taken = signed_rs >= 0; break;
        case 0x10u:
            branch_taken = signed_rs < 0;
            stage_gpr_write(31u, pc + 8u);
            break;
        case 0x11u:
            branch_taken = signed_rs >= 0;
            stage_gpr_write(31u, pc + 8u);
            break;
        default: take_exception(pc, word, e_exception_code::reserved_instruction); return e_step_result::exception;
        }
        branch_target = pc_plus_4 + (static_cast<uint32_t>(simm) << 2u);
    }
    else if (f.m_op >= 2u && f.m_op <= 7u)
    {
        branch = true;
        if (f.m_op == 2u || f.m_op == 3u)
        {
            branch_taken = true;
            branch_target = (pc_plus_4 & 0xf0000000u) |
                            ((word & 0x03ffffffu) << 2u);
            if (f.m_op == 3u)
            {
                stage_gpr_write(31u, pc + 8u);
            }
        }
        else
        {
            const int32_t signed_rs = as_signed(rs);
            branch_taken = f.m_op == 4u ? rs == rt :
                           f.m_op == 5u ? rs != rt :
                           f.m_op == 6u ? signed_rs <= 0 : signed_rs > 0;
            branch_target = pc_plus_4 + (static_cast<uint32_t>(simm) << 2u);
        }
    }
    else if (f.m_op >= 8u && f.m_op <= 0x0fu)
    {
        switch (f.m_op)
        {
        case 0x08u:
        {
            const int64_t value = static_cast<int64_t>(as_signed(rs)) +
                                  static_cast<int64_t>(simm);
            if (value < std::numeric_limits<int32_t>::min() ||
                value > std::numeric_limits<int32_t>::max())
            {
                take_exception(pc, word, e_exception_code::overflow);
                return e_step_result::exception;
            }
            stage_gpr_write(f.m_rt, static_cast<uint32_t>(value));
            break;
        }
        case 0x09u: stage_gpr_write(f.m_rt, rs + static_cast<uint32_t>(simm)); break;
        case 0x0au:
            stage_gpr_write(f.m_rt, as_signed(rs) < simm ? 1u : 0u);
            break;
        case 0x0bu:
            stage_gpr_write(f.m_rt, rs < static_cast<uint32_t>(simm) ? 1u : 0u);
            break;
        case 0x0cu: stage_gpr_write(f.m_rt, rs & uimm); break;
        case 0x0du: stage_gpr_write(f.m_rt, rs | uimm); break;
        case 0x0eu: stage_gpr_write(f.m_rt, rs ^ uimm); break;
        case 0x0fu: stage_gpr_write(f.m_rt, uimm << 16u); break;
        }
    }
    else if ((f.m_op >= 0x20u && f.m_op <= 0x2bu) || f.m_op == 0x2eu)
    {
        const uint32_t address = rs + static_cast<uint32_t>(simm);
        uint32_t value = 0u;
        switch (f.m_op)
        {
        case 0x20u:
        case 0x24u:
            if (!read_memory(pc, word, address, 1u, &value))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            stage_delayed_gpr_write(f.m_rt, f.m_op == 0x20u
                ? sign_extend_byte(value)
                : value & 0xffu);
            break;
        case 0x21u:
        case 0x25u:
            if (!read_memory(pc, word, address, 2u, &value))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            stage_delayed_gpr_write(f.m_rt, f.m_op == 0x21u
                ? sign_extend_half(value)
                : value & 0xffffu);
            break;
        case 0x22u:
        case 0x26u:
        {
            const uint32_t aligned_address = address & ~3u;
            if (!read_memory(pc, word, aligned_address, 4u, &value))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }

            // LWL/LWR forward a pending load to their merge input. This lets
            // the standard adjacent LWL/LWR pair assemble a word without
            // inserting an extra instruction between the two loads.
            const uint32_t merge_base =
                m_state.m_load_delay.m_valid &&
                m_state.m_load_delay.m_register == f.m_rt
                    ? m_state.m_load_delay.m_value : rt;
            // The memory callback reads an aligned word; byte_offset selects
            // which end of that word participates in this merge.
            const uint32_t byte_offset = address & 3u;
            uint32_t merged_value = 0u;
            if (f.m_op == 0x22u)
            {
                const uint32_t shift = byte_offset * 8u;
                const uint32_t preserve_mask = 0x00ffffffu >> shift;
                merged_value = (merge_base & preserve_mask) |
                               (value << (24u - shift));
            }
            else
            {
                const uint32_t shift = (3u - byte_offset) * 8u;
                const uint32_t preserve_mask = 0xffffff00u << shift;
                merged_value = (merge_base & preserve_mask) |
                               (value >> (byte_offset * 8u));
            }
            stage_delayed_gpr_write(f.m_rt, merged_value);
            break;
        }
        case 0x23u:
            if (!read_memory(pc, word, address, 4u, &value))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            stage_delayed_gpr_write(f.m_rt, value);
            break;
        case 0x28u:
            if (!write_memory(pc, word, address, 1u, rt,
                              static_cast<uint8_t>(1u << (address & 3u))))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            break;
        case 0x29u:
            if (!write_memory(pc, word, address, 2u, rt,
                              static_cast<uint8_t>(3u << (address & 2u))))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            break;
        case 0x2au:
        case 0x2eu:
        {
            const uint32_t aligned_address = address & ~3u;
            const uint32_t byte_offset = address & 3u;
            uint32_t value_to_write = 0u;
            uint8_t byte_enable = 0u;
            if (f.m_op == 0x2au)
            {
                const uint32_t shift = (3u - byte_offset) * 8u;
                value_to_write = rt >> shift;
                byte_enable = static_cast<uint8_t>((1u << (byte_offset + 1u)) - 1u);
            }
            else
            {
                value_to_write = rt << (byte_offset * 8u);
                byte_enable = static_cast<uint8_t>((0x0fu << byte_offset) & 0x0fu);
            }
            if (!write_memory(pc, word, aligned_address, 4u,
                              value_to_write, byte_enable))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            break;
        }
        case 0x2bu:
            if (!write_memory(pc, word, address, 4u, rt, 0x0fu))
            {
                return m_state.m_exception.m_valid
                    ? e_step_result::exception : e_step_result::no_bus;
            }
            break;
        case 0x27u:
            take_exception(pc, word, e_exception_code::reserved_instruction);
            return e_step_result::exception;
        default:
            return e_step_result::unsupported_instruction;
        }
    }
    else if (f.m_op == 0x10u)
    {
        const uint32_t status = m_state.m_cop0[k_cop0_status];
        const bool user_without_cop0 = (status & 2u) != 0u &&
                                       (status & (1u << 28u)) == 0u;
        if (user_without_cop0 &&
            (f.m_rs == 0u || f.m_rs == 4u ||
             (f.m_rs == 16u && f.m_function == 0x10u)))
        {
            take_exception(pc, word, e_exception_code::coprocessor_unusable,
                           0u, 0u);
            return e_step_result::exception;
        }

        if (f.m_rs == 0u)
        {
            if (f.m_rd >= 16u || !cop0_register_present(f.m_rd))
            {
                take_exception(pc, word, e_exception_code::reserved_instruction);
                return e_step_result::exception;
            }
            stage_delayed_gpr_write(f.m_rt, m_state.m_cop0[f.m_rd]);
        }
        else if (f.m_rs == 4u)
        {
            if (f.m_rd >= 16u || !cop0_register_writable(f.m_rd))
            {
                take_exception(pc, word, e_exception_code::reserved_instruction);
                return e_step_result::exception;
            }
            if (f.m_rd == 13u)
            {
                m_state.m_cop0[13] = (m_state.m_cop0[13] & ~0x00000300u) |
                                     (rt & 0x00000300u);
            }
            else
            {
                m_state.m_cop0[f.m_rd] = rt;
            }
        }
        else if (f.m_rs == 8u)
        {
            take_exception(pc, word, e_exception_code::coprocessor_unusable,
                           0u, 0u);
            return e_step_result::exception;
        }
        else if (f.m_rs == 16u && f.m_function == 0x10u)
        {
            uint32_t& cop0_status = m_state.m_cop0[k_cop0_status];
            cop0_status = (cop0_status & ~0x0fu) | ((cop0_status >> 2u) & 0x0fu);
        }
        else if (f.m_rs == 16u &&
                 (f.m_function == 0x01u || f.m_function == 0x02u ||
                  f.m_function == 0x06u || f.m_function == 0x08u))
        {
            take_exception(pc, word, e_exception_code::reserved_instruction);
            return e_step_result::exception;
        }
        else
        {
            return e_step_result::unsupported_instruction;
        }
    }
    else if (f.m_op == 0x11u || f.m_op == 0x13u)
    {
        take_exception(pc, word, e_exception_code::coprocessor_unusable, 0u,
                       static_cast<uint8_t>(f.m_op == 0x11u ? 1u : 3u));
        return e_step_result::exception;
    }
    else if ((f.m_op >= 0x30u && f.m_op <= 0x33u) ||
             (f.m_op >= 0x38u && f.m_op <= 0x3bu))
    {
        const uint8_t coprocessor = static_cast<uint8_t>(f.m_op & 3u);
        if (coprocessor == 2u &&
            (m_state.m_cop0[k_cop0_status] & (1u << 30u)) != 0u)
        {
            return e_step_result::unsupported_instruction;
        }

        take_exception(pc, word, e_exception_code::coprocessor_unusable, 0u,
                       coprocessor);
        return e_step_result::exception;
    }
    else if (f.m_op == 0x12u)
    {
        if ((m_state.m_cop0[k_cop0_status] & (1u << 30u)) == 0u)
        {
            take_exception(pc, word, e_exception_code::coprocessor_unusable, 0u, 2u);
            return e_step_result::exception;
        }
        return e_step_result::unsupported_instruction;
    }
    else
    {
        take_exception(pc, word, e_exception_code::reserved_instruction);
        return e_step_result::exception;
    }

    if (branch)
    {
        schedule_branch(pc, branch_target, branch_taken);
    }
    else
    {
        advance_pc(pc);
    }
    retire_instruction();
    return e_step_result::completed;
}

e_step_result c_cpu::ir_check_interrupt(uint32_t pc)
{
    const uint32_t status = m_state.m_cop0[k_cop0_status];
    const uint32_t cause = m_state.m_cop0[k_cop0_cause];
    if ((status & k_status_interrupt_enable) != 0u &&
        (status & cause & k_status_interrupt_mask) != 0u)
    {
        take_exception(pc, 0u, e_exception_code::interrupt);
        return e_step_result::exception;
    }
    return e_step_result::completed;
}

e_step_result c_cpu::ir_check_interrupt(uint32_t pc)
{
    m_state.m_exception = {};
    const uint32_t status = m_state.m_cop0[k_cop0_status];
    const uint32_t cause = m_state.m_cop0[k_cop0_cause];
    if ((status & k_status_interrupt_enable) != 0u &&
        (status & cause & k_status_interrupt_mask) != 0u)
    {
        take_exception(pc, 0u, e_exception_code::interrupt);
        return e_step_result::exception;
    }
    return e_step_result::completed;
}

e_step_result c_cpu::ir_read(uint32_t pc, uint32_t instruction,
                             uint32_t address, uint8_t width, uint32_t* value)
{
    m_state.m_exception = {};
    m_step_gpr_write_valid = false;
    m_step_load = {};
    if (read_memory(pc, instruction, address, width, value))
    {
        return e_step_result::completed;
    }
    return m_state.m_exception.m_valid
        ? e_step_result::exception : e_step_result::no_bus;
}

e_step_result c_cpu::ir_write(uint32_t pc, uint32_t instruction,
                              uint32_t address, uint8_t width, uint32_t value,
                              uint8_t byte_enable)
{
    m_state.m_exception = {};
    m_step_gpr_write_valid = false;
    m_step_load = {};
    if (write_memory(pc, instruction, address, width, value, byte_enable))
    {
        return e_step_result::completed;
    }
    return m_state.m_exception.m_valid
        ? e_step_result::exception : e_step_result::no_bus;
}

e_step_result c_cpu::ir_raise_exception(uint32_t pc, uint32_t instruction,
                                        e_exception_code code)
{
    take_exception(pc, instruction, code);
    return e_step_result::exception;
}

extern "C" s_cpu_state* r3000a_ir_state(c_cpu* cpu)
{
    return cpu == nullptr ? nullptr : &cpu->state();
}

extern "C" uint32_t r3000a_ir_check_interrupt(c_cpu* cpu, uint32_t pc)
{
    if (cpu == nullptr)
    {
        return static_cast<uint32_t>(e_step_result::no_bus);
    }
    return static_cast<uint32_t>(cpu->ir_check_interrupt(pc));
}

extern "C" uint32_t r3000a_ir_check_interrupt(c_cpu* cpu, uint32_t pc)
{
    if (cpu == nullptr)
    {
        return static_cast<uint32_t>(e_step_result::no_bus);
    }
    return static_cast<uint32_t>(cpu->ir_check_interrupt(pc));
}

extern "C" uint32_t r3000a_ir_read(c_cpu* cpu, uint32_t pc,
                                   uint32_t instruction, uint32_t address,
                                   uint32_t width, uint32_t* value)
{
    if (cpu == nullptr || value == nullptr)
    {
        return static_cast<uint32_t>(e_step_result::no_bus);
    }
    return static_cast<uint32_t>(cpu->ir_read(
        pc, instruction, address, static_cast<uint8_t>(width), value));
}

extern "C" uint32_t r3000a_ir_write(c_cpu* cpu, uint32_t pc,
                                    uint32_t instruction, uint32_t address,
                                    uint32_t width, uint32_t value,
                                    uint32_t byte_enable)
{
    if (cpu == nullptr)
    {
        return static_cast<uint32_t>(e_step_result::no_bus);
    }
    return static_cast<uint32_t>(cpu->ir_write(
        pc, instruction, address, static_cast<uint8_t>(width), value,
        static_cast<uint8_t>(byte_enable)));
}

extern "C" uint32_t r3000a_ir_raise_exception(c_cpu* cpu, uint32_t pc,
                                              uint32_t instruction,
                                              uint32_t code)
{
    if (cpu == nullptr || code > 31u)
    {
        return static_cast<uint32_t>(e_step_result::unsupported_instruction);
    }
    return static_cast<uint32_t>(cpu->ir_raise_exception(
        pc, instruction, static_cast<e_exception_code>(code)));
}
}
