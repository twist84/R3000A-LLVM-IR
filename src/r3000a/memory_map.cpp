#include "r3000a/memory_map.h"

namespace r3000a
{
namespace
{
bool valid_width(uint8_t width)
{
    return width == 1u || width == 2u || width == 4u;
}

uint32_t assemble_little_endian(const uint8_t* bytes, uint8_t width)
{
    uint32_t value = 0u;
    for (uint8_t index = 0u; index < width; ++index)
    {
        value |= static_cast<uint32_t>(bytes[index]) << (index * 8u);
    }
    return value;
}

void disassemble_little_endian(uint32_t value, uint8_t width,
                               uint8_t* bytes)
{
    for (uint8_t index = 0u; index < width; ++index)
    {
        bytes[index] = static_cast<uint8_t>(value >> (index * 8u));
    }
}
}

c_memory_map::c_memory_map(const s_memory_backing& backing)
    : m_backing(backing)
{
}

s_bus c_memory_map::bus()
{
    return {
        this,
        &c_memory_map::read_thunk,
        &c_memory_map::write_thunk,
        &c_memory_map::fetch_thunk
    };
}

void c_memory_map::clear_instruction_cache()
{
    for (s_icache_line& line : m_icache)
    {
        line.m_valid = false;
        line.m_tag = 0u;
    }
}

e_bus_result c_memory_map::read_thunk(void* context, uint32_t address,
                                      uint8_t width, uint32_t* value)
{
    return static_cast<c_memory_map*>(context)->read(address, width, value);
}

e_bus_result c_memory_map::write_thunk(void* context, uint32_t address,
                                       uint8_t width, uint32_t value,
                                       uint8_t byte_enable)
{
    return static_cast<c_memory_map*>(context)->write(
        address, width, value, byte_enable);
}

e_bus_result c_memory_map::fetch_thunk(void* context, uint32_t address,
                                       uint8_t width, uint32_t* value)
{
    return static_cast<c_memory_map*>(context)->fetch(address, width, value);
}

bool c_memory_map::translate(uint32_t address, s_address* translated) const
{
    if (address < 0x20000000u)
    {
        *translated = {address, true, false, false};
        return true;
    }
    if (address >= 0x80000000u && address < 0xa0000000u)
    {
        *translated = {address & 0x1fffffffu, true, false, false};
        return true;
    }
    if (address >= 0xa0000000u && address < 0xc0000000u)
    {
        *translated = {address & 0x1fffffffu, false, true, false};
        return true;
    }
    if (address >= 0xfffe0000u && address < 0xfffe0200u)
    {
        *translated = {address, false, false, true};
        return true;
    }

    return false;
}

bool c_memory_map::is_ram_address(uint32_t address) const
{
    const std::size_t ram_size = m_backing.m_ram.size();
    return address < k_ram_mirrored_size &&
           (ram_size == k_ram_minimum_size ||
            ram_size == k_ram_mirrored_size);
}

bool c_memory_map::is_scratchpad_address(uint32_t address) const
{
    return address >= 0x1f800000u &&
           address < 0x1f800000u + k_scratchpad_size &&
           m_backing.m_scratchpad.size() == k_scratchpad_size;
}

bool c_memory_map::is_bios_address(uint32_t address) const
{
    return address >= 0x1fc00000u &&
           address < 0x1fc00000u + m_backing.m_bios.size() &&
           !m_backing.m_bios.empty() &&
           m_backing.m_bios.size() <= k_bios_maximum_size;
}

bool c_memory_map::is_device_address(uint32_t address) const
{
    return (address >= 0x1f000000u && address < 0x1f800000u) ||
           (address >= 0x1f801000u && address < 0x1fc00000u);
}

e_bus_result c_memory_map::read_physical_byte(uint32_t address,
                                              uint8_t* value)
{
    if (is_ram_address(address))
    {
        const std::size_t index = address % m_backing.m_ram.size();
        *value = m_backing.m_ram[index];
        return e_bus_result::ok;
    }
    if (is_scratchpad_address(address))
    {
        *value = m_backing.m_scratchpad[address - 0x1f800000u];
        return e_bus_result::ok;
    }
    if (is_bios_address(address))
    {
        *value = m_backing.m_bios[address - 0x1fc00000u];
        return e_bus_result::ok;
    }
    if (is_device_address(address) && m_backing.m_device_read != nullptr)
    {
        uint32_t result = 0u;
        const e_bus_result bus_result = m_backing.m_device_read(
            m_backing.m_device_context, address, 1u, &result);
        *value = static_cast<uint8_t>(result);
        return bus_result;
    }
    return e_bus_result::bus_error;
}

e_bus_result c_memory_map::read_physical(uint32_t address, uint8_t width,
                                         uint32_t* value)
{
    if (is_device_address(address))
    {
        if (m_backing.m_device_read == nullptr)
        {
            return e_bus_result::bus_error;
        }
        return m_backing.m_device_read(m_backing.m_device_context, address,
                                       width, value);
    }

    uint8_t bytes[4]{};
    for (uint8_t index = 0u; index < width; ++index)
    {
        const e_bus_result result =
            read_physical_byte(address + index, &bytes[index]);
        if (result != e_bus_result::ok)
        {
            return result;
        }
    }
    *value = assemble_little_endian(bytes, width);
    return e_bus_result::ok;
}

e_bus_result c_memory_map::write_physical_byte(uint32_t address,
                                               uint8_t value)
{
    if (is_ram_address(address))
    {
        const std::size_t index = address % m_backing.m_ram.size();
        m_backing.m_ram[index] = value;
        return e_bus_result::ok;
    }
    if (is_scratchpad_address(address))
    {
        m_backing.m_scratchpad[address - 0x1f800000u] = value;
        return e_bus_result::ok;
    }
    if (is_bios_address(address))
    {
        return e_bus_result::bus_error;
    }
    if (is_device_address(address) && m_backing.m_device_write != nullptr)
    {
        return m_backing.m_device_write(
            m_backing.m_device_context, address, 1u, value,
            static_cast<uint8_t>(1u << (address & 3u)));
    }
    return e_bus_result::bus_error;
}

e_bus_result c_memory_map::write_physical(uint32_t address, uint8_t width,
                                          uint32_t value,
                                          uint8_t byte_enable)
{
    if (is_device_address(address))
    {
        if (m_backing.m_device_write == nullptr)
        {
            return e_bus_result::bus_error;
        }
        return m_backing.m_device_write(m_backing.m_device_context, address,
                                        width, value, byte_enable);
    }
    if (is_bios_address(address))
    {
        return e_bus_result::bus_error;
    }

    uint8_t bytes[4]{};
    disassemble_little_endian(value, width, bytes);
    if (width < 4u)
    {
        for (uint8_t index = 0u; index < width; ++index)
        {
            const e_bus_result result =
                write_physical_byte(address + index, bytes[index]);
            if (result != e_bus_result::ok)
            {
                return result;
            }
        }
        return e_bus_result::ok;
    }

    for (uint8_t lane = 0u; lane < 4u; ++lane)
    {
        if ((byte_enable & (1u << lane)) == 0u)
        {
            continue;
        }
        const e_bus_result result =
            write_physical_byte(address + lane, bytes[lane]);
        if (result != e_bus_result::ok)
        {
            return result;
        }
    }
    return e_bus_result::ok;
}

e_bus_result c_memory_map::read(uint32_t address, uint8_t width,
                                uint32_t* value)
{
    if (value == nullptr || !valid_width(width) ||
        (width == 2u && (address & 1u) != 0u) ||
        (width == 4u && (address & 3u) != 0u))
    {
        return e_bus_result::address_error;
    }

    s_address translated{};
    if (!translate(address, &translated))
    {
        return e_bus_result::address_error;
    }
    if (translated.m_cache_control)
    {
        if (m_backing.m_device_read == nullptr)
        {
            return e_bus_result::bus_error;
        }
        return m_backing.m_device_read(m_backing.m_device_context, address,
                                       width, value);
    }
    if (translated.m_kseg1 && is_scratchpad_address(translated.m_physical))
    {
        return e_bus_result::bus_error;
    }
    return read_physical(translated.m_physical, width, value);
}

e_bus_result c_memory_map::write(uint32_t address, uint8_t width,
                                 uint32_t value, uint8_t byte_enable)
{
    if (!valid_width(width) ||
        (width == 2u && (address & 1u) != 0u) ||
        (width == 4u && (address & 3u) != 0u))
    {
        return e_bus_result::address_error;
    }

    s_address translated{};
    if (!translate(address, &translated))
    {
        return e_bus_result::address_error;
    }
    if (translated.m_cache_control)
    {
        if (m_backing.m_device_write == nullptr)
        {
            return e_bus_result::bus_error;
        }
        return m_backing.m_device_write(m_backing.m_device_context, address,
                                        width, value, byte_enable);
    }
    if (translated.m_kseg1 && is_scratchpad_address(translated.m_physical))
    {
        return e_bus_result::bus_error;
    }
    return write_physical(translated.m_physical, width, value, byte_enable);
}

e_bus_result c_memory_map::fetch(uint32_t address, uint8_t width,
                                 uint32_t* value)
{
    if (value == nullptr || width != 4u || (address & 3u) != 0u)
    {
        return e_bus_result::address_error;
    }

    s_address translated{};
    if (!translate(address, &translated))
    {
        return e_bus_result::address_error;
    }
    if (is_scratchpad_address(translated.m_physical))
    {
        return e_bus_result::bus_error;
    }
    if (is_device_address(translated.m_physical) ||
        (!is_ram_address(translated.m_physical) &&
         !is_bios_address(translated.m_physical)))
    {
        return read_physical(translated.m_physical, width, value);
    }
    if (!translated.m_cached)
    {
        return read_physical(translated.m_physical, width, value);
    }

    const uint32_t line_address =
        translated.m_physical & ~(static_cast<uint32_t>(k_icache_line_size) - 1u);
    const std::size_t line_index =
        (line_address / k_icache_line_size) % k_icache_line_count;
    const uint32_t tag = line_address & ~0x0fffu;
    s_icache_line& line = m_icache[line_index];
    if (!line.m_valid || line.m_tag != tag)
    {
        line.m_valid = false;
        for (std::size_t index = 0u; index < k_icache_line_size; ++index)
        {
            const e_bus_result result = read_physical_byte(
                line_address + static_cast<uint32_t>(index), &line.m_bytes[index]);
            if (result != e_bus_result::ok)
            {
                return result;
            }
        }
        line.m_tag = tag;
        line.m_valid = true;
    }

    const std::size_t offset = translated.m_physical & 0x0fu;
    *value = assemble_little_endian(&line.m_bytes[offset], width);
    return e_bus_result::ok;
}
}
