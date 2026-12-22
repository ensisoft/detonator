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

#include "script/native.h"
#include "uikit/widget.h"
#include "uikit/widget_def.h"
#include "uikit/window.h"

// The widgets of the UI for the C4 scripts (engine/c4_uik.cpp). The widget types derive from uik::Widget
// (Registry::BindDerived), and the pointers that the scripts have are the pointers to the root of
// the hierarchy. Every file that uses the widget types with the binder must see these.
namespace script
{
    template<> struct ClassRoot<uik::Form>        { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::Label>       { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::PushButton>  { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::CheckBox>    { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::ToggleBox>   { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::GroupBox>    { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::SpinBox>     { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::Slider>      { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::ProgressBar> { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::RadioButton> { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::ScrollArea>  { using Type = uik::Widget; };
    template<> struct ClassRoot<uik::ShapeWidget> { using Type = uik::Widget; };
} // namespace
