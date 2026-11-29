#include "r3000a/cpu_ir_generator.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <set>
#include <type_traits>
#include <utility>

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
    int32_t m_signed_immediate;
};

s_fields decode(uint32_t word)
{
    const uint32_t immediate = word & 0xffffu;
    const int32_t signed_immediate = (immediate & 0x8000u) != 0u
        ? static_cast<int32_t>(immediate) - 0x10000
        : static_cast<int32_t>(immediate);
    return {
        word >> 26u,
        (word >> 21u) & 31u,
        (word >> 16u) & 31u,
        (word >> 11u) & 31u,
        (word >> 6u) & 31u,
        word & 63u,
        immediate,
        signed_immediate
    };
}

bool is_control_transfer(const s_fields& f)
{
    if (f.m_op == 0u)
    {
        return f.m_function == 0x08u || f.m_function == 0x09u;
    }
    if (f.m_op == 1u)
    {
        return f.m_rt == 0u || f.m_rt == 1u ||
               f.m_rt == 0x10u || f.m_rt == 0x11u;
    }
    return f.m_op >= 2u && f.m_op <= 7u;
}

uint32_t read_word(const s_r3000a_ir_module& module, uint32_t pc)
{
    const std::size_t offset = static_cast<std::size_t>(pc - module.m_base);
    return static_cast<uint32_t>(module.m_text[offset]) |
           (static_cast<uint32_t>(module.m_text[offset + 1u]) << 8u) |
           (static_cast<uint32_t>(module.m_text[offset + 2u]) << 16u) |
           (static_cast<uint32_t>(module.m_text[offset + 3u]) << 24u);
}

std::string signed_constant(uint32_t value)
{
    return std::to_string(std::bit_cast<int32_t>(value));
}

std::string hex8(uint32_t value)
{
    char buffer[16]{};
    std::snprintf(buffer, sizeof(buffer), "%08x", value);
    return buffer;
}

bool valid_symbol(const std::string& symbol)
{
    if (symbol.empty() ||
        !((symbol[0] >= 'A' && symbol[0] <= 'Z') ||
          (symbol[0] >= 'a' && symbol[0] <= 'z') ||
          symbol[0] == '_'))
    {
        return false;
    }
    return std::all_of(symbol.begin() + 1, symbol.end(),
        [](char ch)
        {
            return (ch >= 'A' && ch <= 'Z') ||
                   (ch >= 'a' && ch <= 'z') ||
                   (ch >= '0' && ch <= '9') || ch == '_';
        });
}

class c_ps1_ir_emitter
{
public:
    c_ps1_ir_emitter(const s_r3000a_ir_module& module,
                     const std::string& symbol, std::string& output)
        : m_module(module), m_symbol(symbol), m_output(output)
    {
        m_size = static_cast<uint32_t>(module.m_text.size());
    }

    void emit()
    {
        line("; PS1 R3000A instruction IR.");
        line("; Unsupported instructions return 2 with the architectural PC unchanged.");
        line("declare ptr @r3000a_ir_state(ptr)");
        line("declare i32 @r3000a_ir_read(ptr, i32, i32, i32, i32, ptr)");
        line("declare i32 @r3000a_ir_write(ptr, i32, i32, i32, i32, i32, i32)");
        line("declare i32 @r3000a_ir_raise_exception(ptr, i32, i32, i32)");
        line("declare i32 @r3000a_ir_check_interrupt(ptr, i32)");
        line("declare {i32, i1} @llvm.sadd.with.overflow.i32(i32, i32)");
        line("declare {i32, i1} @llvm.ssub.with.overflow.i32(i32, i32)");
        line("");
        line("define i32 @" + m_symbol + "(ptr %cpu, i32 %budget) {");
        line("entry:");
        line("  %state = call ptr @r3000a_ir_state(ptr %cpu)");
        line("  %countp = alloca i32, align 4");
        line("  %memout = alloca i32, align 4");
        line("  store i32 0, ptr %countp");
        const std::string no_state = label();
        const std::string no_work = label();
        const std::string start = label();
        const std::string is_null = temp();
        line("  " + is_null + " = icmp eq ptr %state, null");
        line("  br i1 " + is_null + ", label %" + no_state +
             ", label %" + no_work);
        line(no_state + ":");
        line("  ret i32 3");
        line(no_work + ":");
        const std::string budget_zero = temp();
        const std::string done = label();
        line("  " + budget_zero + " = icmp eq i32 %budget, 0");
        line("  br i1 " + budget_zero + ", label %" + done +
             ", label %" + start);
        line(done + ":");
        line("  ret i32 0");
        line(start + ":");
        line("  br label %dispatch");

        line("dispatch:");
        const std::string pc_ptr = state_ptr(offsetof(s_cpu_state, m_pc));
        const std::string pc_value = temp();
        line("  " + pc_value + " = load i32, ptr " + pc_ptr + ", align 4");
        const std::string interrupt_status = temp();
        const std::string has_interrupt = temp();
        const std::string execute_dispatch = label();
        const std::string interrupt_exit = label();
        line("  " + interrupt_status + " = call i32 @r3000a_ir_check_interrupt(ptr %cpu, i32 " + pc_value + ")");
        line("  " + has_interrupt + " = icmp ne i32 " + interrupt_status + ", 0");
        line("  br i1 " + has_interrupt + ", label %" + interrupt_exit +
             ", label %" + execute_dispatch);
        line(interrupt_exit + ":");
        line("  ret i32 " + interrupt_status);
        line(execute_dispatch + ":");
        std::string cases;
        for (uint32_t pc = m_module.m_base;
             pc < m_module.m_base + m_size; pc += 4u)
        {
            cases += "    i32 " + signed_constant(pc) + ", label %pc_" +
                     hex8(pc) + "\n";
        }
        line("  switch i32 " + pc_value + ", label %outside [");
        m_output += cases;
        line("  ]");
        line("outside:");
        line("  ret i32 4");

        for (uint32_t pc = m_module.m_base;
             pc < m_module.m_base + m_size; pc += 4u)
        {
            line("pc_" + hex8(pc) + ":");
            emit_instruction(pc, read_word(m_module, pc));
        }

        line("}");
    }

private:
    void line(const std::string& value)
    {
        m_output += value;
        m_output += '\n';
    }

