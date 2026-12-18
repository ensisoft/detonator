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

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "script/value.h"

namespace script
{
    // A position in the source code. Both are 1-based, the column counts bytes.
    struct SourceLoc {
        int line   = 1;
        int column = 1;
    };

    // A compile error. The compiler stops at the first error.
    struct Error {
        std::string message;
        SourceLoc loc;
        // The script that the error is in when it's not the main script, i.e.
        // one of the scripts that was included. Empty for the main script.
        std::string file;
        // "line:column: message" or "file:line:column: message"
        std::string Format() const;
    };

    enum class Tok : uint8_t {
        Eof,
        Identifier,
        // One of the built-in type names: bool, int, unsigned, float, string,
        // double, vec2, vec3, vec4, mat2, mat3, mat4. These are keywords.
        TypeName,
        // literals
        Int,
        Unsigned,
        Float,
        String,
        // keywords
        And, Break, Continue, Do, Else, Elseif, End, False, For, Function, If,
        As, Export, Import, In, Nil, Not, Or, Include, Return, Struct, Then, True, While,
        // the containers
        Array, Vector, Dict,
        // punctuation
        LParen, RParen, LBrace, RBrace, LBracket, RBracket, Comma, Dot, Colon, Semicolon, Assign,
        PlusAssign, MinusAssign, StarAssign, SlashAssign,
        Plus, Minus, Star, Slash, Percent, Concat,
        Eq, Ne, Lt, Le, Gt, Ge,
        // bitwise: & | ~ << >>
        Amp, Pipe, Tilde, Shl, Shr
    };

    struct Token {
        Tok kind = Tok::Eof;
        SourceLoc loc;
        // The name for identifiers, the contents (with the escapes resolved)
        // for strings, the spelling for the other tokens.
        std::string text;
        // The value of Int and Unsigned literals.
        uint64_t int_value = 0;
        // The value of Float literals.
        double float_value = 0.0;
        // Which type for TypeName tokens.
        Type type = Type::Void;
    };

    // Describe the token kind for error messages.
    const char* TokenName(Tok kind);

    // Split the source into tokens. The last token is always Eof.
    // Returns false and sets the error when the source is malformed.
    bool Tokenize(std::string_view source, std::vector<Token>* tokens, Error* error);

} // namespace
