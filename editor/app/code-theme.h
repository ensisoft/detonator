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
#  include <QColor>
#include "warnpop.h"

#include <unordered_map>

#include "editor/app/code-parser.h"

namespace app
{
    class CodeColorTheme
    {
    public:
        enum class Theme {
            Monokai,
            EngineDark,
            SlateMono,
            SolarFlare,
            PastelDream,
            DarkMirage,
            CyberFlux,
            OrangeCrush
        };
        using Key = CodeKeyword;

        void SetTheme(Theme theme);

        const QColor* GetColor(Key key) const noexcept;
    private:
        std::unordered_map<Key, QColor> mTable;
    };

} // namespace