    std::string temp()
    {
        return "%t" + std::to_string(m_counter++);
    }

    std::string label()
    {
        return "L" + std::to_string(m_counter++);
    }

    std::string state_ptr(std::size_t offset)
    {
        const std::string result = temp();
        line("  " + result + " = getelementptr i8, ptr %state, i64 " +
             std::to_string(offset));
        return result;
    }

    std::string load_gpr(uint32_t reg)
    {
        if (reg == 0u)
        {
            return "0";
        }
        const std::string address = state_ptr(
            offsetof(s_cpu_state, m_gpr) + reg * sizeof(uint32_t));
        const std::string value = temp();
        line("  " + value + " = load i32, ptr " + address + ", align 4");
        return value;
    }

    void store_gpr(uint32_t reg, const std::string& value)
    {
        if (reg != 0u)
        {
            const std::string address = state_ptr(
                offsetof(s_cpu_state, m_gpr) + reg * sizeof(uint32_t));
            line("  store i32 " + value + ", ptr " + address + ", align 4");
        }
    }

    void commit_older_load()
    {
        const std::size_t base = offsetof(s_cpu_state, m_load_delay);
        const std::string valid_ptr = state_ptr(
            base + offsetof(s_delayed_gpr_write, m_valid));
        const std::string valid_byte = temp();
        const std::string valid = temp();
        const std::string commit = label();
        const std::string skip = label();
        line("  " + valid_byte + " = load i8, ptr " + valid_ptr + ", align 1");
        line("  " + valid + " = icmp ne i8 " + valid_byte + ", 0");
        line("  br i1 " + valid + ", label %" + commit + ", label %" + skip);
        line(commit + ":");
        const std::string reg_ptr = state_ptr(
            base + offsetof(s_delayed_gpr_write, m_register));
        const std::string reg8 = temp();
        const std::string reg64 = temp();
        const std::string gpr_base = state_ptr(offsetof(s_cpu_state, m_gpr));
        const std::string target_ptr = temp();
        const std::string load_value_ptr = state_ptr(
            base + offsetof(s_delayed_gpr_write, m_value));
        const std::string load_value = temp();
        line("  " + reg8 + " = load i8, ptr " + reg_ptr + ", align 1");
        line("  " + reg64 + " = zext i8 " + reg8 + " to i64");
        line("  " + target_ptr + " = getelementptr i32, ptr " + gpr_base +
             ", i64 " + reg64);
        line("  " + load_value + " = load i32, ptr " + load_value_ptr +
             ", align 4");
        line("  store i32 " + load_value + ", ptr " + target_ptr +
             ", align 4");
        line("  br label %" + skip);
        line(skip + ":");
        line("  store i8 0, ptr " + valid_ptr + ", align 1");
    }

