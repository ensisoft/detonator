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

#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "engine/runtime.h"
#include "script/native.h"

namespace engine
{
    // The error that the C4 runtime throws when a script is wrong: it
    // doesn't compile, it can't be linked or it fails when it runs. The
    // message has the file, the position and the script call stack. The
    // script is content, so this is not a bug in the engine. The error
    // is logged before it is thrown and it propagates to the top level
    // (the play window in the editor) where it is shown to the programmer.
    class C4RuntimeError : public std::runtime_error
    {
    public:
        explicit C4RuntimeError(const std::string& message)
          : std::runtime_error(message)
        {}
    };
    // Implementation of GameRuntime using the C4 scripting language.
    //
    // Delegates the calls to the C4 scripts that are associated with the
    // entity classes. Like in the other runtimes there is a script for every
    // entity class and all the entities of the class run the same script
    // instance. The script's own variables are shared by the entities and
    // the entity's own data is in the entity's variables (the properties).
    //
    // An entity class has a C4 script when it has a C4 script ID (see
    // EntityClass::GetC4ScriptId). The script of the Lua runtime is a separate
    // ID and the two runtimes run side by side.
    class C4Runtime final : public GameRuntime
    {
    public:
        // The scripts that other scripts include (include('name')) are loaded
        // with the data loader like the Lua modules: a path that is a URI
        // (app://, pck://, ws://, fs://) is resolved by the loader and any other
        // path is a file name.c4 under the script path.
        // The class library is the game's content. It is one object that lives as long
        // as the runtime, the scripts use it to find the classes by name.
        explicit C4Runtime(const ClassLibrary* classlib, std::string script_path = ".");
       ~C4Runtime() override;

        void SetDataLoader(const Loader* loader) override;
        void SetEditingMode(bool editing) override;
        void SetPreviewMode(bool preview) override;
        void BeginPlay(game::Scene* scene, game::Tilemap* map) override;
        void EndPlay(game::Scene* scene, game::Tilemap* map) override;
        void Tick(double game_time, double dt) override;
        void Update(double game_time, double dt) override;
        void PostUpdate(double game_time) override;
        void BeginLoop() override;
        void EndLoop() override;
        // The actions that the scripts have requested with the Game object.
        bool GetNextAction(Action* out) override;
    private:
        struct GameApi;
        struct EntityScript;
        // Get the script of the entity class. Compiles the script when
        // it is needed the first time. Returns nullptr if the class has no
        // C4 script. A script that doesn't compile is an error that is
        // thrown as a C4RuntimeError with the file name, the position
        // and the message, so that the editor can show it.
        EntityScript* GetScript(const game::EntityClass& klass);
        void LinkImports(const game::EntityClass& klass, EntityScript* script);

    private:
        const std::string mScriptPath;
        const ClassLibrary* const mClassLib = nullptr;
        const Loader* mDataLoader = nullptr;
        // The natives that the scripts can call. It must not change
        // after the first script has been compiled.
        script::Registry mRegistry;
        // The objects that the scripts use by a name (Scene, Game ...). One table
        // for the VMs of all the scripts.
        std::vector<script::Slot> mHostGlobals;

        std::unique_ptr<GameApi> mGameApi;
        // Entity class id -> script. A null script means that the
        // class has none, or one for some other runtime.
        std::unordered_map<std::string, std::unique_ptr<EntityScript>> mScripts;
        game::Scene* mScene = nullptr;
        game::Tilemap* mTilemap = nullptr;
        bool mEditingMode = false;
        bool mPreviewMode = false;
    };

} // namespace
