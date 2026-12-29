#pragma once
// Finds the uses of a function in C++ source text: comments, strings and character literals are left
// out, so a call with spaces, a line break or a comment before its bracket is found like any other.
// Standard library only; tests/test_call_scan.cpp.
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace call_scan
{
inline bool identifier(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// The same text with comments and literals blanked; line breaks stay where they are.
inline std::string codeOnly(std::string_view text)
{
    std::string out(text);
    const auto blank = [&](std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to && i < out.size(); ++i)
            if (out[i] != '\n')
                out[i] = ' ';
    };
    for (std::size_t i = 0; i < text.size();)
    {
        const char c = text[i];
        const std::string_view rest = text.substr(i);
        std::size_t end = i;
        if (rest.starts_with("//"))
        {
            // A backslash before the line break continues the comment.
            for (end = i; end < text.size() && (text[end] != '\n' || text[end - 1] == '\\' ||
                              (text[end - 1] == '\r' && text[end - 2] == '\\')); ++end)
                ;
        }
        else if (rest.starts_with("/*"))
        {
            const auto close = text.find("*/", i + 2);
            end = close == std::string_view::npos ? text.size() : close + 2;
        }
        else if (rest.starts_with("R\"") && (i == 0 || !identifier(text[i - 1]) || text[i - 1] == 'L' || text[i - 1] == '8'))
        {
            const auto open = text.find('(', i);
            const std::string close = open == std::string_view::npos ? std::string() :
                ")" + std::string(text.substr(i + 2, open - i - 2)) + "\"";
            const auto at = close.empty() ? open : text.find(close, open);
            end = at == std::string_view::npos ? text.size() : at + close.size();
        }
        else if (c == '"' || (c == '\'' && (i == 0 || !identifier(text[i - 1]) || text[i - 1] == 'L')))
        {
            for (end = i + 1; end < text.size() && text[end] != c && text[end] != '\n'; ++end)
                if (text[end] == '\\')
                    ++end;
            ++end;
        }
        if (end == i)
        {
            ++i;
            continue;
        }
        blank(i, end);
        i = end;
    }
    return out;
}

// The lines, counted from 1, where `code` (from codeOnly) uses the name. A name with "::" may be
// written with spaces around it. Any use counts, a call or the function's address.
inline std::vector<unsigned> uses(std::string_view code, std::string_view name)
{
    std::vector<unsigned> out;
    unsigned line = 1;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    for (std::size_t i = 0; i < code.size(); ++i)
    {
        if (code[i] == '\n')
            ++line;
        if (code[i] != name.front() || (i > 0 && identifier(code[i - 1])))
            continue;
        std::size_t at = i, k = 0;
        for (; k < name.size(); ++k, ++at)
        {
            if (name[k] == ':' || (k > 0 && name[k - 1] == ':'))
                while (at < code.size() && space(code[at]) && !(name[k] == ':' && name[k - 1] == ':'))
                    ++at;
            if (at >= code.size() || code[at] != name[k])
                break;
        }
        if (k == name.size() && (at >= code.size() || !identifier(code[at])))
            out.push_back(line);
    }
    return out;
}
} // namespace call_scan
