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

#include "config.h"

#include "base/utility.h"
#include "editor/app/code-theme.h"

namespace app
{

void CodeColorTheme::SetTheme(Theme theme)
{
    if (theme == Theme::SlateMono)
    {
        // Core grayscale ladder
        const QColor NearWhite ("#e6e8eb"); // primary readable text
        const QColor LightGray ("#c9ccd1"); // keywords / structure
        const QColor MidGray   ("#9aa1ab"); // calls / operators
        const QColor DarkGray  ("#6f7680"); // comments
        const QColor DeepGray  ("#525861"); // literals / secondary

        // Slight temperature shifts (still gray)
        const QColor CoolGray  ("#aeb6c2"); // brackets / grouping
        const QColor WarmGray  ("#b4aea3"); // numbers / constants

        mTable[Key::Keyword]      = LightGray; // structure
        mTable[Key::Comment]      = DarkGray;  // non-executing
        mTable[Key::BuiltIn]      = MidGray;   // stdlib
        mTable[Key::FunctionBody] = MidGray;   // execution
        mTable[Key::FunctionCall] = MidGray;
        mTable[Key::MethodCall]   = MidGray;
        mTable[Key::Property]     = NearWhite; // clarity
        mTable[Key::Literal]      = DeepGray;  // data
        mTable[Key::Operator]     = MidGray;   // logic
        mTable[Key::Bracket]      = CoolGray;  // structure hint
    }
    else if (theme == Theme::EngineDark)
    {
        const QColor Keyword   ("#b39dfb");
        const QColor Comment   ("#5f6b85");
        const QColor BuiltIn   ("#55d6ff");
        const QColor Call      ("#55d6ff");
        const QColor Property  ("#e9eef7");
        const QColor Literal   ("#59f0d6");
        const QColor Operator  ("#a9b4c7");
        const QColor Bracket   ("#7aa2f7");

        mTable[Key::Keyword]      = Keyword;
        mTable[Key::Comment]      = Comment;
        mTable[Key::BuiltIn]      = BuiltIn;
        mTable[Key::FunctionBody] = Call;
        mTable[Key::FunctionCall] = Call;
        mTable[Key::MethodCall]   = Call;
        mTable[Key::Property]     = Property;
        mTable[Key::Literal]      = Literal;
        mTable[Key::Operator]     = Operator;
        mTable[Key::Bracket]      = Bracket;
    }
    else if (theme == Theme::Monokai)
    {
        const QColor White("#d6d6d6");
        const QColor Yellow("#e5b567");
        const QColor Green("#b4d273");
        const QColor Orange("#e87d3e");
        const QColor Purple("#9e86c8");
        const QColor Pink("#b05279");
        const QColor Blue("#6c99bb");

        mTable[Key::Keyword]      = Blue;
        mTable[Key::Comment]      = Green;
        mTable[Key::BuiltIn]      = Orange;
        mTable[Key::FunctionBody] = Orange;
        mTable[Key::FunctionCall] = Orange;
        mTable[Key::MethodCall]   = Orange;
        mTable[Key::Property]     = Yellow;
        mTable[Key::Literal]      = Purple;
        mTable[Key::Operator]     = Orange;
        mTable[Key::Bracket]      = Green;
    }
    else if (theme == Theme::SolarFlare)
    {
        const QColor White("#dcdcdc");      // Soft white for default text
        const QColor Yellow("#d19a66");     // Warm gold for properties
        const QColor Green("#98c379");      // Softer green for brackets and structure
        const QColor Orange("#e06c75");     // Red-orange for important elements
        const QColor Purple("#c678dd");     // Soft violet for literals
        const QColor Pink("#e88388");       // Subtle pink for keywords
        const QColor Blue("#61afef");       // Light blue for function calls

        mTable[Key::Keyword]      = Pink;
        mTable[Key::Comment]      = Green;
        mTable[Key::BuiltIn]      = Orange;
        mTable[Key::FunctionBody] = Orange;
        mTable[Key::FunctionCall] = Blue;
        mTable[Key::MethodCall]   = Blue;
        mTable[Key::Property]     = Yellow;
        mTable[Key::Literal]      = Purple;
        mTable[Key::Operator]     = Orange;
        mTable[Key::Bracket]      = Green;
    }
    else if (theme == Theme::PastelDream)
    {
        const QColor White("#e5e9f0");      // Off-white for default text
        const QColor Yellow("#f6d6a5");     // Warm pastel gold for properties
        const QColor Green("#b1e3ad");      // Soft mint green for brackets
        const QColor Orange("#f4a988");     // Peach-orange for built-ins
        const QColor Purple("#d6b8ff");     // Pastel lavender for literals
        const QColor Pink("#f3a6b4");       // Muted pink for keywords
        const QColor Blue("#aac8e4");       // Sky blue for function calls

        mTable[Key::Keyword]      = Pink;
        mTable[Key::Comment]      = Green;
        mTable[Key::BuiltIn]      = Orange;
        mTable[Key::FunctionBody] = Orange;
        mTable[Key::FunctionCall] = Blue;
        mTable[Key::MethodCall]   = Blue;
        mTable[Key::Property]     = Yellow;
        mTable[Key::Literal]      = Purple;
        mTable[Key::Operator]     = Orange;
        mTable[Key::Bracket]      = Green;
    }
    else if (theme == Theme::DarkMirage)
    {
        const QColor White("#c8ccd4");      // Soft off-white for default text
        const QColor Yellow("#e6b455");     // Warm gold for properties
        const QColor Green("#81c19b");      // Soft teal-green for brackets
        const QColor Orange("#e98a55");     // Warm orange for built-ins
        const QColor Purple("#ba91f2");     // Muted violet for literals
        const QColor Pink("#e26e92");       // Dark pink for keywords
        const QColor Blue("#6ca7ec");       // Vibrant cool blue for function calls

        mTable[Key::Keyword]      = Pink;
        mTable[Key::Comment]      = Green;
        mTable[Key::BuiltIn]      = Orange;
        mTable[Key::FunctionBody] = Orange;
        mTable[Key::FunctionCall] = Blue;
        mTable[Key::MethodCall]   = Blue;
        mTable[Key::Property]     = Yellow;
        mTable[Key::Literal]      = Purple;
        mTable[Key::Operator]     = Orange;
        mTable[Key::Bracket]      = Green;
    }
    else if (theme == Theme::CyberFlux)
    {
        const QColor Teal("#5cc4d8");       // Bright teal for keywords
        const QColor TealMid("#7ac4d4");    // Mid teal for function calls
        const QColor Comment("#638e9e");    // Muted blue-gray for comments
        const QColor Coral("#d4845a");      // Muted coral for built-ins
        const QColor Gold("#c8b06a");       // Muted gold for properties
        const QColor Green("#8aba80");      // Soft green for literals
        const QColor Steel("#8aa8b4");      // Steel blue-gray for operators/brackets

        mTable[Key::Keyword]      = Teal;
        mTable[Key::Comment]      = Comment;
        mTable[Key::BuiltIn]      = Coral;
        mTable[Key::FunctionBody] = Coral;
        mTable[Key::FunctionCall] = TealMid;
        mTable[Key::MethodCall]   = TealMid;
        mTable[Key::Property]     = Gold;
        mTable[Key::Literal]      = Green;
        mTable[Key::Operator]     = Steel;
        mTable[Key::Bracket]      = Steel;
    }
    else if (theme == Theme::OrangeCrush)
    {
        const QColor Gray("#808080");
        const QColor White("#e8e0d7");
        const QColor Yellow("#f5c56d");
        const QColor Green("#9ccf7d");
        const QColor Orange("orange");
        const QColor Purple("#c58aff");
        const QColor Pink("#ff7e79");
        const QColor Blue("#7fbde7");

        mTable[Key::Keyword]      = Pink;   // Keywords (if, then, function)
        mTable[Key::Comment]      = Orange; // Comments
        mTable[Key::BuiltIn]      = Blue; // Built-in functions
        mTable[Key::FunctionBody] = Green; // Function definitions
        mTable[Key::FunctionCall] = Blue;   // Function calls
        mTable[Key::MethodCall]   = Blue;   // Method calls
        mTable[Key::Property]     = Yellow; // Table properties
        mTable[Key::Literal]      = Pink; // Numbers, strings, literals
        mTable[Key::Operator]     = Orange; // Operators
        mTable[Key::Bracket]      = Green;  // Parentheses, brackets, braces
    }

}

const QColor* CodeColorTheme::GetColor(Key key) const noexcept
{
    return base::SafeFind(mTable, key);
}


} // namespace