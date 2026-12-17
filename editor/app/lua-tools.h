// Copyright (C) 2020-2023 Sami Väisänen
// Copyright (C) 2020-2023 Ensisoft http://www.ensisoft.com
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
#  include <QTextFormat>
#  include <QColor>
#  include <tree_sitter/api.h>
#include "warnpop.h"

#include <string>
#include <vector>
#include <unordered_map>

#include "base/utility.h"
#include "editor/app/code-parser.h"

namespace app
{
    class LuaParser final : public CodeParser
    {
    public:
        using LuaSyntax = app::CodeKeyword;
        using LuaSymbol = app::CodeSymbol;

        LuaParser(const LuaParser&) = delete;
        LuaParser();
       ~LuaParser() override;

        void ClearParseState() override;

        bool ParseSource(const QString& source) override;

        void EditSource(const Edit& edit) override;

        const SyntaxBlock* FindBlock(uint32_t text_position) const noexcept override;

        const Symbol* FindSymbol(const QString& key) const noexcept override
        { return base::SafeFind(mSymbols, key); }

        BlockList FindBlocks(uint32_t text_position, uint32_t text_length) const noexcept;

        size_t GetNumBlocks() const noexcept override
        { return mBlocks.size(); }
        const SyntaxBlock& GetBlock(size_t index) const noexcept override
        { return base::SafeIndex(mBlocks, index); }
        const bool HasParseState() const noexcept override
        { return mTree != nullptr; }

        LuaParser& operator=(const LuaParser&) = delete;
    private:
        void QuerySyntax(const QByteArray& source, TSTree* ast);
        void QuerySymbols(const QByteArray& source, TSTree* ast);
        void FindBuiltins(const QByteArray& source);
    private:
        std::vector<SyntaxBlock> mBlocks;
        std::unordered_map<QString, Symbol> mSymbols;
    private:
        TSParser* mParser = nullptr;
        TSQuery* mSyntaxQuery = nullptr;
        TSQuery* mSymbolQuery = nullptr;
        TSTree* mTree = nullptr;
    };

} // namespace
