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

#include "warnpush.h"
#  include <QString>
#include "warnpush.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace app
{
    enum class CodeKeyword {
        Keyword,
        Literal,
        BuiltIn,
        Comment,
        Property,
        FunctionBody,
        FunctionCall,
        MethodCall,
        Punctuation,
        Bracket,
        Operator,
        Other
    };

    enum class CodeSymbol {
        Function,
        LocalVariable
    };

    class CodeParser
    {
    public:
        struct SyntaxBlock {
            CodeKeyword type = CodeKeyword::Other;
            // character position of the syntax highlight in the current document.
            uint32_t start = 0;
            // length of the syntax highlight in characters
            uint32_t length = 0;
        };

        struct Symbol {
            CodeSymbol type = CodeSymbol::Function;
            // character position of the highlight in the current document.
            uint32_t start  = 0;
            // length of the symbol name in characters
            uint32_t length = 0;
        };

        struct Edit {
            QString* old_source = nullptr;
            QString* new_source = nullptr;
            uint32_t position   = 0;
            uint32_t characters_added = 0;
            uint32_t characters_removed = 0;
        };

        using BlockList = std::vector<SyntaxBlock>;

        virtual ~CodeParser() = default;

        virtual void ClearParseState() = 0;
        virtual bool ParseSource(const QString& source) = 0;
        virtual void EditSource(const Edit& edit) = 0;
        virtual const SyntaxBlock* FindBlock(uint32_t text_position) const noexcept = 0;
        virtual const Symbol* FindSymbol(const QString& key) const noexcept = 0;
        virtual BlockList FindBlocks(uint32_t text_position, uint32_t text_length) const noexcept = 0;

        virtual size_t GetNumBlocks() const noexcept = 0;
        virtual const SyntaxBlock& GetBlock(size_t index) const noexcept = 0;
        virtual const bool HasParseState() const noexcept = 0;
    private:
    };

} // namespace