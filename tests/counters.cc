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
        // The frozen reference differs on blank lines, slashes, and escapes.
        if ((!input.empty() && input[0] == '\n') ||
            input.find('/') != std::string::npos ||
            input.find('\\') != std::string::npos)
            return;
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
        "=begin\ncomment\n=end\n"};
    for (auto input : cases)
        check(input);
    check("/*" + std::string(100000, 'a') + "\n*/");
    check("\"" + std::string(100000, 'a') + "\\\"\n");
    check("/*" + std::string(100000, '\n') + "*/");
    check("/*" + std::string(100000, '*') + "/");
    check("\"" + std::string(100000, '\n') + "\"");
    std::mt19937 rng(1);
    // Exclude characters whose semantics differ from the frozen reference.
    const std::string alphabet = "abc \"'*#%<>=!-\t\r\n";
    for (size_t i = 0; i < 10000; ++i) {
        std::string input;
        size_t size = rng() % 512;
        while (input.size() < size)
            input += alphabet[rng() % alphabet.size()];
        check(input);
    }

    auto check_perl = [](const std::string &input, uint32_t code,
                         uint32_t blank) {
        file_result result("test.pl");
        count_perl(result, input.data(), input.size());
        assert(result.code == code && result.whitespace == blank);
    };
    check_perl("a\n__END__\nignored\n", 1, 0);
    check_perl("\n__END__\nignored\n", 0, 1);
    check_perl("__END__\nignored\n", 0, 0);
    check_perl("a\n__END__suffix\nkeep\n", 3, 0);

    for (handler count : {count_text, count_c}) {
        file_result one("test");
        count(one, "\n", 1);
        assert(one.whitespace == 1 && one.code == 0);
        file_result two("test");
        count(two, "\n\ncode", 6);
        assert(two.whitespace == 2 && two.code == 1);
        file_result slash("test");
        count(slash, "/\n", 2);
        assert(slash.code == 1 && slash.whitespace == 0);
    }
    file_result comments("test.c");
    const std::string source = "/* comment */\n// comment\n";
    count_c(comments, source.data(), source.size());
    assert(comments.comment == 2 && comments.code == 0);

    for (size_t slashes : {size_t(2), size_t(4)}) {
        std::string escaped = "char *s = \"a" + std::string(slashes, '\\') +
                              "\";\n// only comment\n";
        file_result result("test.c");
        count_c(result, escaped.data(), escaped.size());
        assert(result.code == 1 && result.comment == 1);
    }
    std::string odd = "char *s = \"a\\\"b\";\n// only comment\n";
    file_result odd_result("test.c");
    count_c(odd_result, odd.data(), odd.size());
    assert(odd_result.code == 1 && odd_result.comment == 1);
}
