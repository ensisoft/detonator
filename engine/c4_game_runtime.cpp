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

#include <stdexcept>

#include <queue>

#include "base/assert.h"
#include "base/logging.h"
#include "base/trace.h"
#include "base/utility.h"
#include "engine/action.h"
#include "engine/event.h"
#include "engine/c4_game_runtime.h"
#include "engine/c4_glue.h"
#include "engine/classlib.h"
#include "engine/loader.h"
#include "game/entity.h"
#include "game/entity_class.h"
#include "game/scene.h"
#include "script/compiler.h"
#include "script/vm.h"

namespace {
// The VM of a script is small. There is one for every entity class.
constexpr size_t kStackSlots = 4096;
constexpr size_t kMaxCallDepth = 128;
// What a call of a script can make for its own values (strings, objects), for each script.
constexpr size_t kArenaLimit = 4 * 1024 * 1024;
} // namespace

namespace engine
{

// The Game object that the scripts have: the control of the engine itself, i.e. starting
// and stopping the game play, the window and input modes and the debugging. (What happens
// in the game world, for example spawning an entity, is the methods of the Scene.)
// The same as the Lua runtime's Game methods except
// for the ones that need types that the scripts don't have yet (the colors, the points and
// the rectangles of the debug drawing and the camera, the UI windows).
//
// A request to the engine is an action that is put in the queue and the engine takes the
// actions from the queue after the update (see GetNextAction).
//
// The scripts are content and they are wrong sometimes: a scene class that doesn't exist
// is not an error of the engine, it is logged and the script gets nil.
struct C4Runtime::GameApi {
    // Start playing the scene. The scene is created now and it's the engine's when
    // the action is taken. Returns nil when there's no such scene class.
    script::perma_ptr<game::Scene> Play(const std::string& name)
    {
        ASSERT(classlib);
        auto klass = classlib->FindSceneClassByName(name);
        if (!klass)
        {
            ERROR("Failed to play scene. No such scene class. [klass='%1']", name);
            return nullptr;
        }
        PlayAction action;
        action.scene = game::CreateSceneInstance(klass);
        auto* ret = action.scene.get();
        action_queue.push(std::move(action));
        return ret;
    }
    void Suspend()
    { action_queue.push(SuspendAction{}); }
    void Resume()
    { action_queue.push(ResumeAction{}); }
    void EndPlay()
    { action_queue.push(EndPlayAction{}); }
    void Quit(int exit_code)
    {
        QuitAction action;
        action.exit_code = exit_code;
        action_queue.push(action);
    }
    // Delay the processing of the actions by some seconds.
    void Delay(float seconds)
    {
        DelayAction action;
        action.seconds = seconds;
        action_queue.push(action);
    }
    void GrabMouse(bool grab)
    {
        GrabMouseAction action;
        action.grab = grab;
        action_queue.push(action);
    }
    void ShowMouse(bool show)
    {
        ShowMouseAction action;
        action.show = show;
        action_queue.push(action);
    }
    void BlockKeyboard(bool block)
    {
        BlockKeyboardAction action;
        action.block = block;
        action_queue.push(action);
    }
    void BlockMouse(bool block)
    {
        BlockMouseAction action;
        action.block = block;
        action_queue.push(action);
    }
    void SetFullScreen(bool full_screen)
    {
        RequestFullScreenAction action;
        action.full_screen = full_screen;
        action_queue.push(action);
    }
    // The event is copied, the script's object is gone after the call.
    void PostEvent(const GameEvent& event)
    {
        PostEventAction action;
        action.event = event;
        action_queue.push(std::move(action));
    }
    void ShowDeveloperUI(bool show)
    {
        ShowDeveloperUIAction action;
        action.show = show;
        action_queue.push(action);
    }
    void EnableEffect(const std::string& effect, bool on_off)
    {
        EnableEffectAction action;
        action.name  = effect;
        action.value = on_off;
        action_queue.push(std::move(action));
    }
    // The debugging.
    void DebugPrint(const std::string& message)
    {
        DebugPrintAction action;
        action.message = message;
        action_queue.push(std::move(action));
    }
    void DebugClear()
    { action_queue.push(DebugClearAction{}); }
    void DebugPause(bool pause)
    {
        DebugPauseAction action;
        action.pause = pause;
        action_queue.push(action);
    }
    void ShowDebug(bool show)
    {
        ShowDebugAction action;
        action.show = show;
        action_queue.push(action);
    }
    void EnableTracing(bool enabled)
    {
        engine::EnableTracing action;
        action.enabled = enabled;
        action_queue.push(action);
    }
    void EnableDebugDraw(bool enabled)
    {
        engine::EnableDebugDraw action;
        action.enabled = enabled;
        action_queue.push(action);
    }

