#include "r3000a/cpu_ir_generator.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
bool parse_base(const char* text, uint32_t* value)
{
    errno = 0;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text, &end, 0);
    if (errno != 0 || end == text || *end != '\\0' || parsed > 0xfffffffful)
    {
        return false;
    }

    *value = static_cast<uint32_t>(parsed);
    return true;
}
}

int main(int argc, char** argv)
{
    if (argc != 5)
    {
        std::fprintf(stderr,
            "usage: %s INPUT.bin BASE OUTPUT.ll SYMBOL\\n"
            "BASE accepts decimal or 0x-prefixed hexadecimal.\\n",
            argv[0]);
        return 2;
    }

    uint32_t base = 0u;
    const std::string symbol = argv[4];
    if (!parse_base(argv[2], &base) || (base & 3u) != 0u)
    {
        std::fprintf(stderr, "invalid base address or LLVM symbol\\n");
        return 2;
    }

    std::ifstream input(argv[1], std::ios::binary);
    if (!input)
    {
        std::fprintf(stderr, "cannot open input: %s\\n", argv[1]);
        return 1;
    }

    const std::vector<char> raw{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()};
    std::vector<uint8_t> bytes(raw.begin(), raw.end());
    if (bytes.empty() || (bytes.size() & 3u) != 0u ||
        static_cast<uint64_t>(base) + bytes.size() > 0xffffffffull)
    {
        std::fprintf(stderr,
            "input must be non-empty, word-aligned, and end below 0xffffffff\\n");
        return 1;
    }

    r3000a::s_r3000a_ir_module module;
    module.m_name = argv[1];
    module.m_base = base;
    module.m_text = std::move(bytes);

    std::string ir;
    if (!r3000a::r3000a_generate_ps1_ir(module, symbol, &ir))
    {
        std::fprintf(stderr, "cannot generate PS1 IR for this input or symbol\\n");
        return 1;
    }

    std::ofstream output(argv[3], std::ios::binary | std::ios::trunc);
    if (!output || !(output << ir))
    {
        std::fprintf(stderr, "cannot write output: %s\\n", argv[3]);
        return 1;
    }

    std::fprintf(stderr, "emitted PS1 IR for %zu bytes at 0x%08x to %s\\n",
        module.m_text.size(), module.m_base, argv[3]);
    return 0;
}
