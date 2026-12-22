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

#include "warnpush.h"
#  include <glm/glm.hpp>
#include "warnpop.h"

#include "base/assert.h"
#include "base/color4f.h"
#include "base/logging.h"
#include "engine/classlib.h"
#include "engine/context.h"
#include "engine/event.h"
#include "engine/c4_glue.h"
#include "game/entity.h"
#include "game/entity_class.h"
#include "game/entity_node.h"
#include "game/entity_node_text_item.h"
#include "game/scene.h"
#include "game/scriptvar.h"
#include "game/tilemap.h"
#include "script/builtin/math.h"
#include "script/property.h"

namespace engine {
namespace {

// The natives take and give the objects of the engine as pointers. The type of the pointer tells the binder how long
// the object lives (see script/native.h): a borrowed_ptr is an object that the engine owns and that can go away
// (the entities and what is in them). The script keeps it in a variable as a reference (EntityRef) and the runtime clears the
// references that go stale, see C4Runtime::EndLoop. The objects that the scripts make (EntityArgs, GameEvent, the lists) are
// values that live for the call: the natives take them as references.
//
// The scripts are content and they are wrong sometimes, the natives are the engine
// and they are not. So what a script gives to a native is checked here and a
// mistake (an index that is out of range) is a script error, script::RaiseError:
// the script is stopped, the error is logged with the script's call stack and the
// engine goes on. ASSERT is only for the mistakes of this code itself, for example
// the accessors of the properties that the compiler has already checked.
//
// The signatures follow the C++ API, also the types of the numbers: an index
// or a count is size_t in the API and is therefore an unsigned in the script.

// --- Entity ---
script::borrowed_ptr<game::EntityNode> EntityGetNode(game::Entity* entity, size_t index)
{
    if (index >= entity->GetNumNodes())
        script::RaiseError("the node index " + std::to_string(index) + " is out of range, the entity '" +
                           entity->GetName() + "' has " + std::to_string(entity->GetNumNodes()) + " nodes");
    return &entity->GetNode(index);
}
// The VM asks this to find out that the entity is gone and the references to it must be cleared.
bool EntityHasBeenKilled(const game::Entity* entity)
{ return entity->HasBeenKilled(); }
// A node is gone with its entity.
bool EntityNodeHasBeenKilled(const game::EntityNode* node)
{
    const auto* entity = node->GetEntity();
    return !entity || entity->HasBeenKilled();
}
// The text item of a node has no way to tell that it is gone (the node can drop it), so the scripts only get it for the
// function: TextItem is a scoped class (see Usage::Scoped) and a script cannot keep the reference in a variable.
script::scoped_ptr<game::TextItem> EntityNodeGetTextItem(game::EntityNode* node)
{ return node->GetTextItem(); }

// --- properties ---
// A property is a script variable of the entity's class. The entity has its own copy of the
// value unless the variable is read-only in which case the class's variable is the value. The
// compiler knows the type, whether the variable is read-only and the size of an array from
// the description (see DescribeC4Entity) and these are baked into the script. The access checks
// that the variable is still what the property was made for. It is not when the class has been
// changed after the script was compiled (the editor can do that while a game is previewed, for
// example by removing or retyping the variable). That is a mistake of the script's content
// and not of the engine: the script gets an error and is stopped.
//
// todo: this finds the variable by its name on every access, which is as slow
// as it is in the Lua. A packaged game never changes its classes so it could keep a direct
// reference to the variable and skip these checks, the design mode needs them.
template<typename T>
const game::ScriptVar& FindVar(const game::Entity* entity, const std::string& name, bool array, uint32_t size, bool write)
{
    const auto* var = entity->FindScriptVarByName(name);
    if (!var)
        script::RaiseError("the variable '" + name + "' does not exist anymore");
    if (!var->HasType<T>())
        script::RaiseError("the type of the variable '" + name + "' has changed");
    if (var->IsArray() != array || var->GetArraySize() != size)
        script::RaiseError("the size of the variable '" + name + "' has changed");
    if (write && var->IsReadOnly())
        script::RaiseError("the variable '" + name + "' is read-only");
    return *var;
}

template<typename T>
class EntityProperty : public script::ValueProperty<game::Entity, T>
{
public:
    explicit EntityProperty(const game::ScriptVar& var)
      : script::ValueProperty<game::Entity, T>(var.GetName(), var.IsReadOnly())
      , mName(var.GetName())
    {}
    T Read(const game::Entity* entity) override
    {
        return FindVar<T>(entity, mName, false, 1, false).template GetValue<T>();
    }
    void Write(game::Entity* entity, const T& value) override
    {
        FindVar<T>(entity, mName, false, 1, true).template SetValue<T>(value);
    }
private:
    const std::string mName;
};

template<typename T>
class EntityArrayProperty : public script::ValueArrayProperty<game::Entity, T>
{
public:
    explicit EntityArrayProperty(const game::ScriptVar& var)
      : script::ValueArrayProperty<game::Entity, T>(var.GetName(), static_cast<uint32_t>(var.GetArraySize()), var.IsReadOnly())
      , mName(var.GetName())
      , mSize(static_cast<uint32_t>(var.GetArraySize()))
    {}
    T Read(const game::Entity* entity, uint32_t index) override
    {
        return ArrayOf(FindVar<T>(entity, mName, true, mSize, false), index)[index];
    }
    void Write(game::Entity* entity, const T& value, uint32_t index) override
    {
        ArrayOf(FindVar<T>(entity, mName, true, mSize, true), index)[index] = value;
    }
private:
    // the index is checked against the size that the variable has right now,
    // and not only against the size that the property was created with.
    std::vector<T>& ArrayOf(const game::ScriptVar& var, uint32_t index) const
    {
        auto& array = var.template GetArray<T>();
        if (index >= array.size())
            script::RaiseError("the index " + std::to_string(index) + " is out of range, the variable '" + mName +
                               "' has " + std::to_string(array.size()) + " elements");
        return array;
    }
    const std::string mName;
    const uint32_t mSize;
};

// --- Scene ---
// A list of the entities that the game made for the script. It's a copy of the
// pointers that lives for the call, the script goes through it with
// for Entity e in list do ... end
using EntityList = std::vector<game::Entity*>;
size_t EntityListCount(const EntityList& list)
{ return list.size(); }
script::borrowed_ptr<game::Entity> EntityListGet(const EntityList& list, size_t index)
{
    if (index >= list.size())
        script::RaiseError("the index " + std::to_string(index) + " is out of range, the list has " +
                           std::to_string(list.size()) + " entities");
    return list[index];
}
// The scripts give the name of the class. The classes are the content of the game and the
// class library has them: the host gave it when it bound this, see BindC4Game. A class that
// doesn't exist is not an error of the script, it is logged and the script gets nil.
script::borrowed_ptr<game::Entity> SceneSpawnEntity(game::Scene* scene, const game::EntityArgs& args, const std::string& klass_name,
                                                    const ClassLibrary* classlib)
{
    ASSERT(classlib);
    auto klass = classlib->FindEntityClassByName(klass_name);
    if (!klass)
    {
        ERROR("Failed to spawn entity. No such entity class. [klass='%1']", klass_name);
        return nullptr;
    }
    auto copy = args;
    copy.klass = klass;
    return scene->SpawnEntity(copy, true);
}
script::borrowed_ptr<game::Entity> SceneFindEntityByInstanceName(game::Scene* scene, const std::string& name)
{ return scene->FindEntityByInstanceName(name); }
script::borrowed_ptr<game::Entity> SceneGetEntity(game::Scene* scene, size_t index)
{
    if (index >= scene->GetNumEntities())
        script::RaiseError("the entity index " + std::to_string(index) + " is out of range, the scene has " +
                           std::to_string(scene->GetNumEntities()) + " entities");
    return &scene->GetEntity(index);
}

// --- EntityArgs ---
// The arguments for a new entity. The script makes the object (it lives for
// the call), SpawnEntity copies what it needs.
const std::string& ArgsGetName(const game::EntityArgs& args)
{ return args.name; }
void ArgsSetName(game::EntityArgs& args, const std::string& value)
{ args.name = value; }
glm::vec2 ArgsGetPosition(const game::EntityArgs& args)
{ return args.position; }
void ArgsSetPosition(game::EntityArgs& args, const glm::vec2& value)
{ args.position = value; }
glm::vec2 ArgsGetScale(const game::EntityArgs& args)
{ return args.scale; }
void ArgsSetScale(game::EntityArgs& args, const glm::vec2& value)
{ args.scale = value; }
float ArgsGetRotation(const game::EntityArgs& args)
{ return args.rotation; }
void ArgsSetRotation(game::EntityArgs& args, float value)
{ args.rotation = value; }
float ArgsGetDelay(const game::EntityArgs& args)
{ return args.delay; }
void ArgsSetDelay(game::EntityArgs& args, float value)
{ args.delay = value; }
std::int32_t ArgsGetRenderLayer(const game::EntityArgs& args)
{ return args.render_layer; }
void ArgsSetRenderLayer(game::EntityArgs& args, std::int32_t value)
{ args.render_layer = value; }
bool ArgsGetAsyncSpawn(const game::EntityArgs& args)
{ return args.async_spawn; }
void ArgsSetAsyncSpawn(game::EntityArgs& args, bool value)
{ args.async_spawn = value; }
bool ArgsGetEnableLogging(const game::EntityArgs& args)
{ return args.enable_logging; }
void ArgsSetEnableLogging(game::EntityArgs& args, bool value)
{ args.enable_logging = value; }
// the script variables that the entity gets when it's spawned
template<typename T>
void ArgsSetVar(game::EntityArgs& args, const std::string& name, T value)
{ args.vars[name] = std::move(value); }

// --- GameEvent ---
// The sender and the receiver of an event are strings for the scripts. (The
// events can also name a scene or an entity.)
std::string EventGetFrom(const engine::GameEvent& event)
{
    const auto* text = std::get_if<std::string>(&event.from);
    return text ? *text : std::string();
}
void EventSetFrom(engine::GameEvent& event, const std::string& value)
{ event.from = value; }
std::string EventGetTo(const engine::GameEvent& event)
{
    const auto* text = std::get_if<std::string>(&event.to);
    return text ? *text : std::string();
}
void EventSetTo(engine::GameEvent& event, const std::string& value)
{ event.to = value; }
const std::string& EventGetMessage(const engine::GameEvent& event)
{ return event.message; }
void EventSetMessage(engine::GameEvent& event, const std::string& value)
{ event.message = value; }
template<typename T>
void EventSetValue(engine::GameEvent& event, const std::string& name, T value)
{ event.values[name] = std::move(value); }

} // namespace

void SetC4HostGlobal(const script::Registry& registry, std::vector<script::Slot>* table,
                     const std::string& name, void* object)
{
    if (table->size() != registry.GlobalCount())
        table->assign(registry.GlobalCount(), script::MakeSlot(0));

    uint32_t index = 0;
    if (!registry.FindGlobal(name, &index))
        return;
    // The object of a class that has the predicate (the engine can delete it) is a borrowed reference, the VM clears the
    // references that the scripts keep when the host asks for it. The others live for as long as the scripts run.
    const auto* cls = registry.GetClass(registry.BaseClass(registry.GetGlobal(index).cls));
    ASSERT(cls);
    (*table)[index] = (object && cls->dead) ? script::MakeRefSlot(object, script::BorrowedControl()) : script::MakeSlot(object);
}

void BindC4Game(script::Registry& registry, const ClassLibrary* classlib)
{
    // The libraries that the scripts of the engine have. (The host decides.)
    script::BindMathLibrary(registry);
    BindC4Base(registry);
    BindC4Data(registry);
    BindC4Gfx(registry);
    BindC4Wdk(registry);
    BindC4Util(registry);
    BindC4Uik(registry);

    // The objects of the engine: the scripts get references to them (EntityRef, EntityNodeRef ...). The ones
    // that are killed with the entity have the predicate. The text item is only valid in the function that gets it.
    using script::Usage;
    registry.BindClass<game::Entity, &EntityHasBeenKilled>("Entity", Usage::Ref);
    registry.BindClass<game::EntityNode, &EntityNodeHasBeenKilled>("EntityNode", Usage::Ref);
    registry.BindClass<game::TextItem>("TextItem", Usage::Ref | Usage::Scoped);
    // The scene and the map live for as long as the runtime has its scripts: the runtime throws the scripts (the VMs and
    // the references that they keep) away when the play ends, see C4Runtime::EndPlay.
    registry.BindClass<game::Scene>("Scene", Usage::Ref);
    registry.BindClass<game::Tilemap>("Tilemap", Usage::Ref);

    // The lists of entities that the scene's functions return. The script has a copy.
    registry.BindClass<EntityList>("EntityList", Usage::Value);
    registry.BindMethod<&EntityListCount>("EntityList.Count");
    registry.BindMethod<&EntityListGet>("EntityList.Get");
    registry.BindMethod<script::Overload<EntityList(const std::string&)>(&game::Scene::ListEntitiesByClassName)>("Scene.ListEntitiesByClassName");
    registry.BindMethod<&SceneFindEntityByInstanceName>("Scene.FindEntityByInstanceName");
    registry.BindMethod<&game::Scene::GetNumEntities>("Scene.GetNumEntities");
    registry.BindMethod<&SceneGetEntity>("Scene.GetEntity");
    // The class library is the pointer that the function gets when it is called.
    registry.BindMethod<&SceneSpawnEntity>("Scene.SpawnEntity", classlib);
    // The objects that every script can use by the name.
    registry.BindGlobal<game::Scene>("Scene");
    registry.BindGlobal<game::Tilemap>("Tilemap");
    // The arguments of a new entity. The script makes the object with
    // EntityArgs() and gives it to Scene:SpawnEntity(args, 'Class').
    registry.BindClass<game::EntityArgs>("EntityArgs", Usage::Value);
    registry.BindConstructor<game::EntityArgs>();
    registry.BindField<&ArgsGetName, &ArgsSetName>("EntityArgs.name");
    registry.BindField<&ArgsGetPosition, &ArgsSetPosition>("EntityArgs.position");
    registry.BindField<&ArgsGetScale, &ArgsSetScale>("EntityArgs.scale");
    registry.BindField<&ArgsGetRotation, &ArgsSetRotation>("EntityArgs.rotation");
    registry.BindField<&ArgsGetDelay, &ArgsSetDelay>("EntityArgs.delay");
    registry.BindField<&ArgsGetRenderLayer, &ArgsSetRenderLayer>("EntityArgs.render_layer");
    registry.BindField<&ArgsGetAsyncSpawn, &ArgsSetAsyncSpawn>("EntityArgs.async_spawn");
    registry.BindField<&ArgsGetEnableLogging, &ArgsSetEnableLogging>("EntityArgs.enable_logging");
    registry.BindMethod<&ArgsSetVar<bool>>("EntityArgs.SetVarBool");
    registry.BindMethod<&ArgsSetVar<int>>("EntityArgs.SetVarInt");
    registry.BindMethod<&ArgsSetVar<float>>("EntityArgs.SetVarFloat");
    registry.BindMethod<&ArgsSetVar<std::string>>("EntityArgs.SetVarString");
    registry.BindMethod<&ArgsSetVar<glm::vec2>>("EntityArgs.SetVarVec2");

    // An event for Game:PostEvent.
    registry.BindClass<engine::GameEvent>("GameEvent", Usage::Value);
    registry.BindConstructor<engine::GameEvent>();
    registry.BindField<&EventGetFrom, &EventSetFrom>("GameEvent.from");
    registry.BindField<&EventGetTo, &EventSetTo>("GameEvent.to");
    registry.BindField<&EventGetMessage, &EventSetMessage>("GameEvent.message");
    registry.BindMethod<&EventSetValue<bool>>("GameEvent.SetBool");
    registry.BindMethod<&EventSetValue<int>>("GameEvent.SetInt");
    registry.BindMethod<&EventSetValue<float>>("GameEvent.SetFloat");
    registry.BindMethod<&EventSetValue<std::string>>("GameEvent.SetString");
    registry.BindMethod<&EventSetValue<glm::vec2>>("GameEvent.SetVec2");
    // A script keeps an EntityRef in a variable when it needs to remember an entity. The
    // runtime clears the references to the entities that were killed in EndLoop.

    registry.BindMethod<&EntityGetNode>("Entity.GetNode");
    registry.BindMethod<&game::Entity::GetNumNodes>("Entity.GetNumNodes");
    registry.BindMethod<&game::Entity::GetName>("Entity.GetName");
    registry.BindMethod<&game::Entity::GetClassName>("Entity.GetClassName");
    registry.BindMethod<&game::Entity::GetId>("Entity.GetId");
    registry.BindMethod<&game::Entity::Die>("Entity.Die");
    registry.BindMethod<&game::Entity::IsDying>("Entity.IsDying");
    registry.BindMethod<&game::Entity::HasBeenKilled>("Entity.HasBeenKilled");

    // The nodes. Some of the functions have an overload that takes the numbers
    // separately, the script uses the one with a vector.
    using game::EntityNode;
    registry.BindMethod<&EntityNode::GetName>("EntityNode.GetName");
    registry.BindMethod<&EntityNode::GetTranslation>("EntityNode.GetTranslation");
    registry.BindMethod<script::Overload<void(glm::vec2) noexcept>(&EntityNode::SetTranslation)>("EntityNode.SetTranslation");
    registry.BindMethod<&EntityNode::GetScale>("EntityNode.GetScale");
    registry.BindMethod<script::Overload<void(glm::vec2) noexcept>(&EntityNode::SetScale)>("EntityNode.SetScale");
    registry.BindMethod<&EntityNode::GetSize>("EntityNode.GetSize");
    registry.BindMethod<script::Overload<void(const glm::vec2&) noexcept>(&EntityNode::SetSize)>("EntityNode.SetSize");
    registry.BindMethod<&EntityNode::GetRotation>("EntityNode.GetRotation");
    registry.BindMethod<&EntityNode::SetRotation>("EntityNode.SetRotation");
    registry.BindMethod<&EntityNode::HasTextItem>("EntityNode.HasTextItem");
    // nil when the node has no text item.
    registry.BindMethod<&EntityNodeGetTextItem>("EntityNode.GetTextItem");

    using game::TextItem;
    registry.BindMethod<&TextItem::GetText>("TextItem.GetText");
    registry.BindMethod<script::Overload<void(const std::string&)>(&TextItem::SetText)>("TextItem.SetText");
    registry.BindMethod<&TextItem::GetFontName>("TextItem.GetFontName");
    registry.BindMethod<&TextItem::GetFontSize>("TextItem.GetFontSize");
    registry.BindMethod<&TextItem::GetLineHeight>("TextItem.GetLineHeight");
    registry.BindMethod<&TextItem::GetLayer>("TextItem.GetLayer");
}

script::SelfDesc DescribeC4Entity(const game::EntityClass& klass)
{
    using script::Type;
    using script::TypeDesc;

    script::SelfDesc desc;
    desc.type_name = "Entity";

    // The callbacks have the same names and arguments as in the other runtimes.
    // The time is in seconds.
    const TypeDesc entity {Type::Object, "EntityRef"};
    const TypeDesc scene  {Type::Object, "SceneRef"};
    const TypeDesc map    {Type::Object, "TilemapRef"};
    // The time is a double like it is in the other runtimes. A float runs out
    // of milliseconds after a few hours.
    const TypeDesc number {Type::Double, ""};
    desc.callbacks.push_back({"BeginPlay",  {entity, scene, map}});
    desc.callbacks.push_back({"EndPlay",    {entity, scene, map}});
    desc.callbacks.push_back({"Update",     {entity, number, number}});
    desc.callbacks.push_back({"Tick",       {entity, number, number}});
    desc.callbacks.push_back({"PostUpdate", {entity, number}});

    for (size_t i=0; i<klass.GetNumScriptVars(); ++i)
    {
        const auto& var = klass.GetScriptVar(i);
        std::shared_ptr<script::Property> property;
        const auto make = [&var, &property](auto type_tag) {
            using T = decltype(type_tag);
            if (var.IsArray())
                property = std::make_shared<EntityArrayProperty<T>>(var);
            else property = std::make_shared<EntityProperty<T>>(var);
        };
        const char* unsupported = nullptr;
        switch (var.GetType())
        {
            case game::ScriptVar::Type::Boolean: make(bool());           break;
            case game::ScriptVar::Type::Integer: make(int32_t());        break;
            case game::ScriptVar::Type::Float:   make(float());          break;
            case game::ScriptVar::Type::Vec2:    make(glm::vec2());      break;
            case game::ScriptVar::Type::Vec3:    make(glm::vec3());      break;
            case game::ScriptVar::Type::Vec4:    make(glm::vec4());      break;
            case game::ScriptVar::Type::String:  make(std::string());    break;
            case game::ScriptVar::Type::Color:   make(base::Color4f());  break;
            case game::ScriptVar::Type::EntityReference:     unsupported = "entity reference";      break;
            case game::ScriptVar::Type::EntityNodeReference: unsupported = "entity node reference"; break;
            case game::ScriptVar::Type::MaterialReference:   unsupported = "material reference";    break;
        }
        if (property)
            desc.properties.push_back(std::move(property));
        else
        {
            script::UnsupportedProperty missing;
            missing.name      = var.GetName();
            missing.type_name = unsupported ? unsupported : "unknown";
            if (var.IsArray())
                missing.type_name = std::string("array of ") + missing.type_name;
            desc.unsupported.push_back(std::move(missing));
        }
    }
    return desc;
}

} // namespace
