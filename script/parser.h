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

#include <string_view>

#include "script/ast.h"

namespace script
{
    // Parse a script into a syntax tree. The parser handles complete programs
    // and stops at the first error, which is returned with its position.
    // (The editor's syntax highlighting is done separately, with the
    // tree-sitter grammar.)
    //
    // Returns false on a syntax error.
    bool Parse(std::string_view source, ast::Module* module, Error* error);

} // namespace