    // The state. The class library is the runtime's.
    const ClassLibrary* classlib = nullptr;
    std::queue<Action> action_queue;
};

// The entity that a callback is given is a reference (EntityRef) to an object of the engine that can be killed. The runtime clears
// the ones that the scripts keep when it is gone. (The scene and the map are given as they are, they live for as long as the scripts.)
static script::Slot Borrowed(void* object)
{ return object ? script::MakeRefSlot(object, script::BorrowedControl()) : script::MakeSlot(0); }

// A compiled entity class script and the VM that runs it.
struct C4Runtime::EntityScript {
    script::Program program;
    std::unique_ptr<script::VM> vm;
    // for the error messages
    std::string class_name;
    // The functions that the script has, or -1.
    int begin_play  = -1;
    int end_play    = -1;
    int update      = -1;
    int tick        = -1;
    int post_update = -1;

    // Call a function of the script. The script is content and it can be wrong.
    // A script error stops the call of the script, it is logged like the errors of
    // the Lua scripts are, and then thrown (C4RuntimeError, the equivalent of the Lua
    // runtime's GameError) with the script call stack. The script is halted: the error
    // propagates to the top level (the editor's play window or the main app) where
    // it is shown to the game programmer. Same as an application that is killed by
    // a SIGSEGV.
    void Call(int function, std::initializer_list<script::Slot> args)
    {
        if (function < 0)
            return;
        std::string error;
        if (vm->Call(static_cast<uint32_t>(function), args.begin(), args.size(), nullptr, &error))
            return;
        ERROR("C4 script error. [class='%1', function='%2']", class_name, program.functions[function].name);
        ERROR("%1", error);
        throw C4RuntimeError(error);
    }
};

C4Runtime::C4Runtime(const ClassLibrary* classlib, std::string script_path)
  : mScriptPath(std::move(script_path))
  , mClassLib(classlib)
{
    mGameApi = std::make_unique<GameApi>();
    mGameApi->classlib = classlib;

    BindC4Game(mRegistry, classlib);

    // The Game object is the runtime's, see GameApi.
    mRegistry.BindClass<GameApi>("Game", script::Usage::Ref);
    mRegistry.BindGlobal<GameApi>("Game");
    mRegistry.BindMethod<&GameApi::Play>("Game.Play");
    mRegistry.BindMethod<&GameApi::Suspend>("Game.Suspend");
    mRegistry.BindMethod<&GameApi::Resume>("Game.Resume");
    mRegistry.BindMethod<&GameApi::EndPlay>("Game.EndPlay");
    mRegistry.BindMethod<&GameApi::Quit>("Game.Quit");
    mRegistry.BindMethod<&GameApi::Delay>("Game.Delay");
    mRegistry.BindMethod<&GameApi::GrabMouse>("Game.GrabMouse");
    mRegistry.BindMethod<&GameApi::ShowMouse>("Game.ShowMouse");
    mRegistry.BindMethod<&GameApi::BlockKeyboard>("Game.BlockKeyboard");
    mRegistry.BindMethod<&GameApi::BlockMouse>("Game.BlockMouse");
    mRegistry.BindMethod<&GameApi::SetFullScreen>("Game.SetFullScreen");
    mRegistry.BindMethod<&GameApi::PostEvent>("Game.PostEvent");
    mRegistry.BindMethod<&GameApi::ShowDeveloperUI>("Game.ShowDeveloperUI");
    mRegistry.BindMethod<&GameApi::EnableEffect>("Game.EnableEffect");
    mRegistry.BindMethod<&GameApi::DebugPrint>("Game.DebugPrint");
    mRegistry.BindMethod<&GameApi::DebugClear>("Game.DebugClear");
    mRegistry.BindMethod<&GameApi::DebugPause>("Game.DebugPause");
    mRegistry.BindMethod<&GameApi::ShowDebug>("Game.ShowDebug");
    mRegistry.BindMethod<&GameApi::EnableTracing>("Game.EnableTracing");
    mRegistry.BindMethod<&GameApi::EnableDebugDraw>("Game.EnableDebugDraw");

    // Nothing is playing yet. All the globals are nil.
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Scene", nullptr);
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Tilemap", nullptr);
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Game", mGameApi.get());
}

C4Runtime::~C4Runtime() = default;

void C4Runtime::SetDataLoader(const Loader* loader)
{ mDataLoader = loader; }

void C4Runtime::SetEditingMode(bool editing)
{ mEditingMode = editing; }

void C4Runtime::SetPreviewMode(bool preview)
{ mPreviewMode = preview; }

void C4Runtime::BeginPlay(game::Scene* scene, game::Tilemap* map)
{
    mScene   = scene;
    mTilemap = map;
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Scene", scene);
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Tilemap", map);

    for (size_t i=0; i<scene->GetNumEntities(); ++i)
    {
        auto* entity = &scene->GetEntity(i);
        if (auto* es = GetScript(entity->GetClass()))
        {
            es->Call(es->begin_play, {Borrowed(entity),
                                              script::MakeSlot(static_cast<void*>(scene)),
                                              script::MakeSlot(static_cast<void*>(map))});
        }
    }
}

void C4Runtime::EndPlay(game::Scene* scene, game::Tilemap* map)
{
    mScripts.clear();
    mScene   = nullptr;
    mTilemap = nullptr;
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Scene", nullptr);
    SetC4HostGlobal(mRegistry, &mHostGlobals, "Tilemap", nullptr);
}

bool C4Runtime::GetNextAction(Action* out)
{
    auto& queue = mGameApi->action_queue;
    if (queue.empty())
        return false;
    *out = std::move(queue.front());
    queue.pop();
    return true;
}

void C4Runtime::Tick(double game_time, double dt)
{
    if (!mScene)
        return;
    TRACE_SCOPE("C4::Entity::Tick");
    for (size_t i=0; i<mScene->GetNumEntities(); ++i)
    {
        auto* entity = &mScene->GetEntity(i);
        if (!entity->TestFlag(game::Entity::Flags::TickEntity))
            continue;
        if (auto* es = GetScript(entity->GetClass()))
        {
            es->Call(es->tick, {Borrowed(entity),
                                        script::MakeSlot(game_time),
                                        script::MakeSlot(dt)});
        }
    }
}

void C4Runtime::Update(double game_time, double dt)
{
    if (!mScene)
        return;
    TRACE_SCOPE("C4::Entity::Update");
    for (size_t i=0; i<mScene->GetNumEntities(); ++i)
    {
        auto* entity = &mScene->GetEntity(i);
        if (!entity->TestFlag(game::Entity::Flags::UpdateEntity))
            continue;
        if (auto* es = GetScript(entity->GetClass()))
        {
            es->Call(es->update, {Borrowed(entity),
                                          script::MakeSlot(game_time),
                                          script::MakeSlot(dt)});
        }
    }
}

void C4Runtime::PostUpdate(double game_time)
{
    if (!mScene)
        return;
    TRACE_SCOPE("C4::Entity::PostUpdate");
    for (size_t i=0; i<mScene->GetNumEntities(); ++i)
    {
        auto* entity = &mScene->GetEntity(i);
        if (!entity->TestFlag(game::Entity::Flags::PostUpdate))
            continue;
        if (auto* es = GetScript(entity->GetClass()))
        {
            es->Call(es->post_update, {Borrowed(entity),
                                               script::MakeSlot(game_time)});
        }
    }
}

void C4Runtime::BeginLoop()
{
    if (!mScene)
        return;
    // The entities that were spawned during the update and tick
    // have the spawned flag on. They begin to play now.
    for (size_t i=0; i<mScene->GetNumEntities(); ++i)
    {
        auto* entity = &mScene->GetEntity(i);
        if (!entity->TestFlag(game::Entity::ControlFlags::Spawned))
            continue;
        if (auto* es = GetScript(entity->GetClass()))
        {
            es->Call(es->begin_play, {Borrowed(entity),
                                              script::MakeSlot(static_cast<void*>(mScene)),
                                              script::MakeSlot(static_cast<void*>(mTilemap))});
        }
    }
}

void C4Runtime::EndLoop()
{
    if (!mScene)
        return;
    // The entities that were killed during the update and tick have
    // the kill flag on. This is the last time that they are seen, the
    // scene deletes them after this.
    for (size_t i=0; i<mScene->GetNumEntities(); ++i)
    {
        auto* entity = &mScene->GetEntity(i);
        if (!entity->TestFlag(game::Entity::ControlFlags::Killed))
            continue;
        if (auto* es = GetScript(entity->GetClass()))
        {
            es->Call(es->end_play, {Borrowed(entity),
                                            script::MakeSlot(static_cast<void*>(mScene)),
                                            script::MakeSlot(static_cast<void*>(mTilemap))});
        }
    }
    // The scene deletes the killed entities after this. The scripts that hold
    // a reference to such an entity (EntityRef) see nil from now on.
    for (auto& pair : mScripts)
    {
        // (a class that has no C4 script has a null script)
        if (pair.second)
            pair.second->vm->ClearDeadReferences();
    }
}

C4Runtime::EntityScript* C4Runtime::GetScript(const game::EntityClass& klass)
{
    if (!klass.HasC4Script())
        return nullptr;
    const auto& class_id = klass.GetId();
    const auto it = mScripts.find(class_id);
    if (it != mScripts.end())
        return it->second.get();

    ASSERT(mDataLoader);
    const auto& script_id = klass.GetC4ScriptId();
    const auto& source = mDataLoader->LoadEngineDataId(script_id);
    if (!source)
    {
        ERROR("Failed to load entity class script file. [class='%1', script='%2']", klass.GetName(), script_id);
        mScripts[class_id] = nullptr;
        return nullptr;
    }
    const auto& script_file = source->GetSourceName();

    const auto desc = DescribeC4Entity(klass);
    script::CompileOptions options;
    options.registry = &mRegistry;
    options.self     = &desc;
    options.name     = script_file;
    // The scripts that this one imports are the scripts of the other entity
    // classes. Only their exported functions are needed when this one is compiled.
    options.import_loader = [this](const std::string& module, std::string* text) {
        if (!mClassLib)
            return false;
        const auto other = mClassLib->FindEntityClassByName(module);
        if (!other || !other->HasC4Script())
            return false;
        const auto& data = mDataLoader->LoadEngineDataId(other->GetC4ScriptId());
        if (!data)
            return false;
        *text = std::string(data->GetStringView());
        return true;
    };
    // The scripts that this one includes. The path is resolved like the module paths of
    // the Lua scripts: a URI (app://, pck://, ws://, fs://) goes to the data loader's
    // URI resolution and anything else is a file under the script path.
    options.loader = [this](const std::string& path, std::string* text) {
        ASSERT(mDataLoader);
        auto module = path;
        if (!base::EndsWith(module, ".c4"))
            module += ".c4";

        DEBUG("Loading C4 script. [module='%1']", module);

        Loader::EngineDataHandle data;
        if (base::StartsWith(module, "app://") ||
            base::StartsWith(module, "pck://") ||
            base::StartsWith(module, "ws://") ||
            base::StartsWith(module, "fs://"))
            data = mDataLoader->LoadEngineDataUri(module);
        else data = mDataLoader->LoadEngineDataFile(base::JoinPath(mScriptPath, module));
        if (!data)
            return false;
        *text = std::string(static_cast<const char*>(data->GetData()), data->GetByteSize());
        return true;
    };

    auto es = std::make_unique<EntityScript>();
    es->class_name = klass.GetName();
    script::Error error;
    if (!script::Compile(source->GetStringView(), options, &es->program, &error))
    {
        // the file in the error message is the included script if the
        // error is in a script that was included.
        const auto message = error.file.empty() ? script_file + ":" + error.Format() : error.Format();
        ERROR("C4 script error. [class='%1', error='%2']", klass.GetName(), message);
        // Throwing is a convenient way to get the message up to the
        // editor that can then show it. (like the Lua runtime does)
        throw C4RuntimeError(message);
    }

    es->vm = std::make_unique<script::VM>(kStackSlots, kMaxCallDepth, kArenaLimit);
    std::string load_error;
    // the compiler has verified the program.
    const bool loaded = es->vm->Load(&es->program, &load_error);
    ASSERT(loaded);
    // The table doesn't change its size so the VM can keep the pointer.
    es->vm->SetHostGlobals(mHostGlobals.data(), mHostGlobals.size());

    const auto find = [&](const char* name) {
        uint32_t index = 0;
        return es->program.FindFunction(name, &index) ? static_cast<int>(index) : -1;
    };
    es->begin_play  = find("BeginPlay");
    es->end_play    = find("EndPlay");
    es->update      = find("Update");
    es->tick        = find("Tick");
    es->post_update = find("PostUpdate");

    // The script is registered before its imports are linked. The scripts can
    // import each other, so the script of the other class finds this one then.
    auto* script = es.get();
    mScripts[class_id] = std::move(es);
    try
    {
        LinkImports(klass, script);
        // The variables of the script are initialized when everything that it
        // imports exists. (The scripts that import each other initialize in the
        // order that they were loaded, an initializer cannot call an import.)
        std::string init_error;
        if (!script->vm->Initialize(&init_error))
        {
            // the initial values of the variables are computed by the script
            ERROR("C4 script error. [class='%1']", klass.GetName());
            ERROR("%1", init_error);
            throw C4RuntimeError(init_error);
        }
    }
    catch (...)
    {
        // The scripts that were loaded for this one are linked to it. They all go.
        mScripts.clear();
        throw;
    }

    DEBUG("Entity class script loaded. [class='%1', file='%2']", klass.GetName(), script_file);
    return script;
}

// Connect the imported functions of the script to the scripts of the other
// entity classes. The other scripts are loaded when needed.
void C4Runtime::LinkImports(const game::EntityClass& klass, EntityScript* script)
{
    for (uint32_t i=0; i<script->program.externals.size(); ++i)
    {
        const auto& module = script->program.externals[i].module;
        const auto fail = [&](const std::string& reason) {
            const auto message = "Failed to link the script of '" + klass.GetName() + "'. import('" + module + "'): " + reason;
            ERROR("C4 script error. [class='%1', error='%2']", klass.GetName(), message);
            throw C4RuntimeError(message);
        };
        const auto other = mClassLib ? mClassLib->FindEntityClassByName(module) : nullptr;
        if (!other)
            fail("there is no such entity class");
        auto* target = GetScript(*other);
        if (!target)
            fail("the entity class has no C4 script");
        std::string error;
        if (!script->vm->LinkExternal(i, target->vm.get(), &error))
            fail(error);
    }
}

} // namespace