    void stage_load(uint32_t reg, const std::string& value)
    {
        if (reg == 0u)
        {
            return;
        }
        const std::size_t base = offsetof(s_cpu_state, m_load_delay);
        const std::string value_ptr = state_ptr(
            base + offsetof(s_delayed_gpr_write, m_value));
        const std::string reg_ptr = state_ptr(
            base + offsetof(s_delayed_gpr_write, m_register));
        const std::string valid_ptr = state_ptr(
            base + offsetof(s_delayed_gpr_write, m_valid));
        line("  store i32 " + value + ", ptr " + value_ptr + ", align 4");
        line("  store i8 " + std::to_string(reg) + ", ptr " + reg_ptr +
             ", align 1");
        line("  store i8 1, ptr " + valid_ptr + ", align 1");
    }

    void enforce_zero_register()
    {
        const std::string zero_ptr = state_ptr(offsetof(s_cpu_state, m_gpr));
        line("  store i32 0, ptr " + zero_ptr + ", align 4");
    }

    void finish_instruction(uint32_t pc)
    {
        const std::string delay_ptr = state_ptr(
            offsetof(s_cpu_state, m_in_delay_slot));
        const std::string delay_byte = temp();
        const std::string in_delay = temp();
        const std::string delay_label = label();
        const std::string sequential_label = label();
        const std::string joined_label = label();
        line("  " + delay_byte + " = load i8, ptr " + delay_ptr + ", align 1");
        line("  " + in_delay + " = icmp ne i8 " + delay_byte + ", 0");
        line("  br i1 " + in_delay + ", label %" + delay_label +
             ", label %" + sequential_label);
        line(delay_label + ":");
        const std::string next_ptr = state_ptr(offsetof(s_cpu_state, m_next_pc));
        const std::string next_value = temp();
        const std::string next_plus_four = temp();
        const std::string current_ptr = state_ptr(offsetof(s_cpu_state, m_pc));
        line("  " + next_value + " = load i32, ptr " + next_ptr + ", align 4");
        line("  " + next_plus_four + " = add i32 " + next_value + ", 4");
        line("  store i32 " + next_value + ", ptr " + current_ptr + ", align 4");
        line("  store i32 " + next_plus_four + ", ptr " + next_ptr + ", align 4");
        line("  store i8 0, ptr " + delay_ptr + ", align 1");
        line("  br label %" + joined_label);
        line(sequential_label + ":");
        const std::string sequential_next = temp();
        const std::string pc_plus_eight = temp();
        line("  " + sequential_next + " = load i32, ptr " + next_ptr + ", align 4");
        line("  " + pc_plus_eight + " = add i32 " + signed_constant(pc) + ", 8");
        line("  store i32 " + sequential_next + ", ptr " + current_ptr + ", align 4");
        line("  store i32 " + pc_plus_eight + ", ptr " + next_ptr + ", align 4");
        line("  br label %" + joined_label);
        line(joined_label + ":");
        const std::string branch_ptr = state_ptr(offsetof(s_cpu_state, m_branch_pc));
        const std::string taken_ptr = state_ptr(offsetof(s_cpu_state, m_branch_taken));
        line("  store i32 0, ptr " + branch_ptr + ", align 4");
        line("  store i8 0, ptr " + taken_ptr + ", align 1");
        count_and_dispatch();
    }

    void count_and_dispatch()
    {
        const std::string old_count = temp();
        const std::string new_count = temp();
        const std::string at_budget = temp();
        const std::string done = label();
        const std::string again = label();
        line("  " + old_count + " = load i32, ptr %countp, align 4");
        line("  " + new_count + " = add i32 " + old_count + ", 1");
        line("  store i32 " + new_count + ", ptr %countp, align 4");
        line("  " + at_budget + " = icmp uge i32 " + new_count + ", %budget");
        line("  br i1 " + at_budget + ", label %" + done + ", label %" + again);
        line(done + ":");
        line("  ret i32 0");
        line(again + ":");
        line("  br label %dispatch");
    }

    void retire_and_finish(uint32_t pc, int destination,
                           const std::string& value,
                           bool delayed_load = false)
    {
        commit_older_load();
        if (destination >= 0)
        {
            store_gpr(static_cast<uint32_t>(destination), value);
        }
        if (delayed_load)
        {
            stage_load(static_cast<uint32_t>(destination), value);
        }
        enforce_zero_register();
        finish_instruction(pc);
    }

