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

#include "engine/c4_glue.h"
#include "graphics/material.h"
#include "graphics/material_class.h"
#include "script/native.h"

// The graphics types of the engine for the C4 scripts, the counterpart of lua_gfx.cpp. The Lua has only these two and
// nothing else is planned for them ("add more stuff here if/when needed"), so this is all there is.
//
// The material class is content: the scripts can read it and never change it (bound as const, like the other
// classes of the content). The material has no members in Lua either, it is only a type that the API can name.
namespace engine {

void BindC4Gfx(script::Registry& registry)
{
    using script::Usage;

    registry.BindClass<const gfx::MaterialClass>("MaterialClass", Usage::Ref);
    registry.BindMethod<&gfx::MaterialClass::GetName>("MaterialClass.GetName");
    registry.BindMethod<&gfx::MaterialClass::GetId>("MaterialClass.GetId");

    registry.BindClass<gfx::Material>("Material", Usage::Ref);
}

} // namespace engine
