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

#include <string>
#include <vector>

#include "engine/classlib.h"
#include "game/fwd.h"
#include "script/compiler.h"
#include "script/native.h"

// The glue between the game and the C4 scripting language: what the scripts
// can use of the game's API and how the compiler is told about the entities.
namespace engine
{
    // The base library of the engine (engine/c4_base.cpp): logging, tracing, easing, the geometry types (FPoint,
    // FSize, FRect) and the color (Color4f). BindC4Game does this too, the unit tests of the scripts can bind it alone.
    void BindC4Base(script::Registry& registry);

    // The data library of the engine (engine/c4_data.cpp): the classes Reader, Writer and JsonObject and the library
    // data. BindC4Game does this too.
    void BindC4Data(script::Registry& registry);

    // The graphics types of the engine (engine/c4_gfx.cpp): MaterialClass and Material. BindC4Game does this too.
    void BindC4Gfx(script::Registry& registry);

    // The window system's keys, modifiers and mouse buttons (engine/c4_wdk.cpp): the enums KeySymbol, KeyModifier and MouseButton,
    // the library wdk and the class KeyBitSet. BindC4Game does this too.
    void BindC4Wdk(script::Registry& registry);

    // The util library of the engine (engine/c4_util.cpp): the freestanding functions of the Lua's util table and the
    // RandomEngine. BindC4Game does this too.
    void BindC4Util(script::Registry& registry);

    // The UI of the engine (engine/c4_uik.cpp): the enums WidgetType, WidgetFlags and WidgetActionType, the class
    // hierarchy of the widgets (Widget, Label, PushButton ...), the Window and the values (WidgetAction,
    // StyleProperty). It needs the base library (BindC4Base) for FSize, FPoint and Color4f. BindC4Game does this too.
    void BindC4Uik(script::Registry& registry);

    // Make the game's API available for the scripts by binding it to the
    // registry. The classes are Entity, EntityNode, TextItem, Scene and Tilemap (the
    // scripts have them as references: EntityRef ...) and the data types that the scripts give to the game
    // (EntityArgs, GameEvent, the lists), which are values.
    // The Game object is not here, the runtime owns it.
    //
    // Entity has the natives that the compiler uses for the properties, i.e.
    // for the script variables of the entity class.
    //
    // The class library is for the natives that need to find the classes of the
    // game by name (Scene:SpawnEntity). It must live as long as the registry is used.
    void BindC4Game(script::Registry& registry, const ClassLibrary* classlib);

    // The objects that every script can use by a name: the host binds them to
    // the registry (Registry::BindGlobal) and gives the VMs the table of them
    // (VM::SetHostGlobals). Set the object of the global that has the name. The
    // table gets an entry for every global of the registry, the entries that were not
    // set are nil. Give nullptr when the object is gone. A name that is not a global
    // of the registry is ignored.
    void SetC4HostGlobal(const script::Registry& registry, std::vector<script::Slot>* table,
                         const std::string& name, void* object);

    // Describe the entity class for the compiler: the callbacks that the
    // runtime calls and the properties that the entities of the class have,
    // i.e. the script variables of the class. The registry must have been
    // given to BindC4Game.
    script::SelfDesc DescribeC4Entity(const game::EntityClass& klass);

} // namespace
