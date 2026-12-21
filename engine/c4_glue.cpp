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
// A property is a script variable of the entity's class. The script refers to
// it by the index that it has in the class. The class has the name of the
// variable, the entity has its own copy of the value unless the variable is
// read-only in which case the class's variable is the value.
//
// todo: this finds the variable by its name on every access, which is as slow
// as it is in the Lua. An indexed accessor in the Entity would make it a
// plain array access.
const game::ScriptVar& GetVar(const game::Entity* entity, unsigned index)
{
    const auto& klass = entity->GetClass();
    ASSERT(index < klass.GetNumScriptVars());
    const auto& name = klass.GetScriptVar(index).GetName();
    const auto* var = entity->FindScriptVarByName(name);
    ASSERT(var);
    return *var;
}

template<typename T>
T GetProperty(game::Entity* entity, unsigned index)
{ return GetVar(entity, index).GetValue<T>(); }

template<typename T>
void SetProperty(game::Entity* entity, unsigned index, T value)
{ GetVar(entity, index).SetValue<T>(std::move(value)); }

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

    // the property accessors, one for each type of the values.
    registry.BindMethod<&GetProperty<bool>>("Entity.GetProperty_bool");
    registry.BindMethod<&GetProperty<int>>("Entity.GetProperty_int");
    registry.BindMethod<&GetProperty<float>>("Entity.GetProperty_float");
    registry.BindMethod<&GetProperty<glm::vec2>>("Entity.GetProperty_vec2");
    registry.BindMethod<&GetProperty<glm::vec3>>("Entity.GetProperty_vec3");
    registry.BindMethod<&GetProperty<glm::vec4>>("Entity.GetProperty_vec4");
    registry.BindMethod<&GetProperty<std::string>>("Entity.GetProperty_string");
    registry.BindMethod<&SetProperty<std::string>>("Entity.SetProperty_string");
    registry.BindMethod<&SetProperty<bool>>("Entity.SetProperty_bool");
    registry.BindMethod<&SetProperty<int>>("Entity.SetProperty_int");
    registry.BindMethod<&SetProperty<float>>("Entity.SetProperty_float");
    registry.BindMethod<&SetProperty<glm::vec2>>("Entity.SetProperty_vec2");
    registry.BindMethod<&SetProperty<glm::vec3>>("Entity.SetProperty_vec3");
    registry.BindMethod<&SetProperty<glm::vec4>>("Entity.SetProperty_vec4");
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

        script::PropertyDesc property;
        property.name      = var.GetName();
        property.read_only = var.IsReadOnly();

        const char* name = "";
        Type type = Type::Void;
        switch (var.GetType())
        {
            case game::ScriptVar::Type::Boolean: type = Type::Bool;  name = "bool";  break;
            case game::ScriptVar::Type::Integer: type = Type::Int;   name = "int";   break;
            case game::ScriptVar::Type::Float:   type = Type::Float; name = "float"; break;
            case game::ScriptVar::Type::Vec2:    type = Type::Vec2;  name = "vec2";  break;
            case game::ScriptVar::Type::Vec3:    type = Type::Vec3;  name = "vec3";  break;
            case game::ScriptVar::Type::Vec4:    type = Type::Vec4;  name = "vec4";  break;
            case game::ScriptVar::Type::String:  type = Type::String; name = "string"; break;
            case game::ScriptVar::Type::Color:   name = "color";  break;
            case game::ScriptVar::Type::EntityReference:     name = "entity reference";      break;
            case game::ScriptVar::Type::EntityNodeReference: name = "entity node reference"; break;
            case game::ScriptVar::Type::MaterialReference:   name = "material reference";    break;
        }
        property.type_name = name;
        // arrays can be declared but not used yet
        if (var.IsArray())
            property.type_name = std::string("array of ") + name;
        else property.type = type;
        desc.properties.push_back(std::move(property));
    }
    return desc;
}

} // namespace