    void schedule_branch(uint32_t pc, const std::string& taken,
                         const std::string& target, int link_register = -1)
    {
        commit_older_load();
        if (link_register >= 0)
        {
            store_gpr(static_cast<uint32_t>(link_register),
                      signed_constant(pc + 8u));
        }
        enforce_zero_register();
        const std::string pc_ptr = state_ptr(offsetof(s_cpu_state, m_pc));
        const std::string next_ptr = state_ptr(offsetof(s_cpu_state, m_next_pc));
        const std::string branch_ptr = state_ptr(offsetof(s_cpu_state, m_branch_pc));
        const std::string delay_ptr = state_ptr(offsetof(s_cpu_state, m_in_delay_slot));
        const std::string taken_ptr = state_ptr(offsetof(s_cpu_state, m_branch_taken));
        const std::string fallthrough = signed_constant(pc + 8u);
        const std::string next_value = temp();
        const std::string taken8 = temp();
        line("  " + next_value + " = select i1 " + taken + ", i32 " +
             target + ", i32 " + fallthrough);
        line("  " + taken8 + " = zext i1 " + taken + " to i8");
        line("  store i32 " + signed_constant(pc + 4u) + ", ptr " + pc_ptr +
             ", align 4");
        line("  store i32 " + next_value + ", ptr " + next_ptr + ", align 4");
        line("  store i32 " + signed_constant(pc) + ", ptr " + branch_ptr +
             ", align 4");
        line("  store i8 1, ptr " + delay_ptr + ", align 1");
        line("  store i8 " + taken8 + ", ptr " + taken_ptr + ", align 1");
        count_and_dispatch();
    }

    void fallback()
    {
        line("  ret i32 2");
    }

    void emit_bus_read(uint32_t pc, uint32_t opcode,
                       const std::string& address, uint32_t width)
    {
        const std::string status = temp();
        const std::string ok = temp();
        const std::string success = label();
        const std::string failure = label();
        line("  " + status + " = call i32 @r3000a_ir_read(ptr %cpu, i32 " +
             signed_constant(pc) + ", i32 " + signed_constant(opcode) +
             ", i32 " + address + ", i32 " + std::to_string(width) +
             ", ptr %memout)");
        line("  " + ok + " = icmp eq i32 " + status + ", 0");
        line("  br i1 " + ok + ", label %" + success + ", label %" + failure);
        line(failure + ":");
        line("  ret i32 " + status);
        line(success + ":");
    }

    void emit_bus_write(uint32_t pc, uint32_t opcode,
                        const std::string& address, uint32_t width,
                        const std::string& value, const std::string& mask)
    {
        const std::string status = temp();
        const std::string ok = temp();
        const std::string success = label();
        const std::string failure = label();
        line("  " + status + " = call i32 @r3000a_ir_write(ptr %cpu, i32 " +
             signed_constant(pc) + ", i32 " + signed_constant(opcode) +
             ", i32 " + address + ", i32 " + std::to_string(width) +
             ", i32 " + value + ", i32 " + mask + ")");
        line("  " + ok + " = icmp eq i32 " + status + ", 0");
        line("  br i1 " + ok + ", label %" + success + ", label %" + failure);
        line(failure + ":");
        line("  ret i32 " + status);
        line(success + ":");
    }

