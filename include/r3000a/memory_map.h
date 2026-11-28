#pragma once

#include "r3000a/cpu.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace r3000a
{
struct s_memory_backing
{
    // Use 2 MiB for the retail RAM mirror, or 8 MiB for expanded backing.
    std::span<uint8_t> m_ram{};
    // The mapped scratchpad is exactly 1 KiB.
    std::span<uint8_t> m_scratchpad{};
    // A typical BIOS is 512 KiB; larger images up to 4 MiB are accepted.
    std::span<const uint8_t> m_bios{};
    void* m_device_context = nullptr;
    t_bus_read m_device_read = nullptr;
    t_bus_write m_device_write = nullptr;
};

class c_memory_map
{
public:
    static constexpr std::size_t k_ram_minimum_size = 2u * 1024u * 1024u;
    static constexpr std::size_t k_ram_mirrored_size = 8u * 1024u * 1024u;
    static constexpr std::size_t k_scratchpad_size = 1024u;
    static constexpr std::size_t k_bios_maximum_size = 4u * 1024u * 1024u;
    static constexpr std::size_t k_icache_line_size = 16u;
    static constexpr std::size_t k_icache_line_count = 256u;

    explicit c_memory_map(const s_memory_backing& backing);
    c_memory_map(const c_memory_map&) = delete;
    c_memory_map& operator=(const c_memory_map&) = delete;
    c_memory_map(c_memory_map&&) = delete;
    c_memory_map& operator=(c_memory_map&&) = delete;

    // The returned bus context points to this object; keep it alive.
    s_bus bus();
    // Writes do not invalidate cached instructions. Call this when PS1
    // cache-control behavior requests an I-cache flush.
    void clear_instruction_cache();

private:
    struct s_address
    {
        uint32_t m_physical = 0u;
        bool m_cached = false;
        bool m_kseg1 = false;
        bool m_cache_control = false;
    };

    struct s_icache_line
    {
        uint8_t m_bytes[k_icache_line_size]{};
        uint32_t m_tag = 0u;
        bool m_valid = false;
    };

    static e_bus_result read_thunk(void* context, uint32_t address,
                                   uint8_t width, uint32_t* value);
    static e_bus_result write_thunk(void* context, uint32_t address,
                                    uint8_t width, uint32_t value,
                                    uint8_t byte_enable);
    static e_bus_result fetch_thunk(void* context, uint32_t address,
                                    uint8_t width, uint32_t* value);

    e_bus_result read(uint32_t address, uint8_t width, uint32_t* value);
    e_bus_result write(uint32_t address, uint8_t width, uint32_t value,
                       uint8_t byte_enable);
    e_bus_result fetch(uint32_t address, uint8_t width, uint32_t* value);

    bool translate(uint32_t address, s_address* translated) const;
    e_bus_result read_physical(uint32_t address, uint8_t width,
                               uint32_t* value);
    e_bus_result read_physical_byte(uint32_t address, uint8_t* value);
    e_bus_result write_physical_byte(uint32_t address, uint8_t value);
    e_bus_result write_physical(uint32_t address, uint8_t width,
                                uint32_t value, uint8_t byte_enable);
    bool is_ram_address(uint32_t address) const;
    bool is_scratchpad_address(uint32_t address) const;
    bool is_bios_address(uint32_t address) const;
    bool is_device_address(uint32_t address) const;

    s_memory_backing m_backing;
    std::array<s_icache_line, k_icache_line_count> m_icache{};
};
}
