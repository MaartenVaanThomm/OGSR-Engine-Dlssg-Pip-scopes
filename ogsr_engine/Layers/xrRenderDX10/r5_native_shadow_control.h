#pragma once
#include "../../Include/r5_diag_gate.h"

#if defined(OGSR_N7_SHADOW_CONTROLS)
// N7 M3 diagnostics by GPT-6.2 Sol (Codex).

#include <windows.h>

#include <cstdint>
#include <limits>
#include <new>
#include <string>
#include <string_view>

namespace r5::native
{

struct ShadowControl
{
    enum class Kind { None, Static, Tree, Model, Matrix };

    Kind kind = Kind::None;
    std::uint32_t cascade = 0;
    std::uint32_t ordinal = 0;
    bool applied = false;
    std::uint64_t omittedWords = 0;

    bool omit(Kind candidate, std::uint32_t drawOrdinal,
        std::uint64_t words) noexcept
    {
        if (applied || kind != candidate || ordinal != drawOrdinal)
            return false;
        omittedWords = words;
        applied = true;
        return true;
    }

    std::uint64_t missingWords(Kind candidate, unsigned map) const noexcept
    {
        return applied && kind == candidate && cascade == map ? omittedWords : 0;
    }

    static HRESULT read(bool pip, ShadowControl& control) noexcept
    {
        constexpr wchar_t name[] = L"OGSR_N7_SHADOW_CONTROL";
        const DWORD size = r5_diag_gate::envW(name, nullptr, 0);
        if (size == 0)
            return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? S_OK : E_INVALIDARG;
        try
        {
            std::wstring value(size, L'\0');
            const DWORD length = r5_diag_gate::envW(name, value.data(), size);
            if (length == 0 || length >= size)
                return E_INVALIDARG;
            return parse(std::wstring_view(value.data(), length), pip, control);
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
    }

    static HRESULT parse(std::wstring_view value, bool pip,
        ShadowControl& control) noexcept
    {
        using namespace std::literals::string_view_literals;
        const auto first = value.find(L':');
        if (first == value.npos)
            return E_INVALIDARG;
        const auto second = value.find(L':', first + 1);
        const auto view = value.substr(first + 1,
            second == value.npos ? value.npos : second - first - 1);
        if (view != L"main"sv && view != L"pip"sv)
            return E_INVALIDARG;
        if ((view == L"pip"sv) != pip)
            return S_OK;
        if (second == value.npos)
            return E_INVALIDARG;
        const auto third = value.find(L':', second + 1);
        if (third == value.npos)
            return E_INVALIDARG;

        ShadowControl selected;
        const auto kind = value.substr(0, first);
        if (kind == L"static"sv)
            selected.kind = Kind::Static;
        else if (kind == L"tree"sv)
            selected.kind = Kind::Tree;
        else if (kind == L"model"sv)
            selected.kind = Kind::Model;
        else if (kind == L"matrix"sv)
            selected.kind = Kind::Matrix;
        else
            return E_INVALIDARG;
        if (!decimal(value.substr(second + 1, third - second - 1),
                selected.cascade) || selected.cascade > 2 ||
            !decimal(value.substr(third + 1), selected.ordinal) ||
            (selected.kind == Kind::Matrix && selected.ordinal != 0))
        {
            return E_INVALIDARG;
        }
        control = selected;
        return S_OK;
    }

private:
    static bool decimal(std::wstring_view value, std::uint32_t& result) noexcept
    {
        if (value.empty())
            return false;
        for (const wchar_t ch : value)
        {
            if (ch < L'0' || ch > L'9')
                return false;
            const auto digit = static_cast<std::uint32_t>(ch - L'0');
            if (result > ((std::numeric_limits<std::uint32_t>::max)() - digit) / 10u)
                return false;
            result = result * 10u + digit;
        }
        return true;
    }
};

} // namespace r5::native
#endif