    void emit_load(uint32_t pc, uint32_t opcode, const s_fields& f,
                   const std::string& base, const std::string& rt)
    {
        const std::string address = temp();
        line("  " + address + " = add i32 " + base + ", " +
             std::to_string(f.m_signed_immediate));
        uint32_t width = 4u;
        std::string aligned_address = address;
        if (f.m_op == 0x22u || f.m_op == 0x26u)
        {
            aligned_address = temp();
            line("  " + aligned_address + " = and i32 " + address + ", -4");
            width = 4u;
        }
        else if (f.m_op == 0x20u || f.m_op == 0x24u)
        {
            width = 1u;
        }
        else if (f.m_op == 0x21u || f.m_op == 0x25u)
        {
            width = 2u;
        }
        emit_bus_read(pc, opcode, aligned_address, width);
        const std::string raw = temp();
        line("  " + raw + " = load i32, ptr %memout, align 4");
        std::string loaded = raw;
        if (f.m_op == 0x20u)
        {
            loaded = temp();
            const std::string narrow = temp();
            line("  " + narrow + " = trunc i32 " + raw + " to i8");
            line("  " + loaded + " = sext i8 " + narrow + " to i32");
        }
        else if (f.m_op == 0x24u)
        {
            loaded = temp();
            line("  " + loaded + " = and i32 " + raw + ", 255");
        }
        else if (f.m_op == 0x21u)
        {
            loaded = temp();
            const std::string narrow = temp();
            line("  " + narrow + " = trunc i32 " + raw + " to i16");
            line("  " + loaded + " = sext i16 " + narrow + " to i32");
        }
        else if (f.m_op == 0x25u)
        {
            loaded = temp();
            line("  " + loaded + " = and i32 " + raw + ", 65535");
        }
        else if (f.m_op == 0x22u || f.m_op == 0x26u)
        {
            const std::string offset = temp();
            const std::string shift = temp();
            const std::string preserve = temp();
            const std::string pending_valid_ptr = state_ptr(
                offsetof(s_cpu_state, m_load_delay) +
                offsetof(s_delayed_gpr_write, m_valid));
            const std::string pending_reg_ptr = state_ptr(
                offsetof(s_cpu_state, m_load_delay) +
                offsetof(s_delayed_gpr_write, m_register));
            const std::string pending_val_ptr = state_ptr(
                offsetof(s_cpu_state, m_load_delay) +
                offsetof(s_delayed_gpr_write, m_value));
            const std::string valid8 = temp();
            const std::string reg8 = temp();
            const std::string valid = temp();
            const std::string same_reg = temp();
            const std::string use_pending = temp();
            const std::string pending_value = temp();
            const std::string merge_base = temp();
            const std::string offset_mask = temp();
            line("  " + offset + " = and i32 " + address + ", 3");
            line("  " + valid8 + " = load i8, ptr " + pending_valid_ptr +
                 ", align 1");
            line("  " + reg8 + " = load i8, ptr " + pending_reg_ptr + ", align 1");
            line("  " + valid + " = icmp ne i8 " + valid8 + ", 0");
            line("  " + same_reg + " = icmp eq i8 " + reg8 + ", " +
                 std::to_string(f.m_rt));
            line("  " + use_pending + " = and i1 " + valid + ", " + same_reg);
            line("  " + pending_value + " = load i32, ptr " + pending_val_ptr +
                 ", align 4");
            line("  " + merge_base + " = select i1 " + use_pending +
                 ", i32 " + pending_value + ", i32 " + rt);
            if (f.m_op == 0x22u)
            {
                const std::string byte_shift = temp();
                const std::string value_shift = temp();
                const std::string inverse = temp();
                const std::string preserved = temp();
                const std::string part = temp();
                const std::string merged = temp();
                line("  " + byte_shift + " = shl i32 " + offset + ", 3");
                line("  " + offset_mask + " = lshr i32 16777215, " + byte_shift);
                line("  " + preserved + " = and i32 " + merge_base + ", " +
                     offset_mask);
                line("  " + inverse + " = sub i32 24, " + byte_shift);
                line("  " + value_shift + " = shl i32 " + raw + ", " + inverse);
                line("  " + part + " = or i32 " + preserved + ", " + value_shift);
                line("  " + merged + " = and i32 " + part + ", -1");
                loaded = merged;
            }
            else
            {
                const std::string byte_shift = temp();
                const std::string preserved = temp();
                const std::string part = temp();
                const std::string merged = temp();
                line("  " + shift + " = sub i32 3, " + offset);
                line("  " + byte_shift + " = shl i32 " + shift + ", 3");
                line("  " + offset_mask + " = shl i32 -256, " + byte_shift);
                line("  " + preserved + " = and i32 " + merge_base + ", " +
                     offset_mask);
                const std::string right_shift = temp();
                line("  " + right_shift + " = shl i32 " + offset + ", 3");
                line("  " + part + " = lshr i32 " + raw + ", " + right_shift);
                line("  " + merged + " = or i32 " + preserved + ", " + part);
                loaded = merged;
            }
        }

        commit_older_load();
        stage_load(f.m_rt, loaded);
        enforce_zero_register();
        finish_instruction(pc);
    }

