// Copyright (C) 2020-2026 Sami Väisänen
// Copyright (C) 2020-2026 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>

namespace script
{
    // The text of the numbers. The functions write the text to the buffer (of at least 64 bytes) and return
    // its size. No allocation and no locale: the same text on every platform.
    inline size_t FormatInt(char* buffer, int32_t value)
    { return static_cast<size_t>(std::to_chars(buffer, buffer + 64, value).ptr - buffer); }

    inline size_t FormatUnsigned(char* buffer, uint32_t value)
    { return static_cast<size_t>(std::to_chars(buffer, buffer + 64, value).ptr - buffer); }

    // The text of an address: 0x55d0c0a0
    inline size_t FormatAddress(char* buffer, const void* pointer)
    {
        buffer[0] = '0';
        buffer[1] = 'x';
        return 2 + static_cast<size_t>(std::to_chars(buffer + 2, buffer + 62, reinterpret_cast<uintptr_t>(pointer), 16).ptr - (buffer + 2));
    }

    // The shortest text that gives the same number back, like 0.1 and 1e+20. A
    // whole number gets a ".0" so that the text is a float, like in Lua.
    template<typename T>
    size_t FormatReal(char* buffer, T value)
    {
        char* end = std::to_chars(buffer, buffer + 60, value).ptr;
        bool looks_like_an_int = true;
        for (const char* ch = buffer; ch != end; ++ch)
        {
            if (*ch == '.' || *ch == 'e' || *ch == 'n' || *ch == 'i')
                looks_like_an_int = false;
        }
        if (looks_like_an_int)
        {
            *end++ = '.';
            *end++ = '0';
        }
        return static_cast<size_t>(end - buffer);
    }

} // namespace
