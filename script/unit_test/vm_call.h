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

#include "config.h"

#include <cstdio>
#include <initializer_list>
#include <string>

#include "base/test_minimal.h"
#include "script/vm.h"

namespace script
{

// Call a function of the script in a test that does not expect the script
// to fail. A script error fails the test (with the error of the script).
inline Slot CallOrFail(VM& vm, uint32_t function, const Slot* args, size_t num_args)
{
    Slot result {};
    std::string error;
    if (!vm.Call(function, args, num_args, &result, &error))
        std::fprintf(stderr, "%s\n", error.c_str());
    TEST_REQUIRE(error.empty());
    return result;
}

inline Slot CallOrFail(VM& vm, uint32_t function, std::initializer_list<Slot> args = {})
{
    return CallOrFail(vm, function, args.begin(), args.size());
}

} // namespace