    void emit_store(uint32_t pc, uint32_t opcode, const s_fields& f,
                    const std::string& base, const std::string& rt)
    {
        const std::string address = temp();
        line("  " + address + " = add i32 " + base + ", " +
             std::to_string(f.m_signed_immediate));
        const std::string value = temp();
        std::string store_address = address;
        uint32_t width = 4u;
        std::string mask = "15";
        if (f.m_op == 0x28u)
        {
            width = 1u;
            line("  " + value + " = and i32 " + rt + ", 255");
            const std::string lane = temp();
            const std::string shift = temp();
            const std::string base_mask = temp();
            line("  " + lane + " = and i32 " + address + ", 3");
            line("  " + shift + " = shl i32 1, " + lane);
            line("  " + base_mask + " = and i32 " + shift + ", 15");
            mask = base_mask;
        }
        else if (f.m_op == 0x29u)
        {
            width = 2u;
            line("  " + value + " = and i32 " + rt + ", 65535");
            const std::string lane = temp();
            const std::string shift = temp();
            const std::string base_mask = temp();
            line("  " + lane + " = and i32 " + address + ", 2");
            line("  " + shift + " = shl i32 3, " + lane);
            line("  " + base_mask + " = and i32 " + shift + ", 15");
            mask = base_mask;
        }
        else if (f.m_op == 0x2au || f.m_op == 0x2eu)
        {
            width = 4u;
            store_address = temp();
            const std::string offset = temp();
            line("  " + store_address + " = and i32 " + address + ", -4");
            line("  " + offset + " = and i32 " + address + ", 3");
            if (f.m_op == 0x2au)
            {
                const std::string shift = temp();
                const std::string inverse = temp();
                const std::string byte_mask = temp();
                const std::string mask_value = temp();
                line("  " + shift + " = shl i32 " + offset + ", 3");
                line("  " + inverse + " = sub i32 24, " + shift);
                line("  " + value + " = lshr i32 " + rt + ", " + inverse);
                line("  " + byte_mask + " = add i32 " + offset + ", 1");
                line("  " + mask_value + " = shl i32 1, " + byte_mask);
                const std::string final_mask = temp();
                line("  " + final_mask + " = sub i32 " + mask_value + ", 1");
                mask = final_mask;
            }
            else
            {
                const std::string shift = temp();
                const std::string byte_mask = temp();
                const std::string shifted_mask = temp();
                line("  " + shift + " = shl i32 " + offset + ", 3");
                line("  " + value + " = shl i32 " + rt + ", " + shift);
                line("  " + byte_mask + " = shl i32 15, " + offset);
                line("  " + shifted_mask + " = and i32 " + byte_mask + ", 15");
                mask = shifted_mask;
            }
        }
        else
        {
            line("  " + value + " = add i32 " + rt + ", 0");
        }

        emit_bus_write(pc, opcode, store_address, width, value, mask);
        commit_older_load();
        enforce_zero_register();
        finish_instruction(pc);
    }

    void emit_branch_guard(const std::string& execute)
    {
        const std::string delay_ptr = state_ptr(
            offsetof(s_cpu_state, m_in_delay_slot));
        const std::string delay_byte = temp();
        const std::string in_delay = temp();
        const std::string fallback_label = label();
        line("  " + delay_byte + " = load i8, ptr " + delay_ptr + ", align 1");
        line("  " + in_delay + " = icmp ne i8 " + delay_byte + ", 0");
        line("  br i1 " + in_delay + ", label %" + fallback_label +
             ", label %" + execute);
        line(fallback_label + ":");
        fallback();
        line(execute + ":");
    }

    void emit_branch(uint32_t pc, uint32_t opcode, const s_fields& f)
    {
        const std::string execute = label();
        emit_branch_guard(execute);
        std::string taken = "true";
        std::string target = signed_constant(pc + 8u);
        int link = -1;
        if (f.m_op == 0u)
        {
            target = load_gpr(f.m_rs);
            if (f.m_function == 0x09u)
            {
                link = static_cast<int>(f.m_rd);
            }
        }
        else if (f.m_op == 2u || f.m_op == 3u)
        {
            const uint32_t address = ((pc + 4u) & 0xf0000000u) |
                                     ((opcode & 0x03ffffffu) << 2u);
            target = signed_constant(address);
            if (f.m_op == 3u)
            {
                link = 31;
            }
        }
        else
        {
            const std::string rs = load_gpr(f.m_rs);
            if (f.m_op == 1u)
            {
                const std::string condition = temp();
                const bool less_than = f.m_rt == 0u || f.m_rt == 0x10u;
                line("  " + condition + " = icmp " +
                     std::string(less_than ? "slt" : "sge") + " i32 " +
                     rs + ", 0");
                taken = condition;
                if (f.m_rt == 0x10u || f.m_rt == 0x11u)
                {
                    link = 31;
                }
            }
            else if (f.m_op == 4u || f.m_op == 5u)
            {
                const std::string rt = load_gpr(f.m_rt);
                const std::string condition = temp();
                line("  " + condition + " = icmp " +
                     std::string(f.m_op == 4u ? "eq" : "ne") + " i32 " +
                     rs + ", " + rt);
                taken = condition;
            }
            else
            {
                const std::string condition = temp();
                line("  " + condition + " = icmp " +
                     std::string(f.m_op == 6u ? "sle" : "sgt") +
                     " i32 " + rs + ", 0");
                taken = condition;
            }
            const uint32_t branch_target = pc + 4u +
                (static_cast<uint32_t>(f.m_signed_immediate) << 2u);
            target = signed_constant(branch_target);
        }
        schedule_branch(pc, taken, target, link);
    }

    void emit_overflow(uint32_t pc, uint32_t opcode,
                       const std::string& overflow)
    {
        const std::string raise = label();
        const std::string continue_label = label();
        line("  br i1 " + overflow + ", label %" + raise +
             ", label %" + continue_label);
        line(raise + ":");
        const std::string result = temp();
        line("  " + result + " = call i32 @r3000a_ir_raise_exception(ptr %cpu, i32 " +
             signed_constant(pc) + ", i32 " + signed_constant(opcode) +
             ", i32 12)");
        line("  ret i32 " + result);
        line(continue_label + ":");
    }

