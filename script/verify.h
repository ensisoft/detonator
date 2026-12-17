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

#include <string>

#include "script/program.h"

namespace script
{
    // Verify the structure of a program: that all the registers, constants,
    // functions, natives and jump targets that the instructions refer to
    // exist, that unused operand fields are zero and that no function can run
    // off its end. The VM trusts a verified program and does not check any
    // of these at run time.
    //
    // The verifier does not check the types of the values in the registers,
    // that's the responsibility of the compiler.
    //
    // Returns true if the program is ok. Otherwise returns false and
    // sets a description of the first problem found in the error.
    bool Verify(const Program& program, std::string* error);

} // namespace
