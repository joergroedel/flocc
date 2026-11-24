// SPDX-License-Identifier: GPL-2.0+
#include "counters.h"
#include <cassert>
#include <random>
#include "reference_counter.h"

int main()
{
    using handler = void (*)(file_result &, const char *, size_t);
    handler optimized[] = {count_c, count_asm, count_python, count_perl,
        count_xml, count_shell, count_latex, count_text, count_asn1,
        count_rust, count_css, count_ruby};
    handler baseline[] = {reference::count_c, reference::count_asm,
        reference::count_python, reference::count_perl, reference::count_xml,
        reference::count_shell, reference::count_latex, reference::count_text,
        reference::count_asn1, reference::count_rust, reference::count_css,
        reference::count_ruby};
    auto check = [&](const std::string &input) {
        for (size_t i = 0; i < sizeof(optimized) / sizeof(*optimized); ++i) {
            file_result a("test"), b("test");
            optimized[i](a, input.data(), input.size());
            baseline[i](b, input.data(), input.size());
            assert(a.code == b.code && a.comment == b.comment &&
                   a.whitespace == b.whitespace);
        }
    };
    const char *cases[] = {"", "\n", "\n\n", "a", "a\n", "/", "/*",
        "/* long comment */\nint a;", "\"escaped\\\" string\"\n",
        "'''\n\"\"\"comment\n\"\"\"\n", "<!--comment\n-->\n",
        "=begin\ncomment\n=end\n", "x\n__END__\ndata\n"};
    for (auto input : cases)
        check(input);
    check("/*" + std::string(100000, 'a') + "\n*/");
    check("\"" + std::string(100000, 'a') + "\\\"\n");
    check("/*" + std::string(100000, '\n') + "*/");
    check("/*" + std::string(100000, '*') + "/");
    check("\"" + std::string(100000, '\n') + "\"");
    std::mt19937 rng(1);
    const std::string alphabet = "abc /\\\"'*#%<>=!-\t\r\n";
    for (size_t i = 0; i < 10000; ++i) {
        std::string input;
        size_t size = rng() % 512;
        while (input.size() < size)
            input += alphabet[rng() % alphabet.size()];
        check(input);
    }
}