    void emit_instruction(uint32_t pc, uint32_t opcode)
    {
        const s_fields f = decode(opcode);
        if (is_control_transfer(f))
        {
            emit_branch(pc, opcode, f);
            return;
        }

        const std::string rs = load_gpr(f.m_rs);
        const std::string rt = load_gpr(f.m_rt);
        if (f.m_op == 0u)
        {
            const uint32_t fn = f.m_function;
            if (fn == 0x00u || fn == 0x02u || fn == 0x03u ||
                fn == 0x04u || fn == 0x06u || fn == 0x07u)
            {
                const std::string value = temp();
                if (fn == 0x00u || fn == 0x02u || fn == 0x03u)
                {
                    const char* operation = fn == 0x00u ? "shl" :
                                            fn == 0x02u ? "lshr" : "ashr";
                    line("  " + value + " = " + operation + " i32 " + rt +
                         ", " + std::to_string(f.m_sa));
                }
                else
                {
                    const std::string amount = temp();
                    line("  " + amount + " = and i32 " + rs + ", 31");
                    const char* operation = fn == 0x04u ? "shl" :
                                            fn == 0x06u ? "lshr" : "ashr";
                    line("  " + value + " = " + operation + " i32 " + rt +
                         ", " + amount);
                }
                retire_and_finish(pc, static_cast<int>(f.m_rd), value);
                return;
            }
            if (fn == 0x08u || fn == 0x09u)
            {
                emit_branch(pc, opcode, f);
                return;
            }
            if (fn == 0x10u || fn == 0x12u)
            {
                const std::size_t offset = fn == 0x10u
                    ? offsetof(s_cpu_state, m_hi) : offsetof(s_cpu_state, m_lo);
                const std::string ptr = state_ptr(offset);
                const std::string value = temp();
                line("  " + value + " = load i32, ptr " + ptr + ", align 4");
                retire_and_finish(pc, static_cast<int>(f.m_rd), value);
                return;
            }
            if (fn == 0x11u || fn == 0x13u)
            {
                commit_older_load();
                const std::size_t offset = fn == 0x11u
                    ? offsetof(s_cpu_state, m_hi) : offsetof(s_cpu_state, m_lo);
                const std::string ptr = state_ptr(offset);
                line("  store i32 " + rs + ", ptr " + ptr + ", align 4");
                enforce_zero_register();
                finish_instruction(pc);
                return;
            }
            if (fn == 0x18u || fn == 0x19u)
            {
                const std::string left = temp();
                const std::string right = temp();
                const std::string product = temp();
                const std::string lo = temp();
                const std::string upper = temp();
                const std::string hi = temp();
                const bool signed_multiply = fn == 0x18u;
                line("  " + left + " = " + std::string(signed_multiply ? "sext" : "zext") +
                     " i32 " + rs + " to i64");
                line("  " + right + " = " + std::string(signed_multiply ? "sext" : "zext") +
                     " i32 " + rt + " to i64");
                line("  " + product + " = mul i64 " + left + ", " + right);
                line("  " + lo + " = trunc i64 " + product + " to i32");
                line("  " + upper + " = lshr i64 " + product + ", 32");
                line("  " + hi + " = trunc i64 " + upper + " to i32");
                commit_older_load();
                const std::string hi_ptr = state_ptr(offsetof(s_cpu_state, m_hi));
                const std::string lo_ptr = state_ptr(offsetof(s_cpu_state, m_lo));
                line("  store i32 " + hi + ", ptr " + hi_ptr + ", align 4");
                line("  store i32 " + lo + ", ptr " + lo_ptr + ", align 4");
                enforce_zero_register();
                finish_instruction(pc);
                return;
            }
            if (fn == 0x20u || fn == 0x22u)
            {
                const std::string pair = temp();
                const std::string value = temp();
                const std::string overflow = temp();
                const char* intrinsic = fn == 0x20u
                    ? "llvm.sadd.with.overflow.i32"
                    : "llvm.ssub.with.overflow.i32";
                line("  " + pair + " = call {i32, i1} @" + intrinsic +
                     "(i32 " + rs + ", i32 " + rt + ")");
                line("  " + value + " = extractvalue {i32, i1} " + pair + ", 0");
                line("  " + overflow + " = extractvalue {i32, i1} " + pair + ", 1");
                emit_overflow(pc, opcode, overflow);
                retire_and_finish(pc, static_cast<int>(f.m_rd), value);
                return;
            }
            std::string value;
            const std::string result = temp();
            switch (fn)
            {
            case 0x21u: line("  " + result + " = add i32 " + rs + ", " + rt); break;
            case 0x23u: line("  " + result + " = sub i32 " + rs + ", " + rt); break;
            case 0x24u: line("  " + result + " = and i32 " + rs + ", " + rt); break;
            case 0x25u: line("  " + result + " = or i32 " + rs + ", " + rt); break;
            case 0x26u: line("  " + result + " = xor i32 " + rs + ", " + rt); break;
            case 0x27u:
            {
                const std::string combined = temp();
                line("  " + combined + " = or i32 " + rs + ", " + rt);
                line("  " + result + " = xor i32 " + combined + ", -1");
                break;
            }
            case 0x2au:
            case 0x2bu:
            {
                const std::string compare = temp();
                line("  " + compare + " = icmp " +
                     std::string(fn == 0x2au ? "slt" : "ult") + " i32 " +
                     rs + ", " + rt);
                line("  " + result + " = zext i1 " + compare + " to i32");
                break;
            }
            default:
                fallback();
                return;
            }
            value = result;
            retire_and_finish(pc, static_cast<int>(f.m_rd), value);
            return;
        }

        if (f.m_op >= 8u && f.m_op <= 0x0fu)
        {
            const std::string result = temp();
            switch (f.m_op)
            {
            case 0x08u:
            {
                const std::string pair = temp();
                const std::string value = temp();
                const std::string overflow = temp();
                line("  " + pair + " = call {i32, i1} @llvm.sadd.with.overflow.i32(i32 " +
                     rs + ", i32 " + std::to_string(f.m_signed_immediate) + ")");
                line("  " + value + " = extractvalue {i32, i1} " + pair + ", 0");
                line("  " + overflow + " = extractvalue {i32, i1} " + pair + ", 1");
                emit_overflow(pc, opcode, overflow);
                retire_and_finish(pc, static_cast<int>(f.m_rt), value);
                return;
            }
            case 0x09u:
                line("  " + result + " = add i32 " + rs + ", " +
                     std::to_string(f.m_signed_immediate));
                break;
            case 0x0au:
            case 0x0bu:
            {
                const std::string compare = temp();
                line("  " + compare + " = icmp " +
                     std::string(f.m_op == 0x0au ? "slt" : "ult") +
                     " i32 " + rs + ", " +
                     std::to_string(f.m_signed_immediate));
                line("  " + result + " = zext i1 " + compare + " to i32");
                break;
            }
            case 0x0cu:
                line("  " + result + " = and i32 " + rs + ", " +
                     std::to_string(f.m_immediate));
                break;
            case 0x0du:
                line("  " + result + " = or i32 " + rs + ", " +
                     std::to_string(f.m_immediate));
                break;
            case 0x0eu:
                line("  " + result + " = xor i32 " + rs + ", " +
                     std::to_string(f.m_immediate));
                break;
            case 0x0fu:
                line("  " + result + " = shl i32 " +
                     std::to_string(f.m_immediate) + ", 16");
                break;
            default:
                fallback();
                return;
            }
            retire_and_finish(pc, static_cast<int>(f.m_rt), result);
            return;
        }

        if (f.m_op == 0x20u || f.m_op == 0x21u || f.m_op == 0x22u ||
            f.m_op == 0x23u || f.m_op == 0x24u || f.m_op == 0x25u ||
            f.m_op == 0x26u)
        {
            emit_load(pc, opcode, f, rs, rt);
            return;
        }
        if (f.m_op == 0x28u || f.m_op == 0x29u || f.m_op == 0x2au ||
            f.m_op == 0x2bu || f.m_op == 0x2eu)
        {
            emit_store(pc, opcode, f, rs, rt);
            return;
        }

        fallback();
    }

    const s_r3000a_ir_module& m_module;
    const std::string& m_symbol;
    std::string& m_output;
    uint32_t m_size = 0u;
    uint64_t m_counter = 0u;
};
}

bool r3000a_generate_ps1_ir(const s_r3000a_ir_module& module,
                            const std::string& symbol, std::string* output)
{
    static_assert(std::is_standard_layout_v<s_cpu_state>);
    if (output == nullptr || !valid_symbol(symbol) || module.m_text.empty() ||
        (module.m_base & 3u) != 0u || (module.m_text.size() & 3u) != 0u ||
        static_cast<uint64_t>(module.m_base) + module.m_text.size() >
            static_cast<uint64_t>(UINT32_MAX))
    {
        return false;
    }

    std::string generated;
    generated.reserve(module.m_text.size() * 384u);
    c_ps1_ir_emitter emitter(module, symbol, generated);
    emitter.emit();
    *output = std::move(generated);
    return true;
}
}
