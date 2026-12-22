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

#include <fstream>
#include <stdexcept>
#include <string>

#include "base/test_minimal.h"
#include "base/test_float.h"
#include "base/utility.h"
#include "base/color4f.h"
#include "base/logging.h"
#include "engine/c4_game_runtime.h"
#include "engine/c4_glue.h"
#include "engine/classlib.h"
#include "engine/context.h"
#include "engine/event.h"
#include "engine/state.h"
#include "engine/loader.h"
#include "game/entity.h"
#include "game/entity_class.h"
#include "game/entity_node.h"
#include "game/entity_node_text_item.h"
#include "game/scene.h"
#include "game/scriptvar.h"
#include "graphics/material_class.h"
#include "script/compiler.h"
#include "script/vm.h"
#include "uikit/widget.h"
#include "uikit/widget_def.h"
#include "uikit/window.h"

// The tests of the C4 runtime and of the game's API for C4 scripts.
// The scripts are written to files and loaded the way the engine loads them.

class TestData : public engine::EngineData {
public:
    explicit TestData(const std::string& file) : mName(file)
    { mData = base::LoadBinaryFile(file); }
    const void* GetData() const override
    { return mData.empty() ? "" : &mData[0]; }
    std::size_t GetByteSize() const override
    { return mData.size(); }
    std::string GetSourceName() const override
    { return mName; }
private:
    const std::string mName;
    std::vector<char> mData;
};

// The script file id of a class is the name of the file. A script without
// an extension is a C4 script.
class TestLoader : public engine::Loader {
public:
    // The URIs of the test are app://file, the file is in the current directory.
    EngineDataHandle LoadEngineDataUri(const std::string& uri) const override
    {
        if (!base::StartsWith(uri, "app://"))
            return nullptr;
        return LoadEngineDataFile(uri.substr(6));
    }
    EngineDataHandle LoadEngineDataFile(const std::string& filename) const override
    {
        std::ifstream in(filename, std::ios::binary);
        if (!in)
            return nullptr;
        return std::make_shared<TestData>(filename);
    }
    EngineDataHandle LoadEngineDataId(const std::string& id) const override
    {
        if (base::StartsWith(id, "this-file-doesnt-exist"))
            return nullptr;
        if (base::EndsWith(id, ".lua") || base::EndsWith(id, ".c4"))
            return std::make_shared<TestData>(id);
        return std::make_shared<TestData>(id + ".c4");
    }
};

namespace {

std::shared_ptr<game::EntityClass> MakeClass(const std::string& name, const std::string& script)
{
    auto klass = std::make_shared<game::EntityClass>();
    klass->SetName(name);
    klass->SetC4ScriptId(script);
    klass->SetFlag(game::EntityClass::Flags::UpdateEntity, true);
    klass->SetFlag(game::EntityClass::Flags::TickEntity, true);
    klass->SetFlag(game::EntityClass::Flags::PostUpdate, true);

    game::EntityNodeClass node;
    node.SetName("body");
    node.SetTranslation(glm::vec2(1.0f, 2.0f));
    node.SetSize(glm::vec2(10.0f, 20.0f));
    klass->LinkChild(nullptr, klass->AddNode(node));

    klass->AddScriptVar(game::ScriptVar("velocity", glm::vec2(1.0f, 2.0f), false));
    klass->AddScriptVar(game::ScriptVar("position3", glm::vec3(1.0f, 2.0f, 3.0f), false));
    klass->AddScriptVar(game::ScriptVar("tint", glm::vec4(0.1f, 0.2f, 0.3f, 0.4f), false));
    klass->AddScriptVar(game::ScriptVar("speed", 4.0f, false));
    klass->AddScriptVar(game::ScriptVar("count", 0, false));
    klass->AddScriptVar(game::ScriptVar("enabled", true, false));
    klass->AddScriptVar(game::ScriptVar("limit", 0.5f, true));
    klass->AddScriptVar(game::ScriptVar("label", std::string("hello"), false));
    return klass;
}

void WriteScript(const std::string& name, const std::string& source)
{
    TEST_REQUIRE(base::OverwriteTextFile(name + ".c4", source));
}

// A scene with the given entities (named a, b, c, ...)
struct World {
    explicit World(std::vector<std::shared_ptr<game::EntityClass>> classes)
    {
        char name = 'a';
        for (const auto& klass : classes)
        {
            game::EntityPlacement placement;
            placement.SetName(std::string(1, name++));
            placement.SetEntity(klass);
            scene_class.LinkChild(nullptr, scene_class.PlaceEntity(placement));
        }
        scene = std::make_unique<game::Scene>(scene_class);
    }
    game::Entity* Get(const std::string& name)
    {
        auto* entity = scene->FindEntityByInstanceName(name);
        TEST_REQUIRE(entity);
        return entity;
    }
    game::SceneClass scene_class;
    std::unique_ptr<game::Scene> scene;
};

// Returns the error that the runtime throws when it begins to play, or
// an empty string if it plays.
std::string PlayError(const std::string& source, const std::string& name = "c4_error_test")
{
    WriteScript(name, source);
    World world({MakeClass("error_entity", name)});
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    try
    {
        runtime.BeginPlay(world.scene.get(), nullptr);
        runtime.Update(0.0, 0.1);
    }
    catch (const engine::C4RuntimeError& error)
    {
        return error.what();
    }
    return "";
}

bool Contains(const std::string& text, const std::string& part)
{ return text.find(part) != std::string::npos; }

template<typename T>
std::vector<T> GetArrayVar(const game::Entity* entity, const char* name)
{
    const auto* var = entity->FindScriptVarByName(name);
    TEST_REQUIRE(var);
    return var->GetArray<T>();
}

} // namespace

void unit_test_c4_entity_lifecycle()
{
    TEST_CASE(test::Type::Feature)

    WriteScript("c4_lifecycle", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            e.count = 100
        end
        function Update(EntityRef e, double game_time, double dt)
            e.velocity = e.velocity * (1.0 + float(dt))
            e.count = e.count + 1
            if e.enabled then
                e.speed = e.speed + e.limit
            end
            EntityNodeRef node = e:GetNode(0u)
            node:SetTranslation(e.velocity)
            node:SetRotation(float(game_time))
        end
        function Tick(EntityRef e, double game_time, double dt)
            e.count = e.count + 1000
        end
        function PostUpdate(EntityRef e, double game_time)
            e.speed = e.speed * 2.0
        end
        function EndPlay(EntityRef e, SceneRef scene, TilemapRef map)
            e.count = -1
        end
    )");

    World world({MakeClass("lifecycle", "c4_lifecycle")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);

    runtime.BeginPlay(world.scene.get(), nullptr);
    TEST_REQUIRE(entity->GetVar<int>("count") == 100);

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.5, 0.25);
    TEST_REQUIRE(entity->GetVar<int>("count") == 101);
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(1.0f, 2.0f) * 1.25f);
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 4.5f));
    TEST_REQUIRE(entity->GetNode(0).GetTranslation() == glm::vec2(1.0f, 2.0f) * 1.25f);
    TEST_REQUIRE(real::equals(entity->GetNode(0).GetRotation(), 0.5f));

    runtime.Tick(0.5, 0.25);
    TEST_REQUIRE(entity->GetVar<int>("count") == 1101);
    runtime.PostUpdate(0.75);
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 9.0f));

    // An entity that is killed is flagged as killed in the next iteration of the
    // loop. The end of the play is called for it then, before it is deleted.
    world.scene->KillEntity(entity);
    runtime.EndLoop();
    TEST_REQUIRE(entity->GetVar<int>("count") == 1101);
    world.scene->EndLoop();

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.EndLoop();
    TEST_REQUIRE(entity->GetVar<int>("count") == -1);
    world.scene->EndLoop();

    runtime.EndPlay(world.scene.get(), nullptr);
}

void unit_test_c4_shared_script_state()
{
    TEST_CASE(test::Type::Feature)

    // The entities of a class share the script, and with it the script's
    // own variables. The entities of another class have their own.
    const char* source = R"(
        int calls = 0
        function Update(EntityRef e, double game_time, double dt)
            calls = calls + 1
            e.count = calls
        end
    )";
    WriteScript("c4_shared", source);
    auto class_a = MakeClass("class_a", "c4_shared");
    auto class_b = MakeClass("class_b", "c4_shared");
    // entities a, b are the first class and c is of the second
    World world({class_a, class_a, class_b});

    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(world.Get("a")->GetVar<int>("count") == 1);
    TEST_REQUIRE(world.Get("b")->GetVar<int>("count") == 2);
    TEST_REQUIRE(world.Get("c")->GetVar<int>("count") == 1);
    runtime.Update(0.1, 0.1);
    TEST_REQUIRE(world.Get("a")->GetVar<int>("count") == 3);
    TEST_REQUIRE(world.Get("b")->GetVar<int>("count") == 4);
    TEST_REQUIRE(world.Get("c")->GetVar<int>("count") == 2);

    // the variables are reset when the play begins again
    runtime.EndPlay(world.scene.get(), nullptr);
    runtime.BeginPlay(world.scene.get(), nullptr);
    runtime.Update(0.2, 0.1);
    TEST_REQUIRE(world.Get("a")->GetVar<int>("count") == 1);
}

void unit_test_c4_property_types()
{
    TEST_CASE(test::Type::Feature)

    WriteScript("c4_props", R"(
        function Update(EntityRef e, double game_time, double dt)
            e.enabled = not e.enabled
            e.count = e.count * 2 + 1
            e.speed = e.speed + 0.25
            e.velocity = vec2(e.velocity.y, e.velocity.x)
            e.position3 = e.position3 + vec3(1.0, 1.0, 1.0)
            e.tint = vec4(e.tint.w, e.tint.z, e.tint.y, e.tint.x)
            -- the read only variable can be read
            e.speed = e.speed + e.limit
        end
    )");

    World world({MakeClass("props", "c4_props")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(entity->GetVar<bool>("enabled") == false);
    TEST_REQUIRE(entity->GetVar<int>("count") == 1);
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 4.75f));
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(2.0f, 1.0f));
    TEST_REQUIRE(entity->GetVar<glm::vec3>("position3") == glm::vec3(2.0f, 3.0f, 4.0f));
    TEST_REQUIRE(entity->GetVar<glm::vec4>("tint") == glm::vec4(0.4f, 0.3f, 0.2f, 0.1f));
    runtime.Update(0.1, 0.1);
    TEST_REQUIRE(entity->GetVar<bool>("enabled") == true);
    TEST_REQUIRE(entity->GetVar<int>("count") == 3);
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(1.0f, 2.0f));

    // the value of the read-only variable comes from the class
    // and the other variables of the entity are its own.
    World other({MakeClass("props", "c4_props")});
    TEST_REQUIRE(other.Get("a")->GetVar<int>("count") == 0);
}

void unit_test_c4_array_properties()
{
    TEST_CASE(test::Type::Feature)

    const auto make = [](const std::string& script) {
        auto klass = MakeClass("arrays", script);
        klass->AddScriptVar(game::ScriptVar("weights", std::vector<float>{1.0f, 2.0f, 3.0f}, false));
        klass->AddScriptVar(game::ScriptVar("offsets", std::vector<glm::vec2>{glm::vec2(1.0f, 2.0f), glm::vec2(3.0f, 4.0f)}, false));
        klass->AddScriptVar(game::ScriptVar("steps", std::vector<int>{10, 20}, false));
        klass->AddScriptVar(game::ScriptVar("names", std::vector<std::string>{"a", "b"}, false));
        klass->AddScriptVar(game::ScriptVar("fixed", std::vector<int>{7, 8, 9}, true));
        klass->AddScriptVar(game::ScriptVar("shade", base::Color4f(0.25f, 0.5f, 0.75f, 1.0f), false));
        return klass;
    };

    WriteScript("c4_array_props", R"(
        function Update(EntityRef e, double game_time, double dt)
            e.weights[1] = e.weights[0] + e.weights[2]
            e.weights[2] += 1.0
            e.offsets[1].x = 5.0
            e.offsets[0] = e.offsets[1]
            e.steps[0] = e.steps[1] + e.fixed[2]
            e.names[1] = e.names[0] .. 'x'
            Color4f c = e.shade
            e.shade = Color4f(c:GetBlue(), c:GetGreen(), c:GetRed(), 1.0)
            unsigned i = 2u
            e.steps[i - 1u] += 1
        end
    )");

    World world({make("c4_array_props")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    runtime.Update(0.0, 0.1);

    const auto weights = GetArrayVar<float>(entity, "weights");
    TEST_REQUIRE(weights == std::vector<float>({1.0f, 4.0f, 4.0f}));
    TEST_REQUIRE(GetArrayVar<glm::vec2>(entity, "offsets") == std::vector<glm::vec2>({glm::vec2(5.0f, 4.0f), glm::vec2(5.0f, 4.0f)}));
    TEST_REQUIRE(GetArrayVar<int>(entity, "steps") == std::vector<int>({29, 21}));
    TEST_REQUIRE(GetArrayVar<std::string>(entity, "names") == std::vector<std::string>({"a", "ax"}));
    const auto shade = entity->GetVar<base::Color4f>("shade");
    TEST_REQUIRE(real::equals(shade.Red(), 0.75f) && real::equals(shade.Blue(), 0.25f));

    // the problems that the compiler can see
    const auto body = [](const std::string& statements) {
        return "function Update(EntityRef e, double game_time, double dt)\n" + statements + "\nend\n";
    };
    const auto error_of = [&](const std::string& statements) {
        WriteScript("c4_array_props_error", body(statements));
        World w({make("c4_array_props_error")});
        TestLoader l;
        engine::C4Runtime rt(nullptr, ".");
        rt.SetDataLoader(&l);
        try { rt.BeginPlay(w.scene.get(), nullptr); rt.Update(0.0, 0.1); }
        catch (const engine::C4RuntimeError& error) { return std::string(error.what()); }
        return std::string();
    };
    TEST_REQUIRE(Contains(error_of("e.weights[3] = 1.0"), "the index 3 is out of range, the property 'weights' has 3 elements"));
    TEST_REQUIRE(Contains(error_of("e.weights = 1.0"), "the property 'weights' is an array of 3 elements, use an index"));
    TEST_REQUIRE(Contains(error_of("float x = e.speed[0]"), "the property 'speed' is not an array"));
    TEST_REQUIRE(Contains(error_of("e.fixed[0] = 1"), "the property 'fixed' is read-only"));
    TEST_REQUIRE(Contains(error_of("e.shade = 1.0"), "the value assigned to 'shade' must be Color4f but it is float"));
    // a run time index that is not valid is an error of the script
    TEST_REQUIRE(Contains(error_of("unsigned i = 4u\nfloat x = e.weights[i]"), "the index 4 is out of range, the property 'weights' has 3 elements"));

    // The class changed after the script was compiled, here a variable of the class was removed. The
    // script is stopped with an error, the engine goes on.
    WriteScript("c4_array_props_stale", R"(
        function Update(EntityRef e, double game_time, double dt)
            e.steps[0] = e.fixed[1]
        end
    )");
    auto klass = make("c4_array_props_stale");
    World stale({klass});
    TestLoader stale_loader;
    engine::C4Runtime stale_runtime(nullptr, ".");
    stale_runtime.SetDataLoader(&stale_loader);
    stale_runtime.BeginPlay(stale.scene.get(), nullptr);
    stale_runtime.Update(0.0, 0.1);
    TEST_REQUIRE(GetArrayVar<int>(stale.Get("a"), "steps")[0] == 8);
    for (size_t i=0; i<klass->GetNumScriptVars(); ++i)
    {
        if (klass->GetScriptVar(i).GetName() == "fixed")
        {
            klass->DeleteScriptVar(i);
            break;
        }
    }
    std::string stale_error;
    try { stale_runtime.Update(0.1, 0.1); }
    catch (const engine::C4RuntimeError& error) { stale_error = error.what(); }
    TEST_REQUIRE(Contains(stale_error, "property 'fixed': the variable 'fixed' does not exist anymore"));
}

void unit_test_c4_self_and_other_entities()
{
    TEST_CASE(test::Type::Feature)

    // Self is the entity that the script runs for, in any function.
    // It can be passed on as an Entity but not the other way around.
    WriteScript("c4_self", R"(
        function Boost(Self e, float amount)
            e.speed = e.speed + amount
        end
        function CountNodes(EntityRef other) : unsigned
            return other:GetNumNodes()
        end
        function Update(EntityRef e, double game_time, double dt)
            Boost(e, 2.0)
            e.count = int(CountNodes(e))
            EntityRef same = e
            same:Die()
        end
    )");
    World world({MakeClass("self", "c4_self")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 6.0f));
    TEST_REQUIRE(entity->GetVar<int>("count") == 1);
    TEST_REQUIRE(entity->IsDying());

    // the properties of the other entities are not known.
    const auto error = PlayError(R"(
        function Look(EntityRef other) : float
            return other.speed
        end
        function Update(EntityRef e, double game_time, double dt)
            e.speed = Look(e)
        end
    )");
    TEST_REQUIRE(Contains(error, "the type 'EntityRef' has no field 'speed'"));
    TEST_REQUIRE(Contains(error, "c4_error_test.c4:3:"));
}

void unit_test_c4_script_errors()
{
    TEST_CASE(test::Type::Feature)

    const auto body = [](const std::string& statements) {
        return "function Update(EntityRef e, double game_time, double dt)\n" + statements + "\nend\n";
    };

    // the whole program is fine
    TEST_REQUIRE(PlayError(body("e.speed = 1.0")) == "");
    // a script without any callbacks is fine too
    TEST_REQUIRE(PlayError("int nothing = 1\n") == "");

    struct Case {
        const char* statements;
        const char* message;
    };
    const Case cases[] = {
        {"e.limit = 1.0",           "the property 'limit' is read-only"},
        {"e.count = 1.5",           "the value assigned to 'count' must be int but it is float"},
        {"e.speed = 1",             "the value assigned to 'speed' must be float but it is int"},
        {"e.nothing = 1",           "there is no property 'nothing'"},
        {"float x = e.nothing",     "there is no property 'nothing'"},
        {"int x = e.speed",         "the value of 'x' must be int but it is float"},
        {"e.velocity = vec3(1.0, 1.0, 1.0)", "must be vec2 but it is vec3"},
        {"e.label = 1",             "the value assigned to 'label' must be string but it is int (convert it with tostring(...))"},
        {"float x = e.label",       "the value of 'x' must be float but it is string"},
        {"float x = e.speed.y",     "the type 'float' has no field 'y'"},
        {"e:Nothing()",             "the type 'Self' has no method 'Nothing'"},
        {"e:GetNode(1.5)",          "argument 1 of 'Entity.GetNode' must be unsigned but it is float (convert it with unsigned(int(...)))"},
        {"EntityNodeRef n = e:GetNumNodes()", "the value of 'n' must be EntityNodeRef but it is unsigned"},
    };
    for (const auto& c : cases)
    {
        const auto error = PlayError(body(c.statements));
        if (!Contains(error, c.message))
            std::fprintf(stderr, "'%s': expected '%s' got '%s'\n", c.statements, c.message, error.c_str());
        TEST_REQUIRE(Contains(error, c.message));
        TEST_REQUIRE(Contains(error, "c4_error_test.c4:"));
    }

    // color is not a type of the language, so it is unknown until the host defines it
    TEST_REQUIRE(Contains(PlayError(body("color c = e.tint")), "unknown type 'color'"));

    // the callbacks have to be declared the way the engine calls them.
    TEST_REQUIRE(Contains(PlayError("function Update(EntityRef e, double dt) end"),
                          "'Update' is called by the engine so it must be declared as Update(EntityRef, double, double)"));
    TEST_REQUIRE(Contains(PlayError("function Update(float e, double t, double dt) end"),
                          "must be declared as Update(EntityRef, double, double)"));
    TEST_REQUIRE(Contains(PlayError("function Update(EntityRef e, int t, double dt) end"),
                          "must be declared as Update(EntityRef, double, double)"));
    TEST_REQUIRE(Contains(PlayError("function Update(EntityRef e, double t, double dt) : int return 1 end"),
                          "must be declared as Update(EntityRef, double, double)"));
    TEST_REQUIRE(Contains(PlayError("function BeginPlay(EntityRef e, SceneRef s) end"),
                          "must be declared as BeginPlay(EntityRef, SceneRef, TilemapRef)"));
    TEST_REQUIRE(Contains(PlayError("function PostUpdate(EntityRef e) end"),
                          "must be declared as PostUpdate(EntityRef, double)"));
    TEST_REQUIRE(PlayError("function BeginPlay(Self e, SceneRef s, TilemapRef m) end") == "");

    // a script file that doesn't exist is not an error that is thrown.
    {
        World world({MakeClass("missing", "this-file-doesnt-exist")});
        TestLoader loader;
        engine::C4Runtime runtime(nullptr, ".");
        runtime.SetDataLoader(&loader);
        runtime.BeginPlay(world.scene.get(), nullptr);
        runtime.Update(0.0, 0.1);
    }
}

void unit_test_c4_other_runtimes_scripts()
{
    TEST_CASE(test::Type::Feature)

    // The Lua script of a class is not a C4 script. The runtime leaves it alone.
    TEST_REQUIRE(base::OverwriteTextFile("c4_not_c4.lua", "function Update(entity, t, dt)\n  entity.count = 1\nend\n"));
    auto lua_class = MakeClass("lua_entity", "");
    lua_class->SetScriptFileId("c4_not_c4.lua");
    World world({lua_class});
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(world.Get("a")->GetVar<int>("count") == 0);
}

void unit_test_c4_include()
{
    TEST_CASE(test::Type::Feature)

    // The scripts that are included are looked up from the script path.
    // A script with a syntax error says in which file the error is.
    WriteScript("c4_common_test", "float Twice(float x) : float return x * 2.0 end\n");
    {
        const auto error = PlayError("include('c4_common_test')\nfunction Update(EntityRef e, double t, double dt) end");
        TEST_REQUIRE(Contains(error, "c4_common_test:1:"));
    }
    // a script that doesn't exist
    {
        const auto error = PlayError("include('c4_does_not_exist')\nfunction Update(EntityRef e, double t, double dt) end");
        TEST_REQUIRE(Contains(error, "cannot load the script 'c4_does_not_exist'"));
    }
    WriteScript("c4_common_test", "function Twice(float x) : float return x * 2.0 end\nfloat bonus = 1.5\n");
    WriteScript("c4_include", R"(
        include('c4_common_test')
        function Update(EntityRef e, double game_time, double dt)
            e.speed = Twice(e.speed) + bonus
        end
    )");
    World world({MakeClass("include", "c4_include")});
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(real::equals(world.Get("a")->GetVar<float>("speed"), 9.5f));

    // an include can be a URI that the data loader resolves (with or without the extension)
    WriteScript("c4_include_uri", R"(
        include('app://c4_common_test')
        function Update(EntityRef e, double game_time, double dt)
            e.speed = Twice(e.speed) + bonus
        end
    )");
    {
        World uri_world({MakeClass("include_uri", "c4_include_uri")});
        engine::C4Runtime uri_runtime(nullptr, ".");
        uri_runtime.SetDataLoader(&loader);
        uri_runtime.BeginPlay(uri_world.scene.get(), nullptr);
        uri_runtime.Update(0.0, 0.1);
        TEST_REQUIRE(real::equals(uri_world.Get("a")->GetVar<float>("speed"), 9.5f));
    }
    {
        const auto error = PlayError("include('app://c4_does_not_exist.c4')\nfunction Update(EntityRef e, double t, double dt) end");
        TEST_REQUIRE(Contains(error, "cannot load the script 'app://c4_does_not_exist.c4'"));
    }

    // an error in the included script says where it is.
    TEST_REQUIRE(base::OverwriteTextFile("c4_common_broken.c4", "function Bad() : int\n  return 1.5\nend\n"));
    const auto error = PlayError("include('c4_common_broken')\nfunction Update(EntityRef e, double t, double dt) end");
    TEST_REQUIRE(Contains(error, "c4_common_broken:2:10:"));
    TEST_REQUIRE(Contains(error, "the returned value must be int"));
}

// The base library: the geometry types, the color, the math functions and the logging.
void unit_test_c4_base_library()
{
    TEST_CASE(test::Type::Feature)

    WriteScript("c4_base_library", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            FPoint a = FPoint(1.0, 2.0)
            FPoint b = FPoint(4.0, 6.0)
            FPoint c = a + b - FPoint(1.0, 1.0)
            e.speed = a:Distance(b) + c:GetX()
            if base.PointDistance(a, b) ~= a:Distance(b) or base.PointSquareDistance(a, b) ~= a:SquareDistance(b) then e.enabled = false end
            if base.PointDistance(a, b) ~= 5.0 or base.PointSquareDistance(a, b) ~= 25.0 then e.enabled = false end

            FRect r = FRect(10.0, 20.0, 100.0, 50.0)
            r:Move(FPoint(1.0, 2.0))
            r:Resize(vec2(30.0, 40.0))
            r:Grow(1.0, 1.0)
            FPoint center = r:GetCenter()
            e.velocity = vec2(center:GetX(), r:GetWidth())

            FRect q1, FRect q2, FRect q3, FRect q4 = r:GetQuadrants()
            FPoint p1, FPoint p2, _, _ = r:GetCorners()
            FSize size = FSize(2.0, 3.0) * 2.0 + FSize(1.0, 1.0)
            double low = 0.0
            double high = 1.5
            double value = 9.0
            double clamped = base.clamp(low, high, value)
            double wrapped = base.wrap(low, 10.0 + low, 3.0 + low)
            unsigned ulow = 2u
            unsigned uhigh = 5u
            unsigned uclamped = base.clamp(ulow, uhigh, 9u) + base.wrap(ulow, uhigh, 1u)
            e.count = int(clamped * 10.0 + wrapped) - 18 + int(uclamped) - 10 + base.clamp(0, 10, 25) + int(q1:GetWidth() + q4:GetWidth()) + int(size:GetHeight())
            if not r:TestPoint(5.0, 5.0) or r:TestPoint(vec2(100.0, 100.0)) then e.enabled = false end
            if not r:TestPoint(FPoint(5.0, 5.0)) or not r:TestIntersect(r) then e.enabled = false end

            FRect ra = FRect(0.0, 0.0, 10.0, 10.0)
            FRect rb = FRect(5.0, 5.0, 10.0, 10.0)
            FRect rc = FRect(50.0, 50.0, 1.0, 1.0)
            FRect overlap = base.IntersectRect(ra, rb)
            FRect both = base.CombineRect(ra, rb)
            if not base.TestRectIntersection(ra, rb) or base.TestRectIntersection(ra, rc) then e.enabled = false end
            if overlap:GetX() ~= 5.0 or overlap:GetWidth() ~= 5.0 or both:GetWidth() ~= 15.0 or both:GetHeight() ~= 15.0 then e.enabled = false end
            if overlap:GetX() ~= ra:Intersect(rb):GetX() or both:GetWidth() ~= ra:Combine(rb):GetWidth() then e.enabled = false end

            if tostring(FPoint(1.0, 2.0)) ~= FPoint(1.0, 2.0):ToString() or tostring(FSize(3.0, 4.0)) ~= FSize(3.0, 4.0):ToString() then e.enabled = false end
            if tostring(ra) ~= ra:ToString() or tostring(Color4f(Color.Red)) ~= Color4f(Color.Red):ToString() then e.enabled = false end
            if tostring(FPoint(1.0, 2.0)) == '' or tostring(ra) == '' or tostring(rb) == tostring(ra) then e.enabled = false end

            Color4f red = Color4f(Color.Red)
            Color4f half = Color4f(1.0, 0.5, 0.0, 1.0) * 0.5
            Color4f bytes = Color4f(255, 0, 0, 255)
            half:SetBlue(1.0)
            e.tint = vec4(red:GetRed() + bytes:GetRed(), half:GetGreen(), half:GetBlue(), half:GetAlpha())
            bool hex_ok, Color4f hex = base.ColorFromHex('#ff800080')
            bool hex_ok_rgb, Color4f hex_rgb = base.ColorFromHex('#00ff00')
            bool hex_bad, Color4f hex_none = base.ColorFromHex('nonsense')
            bool name_ok, Color4f named = base.ColorFromString('Red')
            bool name_bad, Color4f unnamed = base.ColorFromString('NoSuchColor')
            if not name_ok or name_bad or named:GetRed() ~= 1.0 or named:GetGreen() ~= 0.0 or unnamed:GetAlpha() ~= Color4f():GetAlpha() then e.enabled = false end
            if tostring(named) ~= tostring(Color4f(Color.Red)) then e.enabled = false end
            if not hex_ok or not hex_ok_rgb or hex_bad then e.enabled = false end
            if hex:GetRed() ~= 1.0 or hex:GetAlpha() > 0.51 or hex:GetAlpha() < 0.5 or hex_rgb:GetAlpha() ~= 1.0 or hex_rgb:GetGreen() ~= 1.0 then e.enabled = false end
            if hex_none:GetAlpha() ~= Color4f():GetAlpha() then e.enabled = false end
            -- lerp, rand and signum (they are util functions in Lua)
            vec2 mixed = base.lerp(vec2(0.0, 10.0), vec2(10.0, 20.0), 0.5)
            Color4f faded = base.lerp(Color4f(0.0, 0.0, 0.0, 1.0), Color4f(1.0, 0.5, 0.0, 1.0), 0.5)
            if base.lerp(0.0, 10.0, 0.25) ~= 2.5 or mixed.x ~= 5.0 or mixed.y ~= 15.0 then e.enabled = false end
            if base.lerp(vec3(0.0, 0.0, 0.0), vec3(2.0, 4.0, 6.0), 0.5).z ~= 3.0 or base.lerp(vec4(0.0, 0.0, 0.0, 0.0), vec4(2.0, 4.0, 6.0, 8.0), 0.5).w ~= 4.0 then e.enabled = false end
            if faded:GetRed() ~= 0.5 or faded:GetGreen() ~= 0.25 then e.enabled = false end
            if base.signum(-2.5) ~= -1 or base.signum(0.0) ~= 0 or base.signum(7.0) ~= 1 then e.enabled = false end
            if base.signum(-9) ~= -1 or base.signum(0) ~= 0 or base.signum(9) ~= 1 then e.enabled = false end
            if base.rand(5, 5) ~= 5 or base.rand(2.0, 2.0) ~= 2.0 or base.rand(9, 3) ~= 9 then e.enabled = false end
            bool all_in_range = true
            bool saw_low = false
            bool saw_high = false
            for int n = 0, 199 do
                int dice = base.rand(1, 6)
                float unit = base.rand(0.0, 1.0)
                if dice < 1 or dice > 6 or unit < 0.0 or unit > 1.0 then all_in_range = false end
                if dice == 1 then saw_low = true end
                if dice == 6 then saw_high = true end
            end
            if not all_in_range or not saw_low or not saw_high then e.enabled = false end
            -- the doubles keep the digits that a float loses
            double big = 10000000000.0
            double halfway = base.lerp(big, big + 1.0, 0.5)
            if halfway ~= 10000000000.5 then e.enabled = false end
            bool doubles_in_range = true
            for int n = 0, 199 do
                double roll = base.rand(big, big + 1.0)
                if roll < big or roll > big + 1.0 then doubles_in_range = false end
            end
            if not doubles_in_range or base.rand(big, big) ~= big then e.enabled = false end
            -- the signum of a double, the random numbers of the unsigned
            double tiny = -0.0000000000001
            if base.signum(tiny) ~= -1 or base.signum(0.0 * tiny) ~= 0 or base.signum(big) ~= 1 then e.enabled = false end
            unsigned edge_low = 4000000000u
            unsigned edge_high = 4000000010u
            bool unsigned_in_range = true
            bool saw_low_end = false
            bool saw_high_end = false
            for int n = 0, 499 do
                unsigned pick = base.rand(edge_low, edge_high)
                if pick < edge_low or pick > edge_high then unsigned_in_range = false end
                if pick == edge_low then saw_low_end = true end
                if pick == edge_high then saw_high_end = true end
            end
            if not unsigned_in_range or not saw_low_end or not saw_high_end then e.enabled = false end
            if base.rand(7u, 7u) ~= 7u or base.rand(9u, 3u) ~= 9u then e.enabled = false end
            -- FBox (a util type in Lua): a rectangle that has an orientation
            FBox fb_box = FBox(10.0, 20.0)
            vec2 fb_center = fb_box:GetCenter()
            if fb_box:GetWidth() ~= 10.0 or fb_box:GetHeight() ~= 20.0 or fb_center.x ~= 5.0 or fb_center.y ~= 10.0 then e.enabled = false end
            vec2 fb_top_left = fb_box:GetTopLeft()
            vec2 fb_top_right = fb_box:GetTopRight()
            vec2 fb_bot_left = fb_box:GetBotLeft()
            vec2 fb_bot_right = fb_box:GetBotRight()
            if fb_top_left.x ~= 0.0 or fb_top_right.x ~= 10.0 or fb_top_right.y ~= 0.0 or fb_bot_left.y ~= 20.0 or fb_bot_right.x ~= 10.0 or fb_bot_right.y ~= 20.0 then e.enabled = false end
            vec2 fb_size = fb_box:GetSize()
            if fb_size.x ~= 10.0 or fb_size.y ~= 20.0 or fb_box:GetRotation() ~= 0.0 then e.enabled = false end
            mat4 fb_shift = math.translate(mat4(), vec3(5.0, 6.0, 0.0))
            FBox fb_moved = fb_box
            fb_moved:Transform(fb_shift)
            vec2 fb_moved_corner = fb_moved:GetTopLeft()
            vec2 fb_original_corner = fb_box:GetTopLeft()
            -- a copy of its own: the fb_box that was copied did not move
            if fb_moved_corner.x ~= 5.0 or fb_moved_corner.y ~= 6.0 or fb_original_corner.x ~= 0.0 then e.enabled = false end
            FBox fb_made = FBox(fb_shift, 10.0, 20.0)
            vec2 fb_made_corner = fb_made:GetBotRight()
            if fb_made_corner.x ~= 15.0 or fb_made_corner.y ~= 26.0 then e.enabled = false end
            float fb_quarter = math.pi / 2.0
            FBox fb_turned = FBox(math.rotate(mat4(), fb_quarter, vec3(0.0, 0.0, 1.0)), 10.0, 20.0)
            if math.abs(fb_turned:GetRotation() - fb_quarter) > 0.001 or math.abs(fb_turned:GetWidth() - 10.0) > 0.001 then e.enabled = false end
            fb_moved:Reset()
            vec2 fb_reset_size = fb_moved:GetSize()
            if fb_reset_size.x ~= 1.0 or fb_reset_size.y ~= 1.0 then e.enabled = false end
            fb_moved:Reset(3.0, 4.0)
            vec2 fb_reset_size2 = fb_moved:GetSize()
            vec2 fb_reset_corner = fb_moved:GetTopLeft()
            if fb_reset_size2.x ~= 3.0 or fb_reset_size2.y ~= 4.0 or fb_reset_corner.x ~= 0.0 then e.enabled = false end
            -- the area, the bounding rect and the constructors that Lua doesn't have
            FBox fb_placed = FBox(2.0, 3.0, 10.0, 20.0)
            vec2 fb_placed_corner = fb_placed:GetTopLeft()
            vec2 fb_placed_far = fb_placed:GetBotRight()
            if fb_placed:GetArea() ~= 200.0 or fb_placed_corner.x ~= 2.0 or fb_placed_corner.y ~= 3.0 or fb_placed_far.x ~= 12.0 or fb_placed_far.y ~= 23.0 then e.enabled = false end
            FBox fb_placed_moved = FBox(fb_shift, 2.0, 3.0, 10.0, 20.0)
            vec2 fb_placed_moved_corner = fb_placed_moved:GetTopLeft()
            if fb_placed_moved_corner.x ~= 7.0 or fb_placed_moved_corner.y ~= 9.0 then e.enabled = false end
            FBox fb_from_rect = FBox(fb_shift, FRect(2.0, 3.0, 10.0, 20.0))
            vec2 fb_from_rect_corner = fb_from_rect:GetBotRight()
            if fb_from_rect_corner.x ~= 17.0 or fb_from_rect_corner.y ~= 29.0 then e.enabled = false end
            -- the bounding rect of a box that is turned a quarter is the same size with the sides swapped
            FBox fb_quarter_box = FBox(math.rotate(mat4(), fb_quarter, vec3(0.0, 0.0, 1.0)), 10.0, 20.0)
            FRect fb_bounds = fb_quarter_box:GetBoundingRect()
            if math.abs(fb_bounds:GetWidth() - 20.0) > 0.001 or math.abs(fb_bounds:GetHeight() - 10.0) > 0.001 then e.enabled = false end
            FRect fb_plain_bounds = fb_placed:GetBoundingRect()
            if fb_plain_bounds:GetX() ~= 2.0 or fb_plain_bounds:GetWidth() ~= 10.0 or fb_plain_bounds:GetHeight() ~= 20.0 then e.enabled = false end
            -- the default box is the unit box, FBox(matrix) is the unit box that the matrix moves
            FBox fb_unit = FBox()
            FBox fb_from_matrix = FBox(fb_shift)
            vec2 fb_unit_size = fb_unit:GetSize()
            vec2 fb_matrix_size = fb_from_matrix:GetSize()
            vec2 fb_matrix_corner = fb_from_matrix:GetTopLeft()
            if fb_unit_size.x ~= 1.0 or fb_unit_size.y ~= 1.0 or fb_matrix_size.x ~= 1.0 or fb_matrix_corner.x ~= 5.0 or fb_matrix_corner.y ~= 6.0 then e.enabled = false end
            base.info('base library works')
            trace.marker('marker')
            unsigned scope = trace.enter('scope')
            trace.leave(scope)
        end
    )");
    World world({MakeClass("base_library", "c4_base_library")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    // distance 5 + (1 + 4 - 1)
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 9.0f));
    // the rect was 10,20 100x50, moved to 1,2 and 30x40 and grown by 1,1 (the rect is 1,2 31x41)
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(1.0f + 31.0f / 2.0f, 31.0f));
    TEST_REQUIRE(entity->GetVar<int>("count") == 10 + 31 + 7);
    TEST_REQUIRE(entity->GetVar<bool>("enabled"));
    const auto tint = entity->GetVar<glm::vec4>("tint");
    TEST_REQUIRE(real::equals(tint.x, 2.0f));
    TEST_REQUIRE(real::equals(tint.y, 0.25f));
    TEST_REQUIRE(real::equals(tint.z, 1.0f));
    TEST_REQUIRE(real::equals(tint.w, 0.5f));
}

// The data library: JsonObject, and the Reader and the Writer that it is converted to.
void unit_test_c4_data_library()
{
    TEST_CASE(test::Type::Feature)

    const std::string file = "unit_test_c4_data_library.json";
    const std::string file2 = "unit_test_c4_data_library_2.json";
    const std::string bad = "unit_test_c4_data_library_bad.txt";
    std::remove(file.c_str());
    std::remove(file2.c_str());
    {
        // a file that exists and is not JSON
        std::ofstream stream(bad);
        stream << "this is not json";
    }

    WriteScript("c4_data_library", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            JsonObjectRef json = data.NewJsonObject()
            WriterRef w = json:AsWriter()
            w:Write('count', 3)
            w:Write('speed', 1.5)
            w:Write('flag', true)
            w:Write('name', 'sam')
            w:Write('pos', vec2(1.0, 2.0))
            w:Write('pos3', vec3(1.0, 2.0, 3.0))
            w:Write('rect', FRect(1.0, 2.0, 3.0, 4.0))
            w:Write('point', FPoint(5.0, 6.0))
            w:Write('size', FSize(7.0, 8.0))
            w:Write('color', Color4f(Color.Red))
            if not w:HasValue('count') or w:HasValue('nope') then e.enabled = false end
            JsonObjectRef chunk = w:NewWriteChunk()
            chunk:AsWriter():Write('inner', 7)
            w:AppendChunk('chunk', chunk:AsWriter())

            -- the text of the object goes into another object, that is read
            JsonObjectRef copy = data.NewJsonObject()
            if not copy:ParseString(json:ToString()) then e.enabled = false end
            ReaderRef r = copy:AsReader()
            bool ok1, int count = r:ReadInt('count')
            bool ok2, float speed = r:ReadFloat('speed')
            bool ok3, bool flag = r:ReadBool('flag')
            bool ok4, string name = r:ReadString('name')
            bool ok5, vec2 pos = r:ReadVec2('pos')
            bool ok6, vec3 pos3 = r:ReadVec3('pos3')
            bool ok7, FRect rect = r:ReadFRect('rect')
            bool ok8, FPoint point = r:ReadFPoint('point')
            bool ok9, FSize size = r:ReadFSize('size')
            bool ok10, Color4f color = r:ReadColor4f('color')
            if not (ok1 and ok2 and ok3 and ok4 and ok5 and ok6 and ok7 and ok8 and ok9 and ok10) then e.enabled = false end
            if not flag or name ~= 'sam' or pos3.z ~= 3.0 then e.enabled = false end
            if rect:GetHeight() ~= 4.0 or point:GetY() ~= 6.0 or size:GetWidth() ~= 7.0 or color:GetRed() ~= 1.0 then e.enabled = false end

            -- a value that is not there: the first value is false, and Read gives the default
            bool miss, int none = r:ReadInt('missing')
            bool dmiss, int dflt = r:Read('missing', 42)
            bool dhit, int present = r:Read('count', 42)
            bool smiss, string sdflt = r:Read('missing', 'nobody')
            if miss or dmiss or not dhit or dflt ~= 42 or present ~= 3 or sdflt ~= 'nobody' then e.enabled = false end
            if not r:HasValue('count') or r:HasValue('missing') or r:HasChunk('missing') or r:IsEmpty() then e.enabled = false end

            -- the chunk is a JsonObject that is converted to read it
            -- (AppendChunk makes an array of chunks, HasChunk is for a chunk that is one object)
            if r:GetNumChunks('chunk') ~= 1u or r:HasChunk('chunk') then e.enabled = false end
            JsonObjectRef inner = r:GetReadChunk('chunk', 0u)
            bool iok, int inside = inner:AsReader():ReadInt('inner')
            if not iok then e.enabled = false end
            if not data.NewJsonObject():AsReader():IsEmpty() then e.enabled = false end

            -- the file
            bool wrote, string werror = data.WriteFile(json:AsWriter(), 'unit_test_c4_data_library.json')
            if not wrote then e.enabled = false end
            JsonObjectRef from_file = data.NewJsonObject()
            if not from_file:ReadFile('unit_test_c4_data_library.json') then e.enabled = false end
            bool fok, int fcount = from_file:AsReader():ReadInt('count')
            if not fok or fcount ~= 3 then e.enabled = false end
            -- a new object from the text, nil when it is not JSON
            JsonObjectRef parsed = data.ParseJsonString(json:ToString())
            if parsed == nil then
                e.enabled = false
            else
                bool pk, int pc = parsed:ReadInt('count')
                if not pk or pc ~= 3 then e.enabled = false end
            end
            if data.ParseJsonString('{ not json') ~= nil then e.enabled = false end
            -- a new object from a file, nil when it cannot be read
            JsonObjectRef read_back = data.ReadJsonFile('unit_test_c4_data_library.json')
            if read_back == nil then
                e.enabled = false
            else
                bool rk, int rc = read_back:ReadInt('count')
                if not rk or rc ~= 3 then e.enabled = false end
            end
            if data.ReadJsonFile('no_such_file.json') ~= nil or data.ReadJsonFile('unit_test_c4_data_library_bad.txt') ~= nil then e.enabled = false end
            -- the object writes itself to a file too
            if not json:WriteFile('unit_test_c4_data_library_2.json') then e.enabled = false end
            JsonObjectRef second = data.NewJsonObject()
            if not second:ReadFile('unit_test_c4_data_library_2.json') then e.enabled = false end
            bool sok, int scount = second:ReadInt('count')
            if not sok or scount ~= 3 then e.enabled = false end
            if json:WriteFile('no_such_directory/a.json') then e.enabled = false end
            -- the mistakes of the content are not errors of the script
            if from_file:ReadFile('no_such_file.json') or from_file:ParseString('{ not json') then e.enabled = false end

            -- the whole API of the reader and of the writer is on the JsonObject too
            json:Write('direct', 5)
            JsonObjectRef part = json:NewWriteChunk()
            part:Write('x', 1.5)
            part:Write('name', 'part')
            json:AppendChunk('parts', part)
            bool dok, int direct = json:ReadInt('direct')
            bool pok, float px = json:GetReadChunk('parts', 0u):ReadFloat('x')
            bool dmiss2, int dv = json:Read('missing', 9)
            bool dhit2, string pname = part:ReadString('name')
            if not json:HasValue('direct') or json:HasValue('missing') or not dok or direct ~= 5 then e.enabled = false end
            if not pok or px ~= 1.5 or dmiss2 or dv ~= 9 or not dhit2 or pname ~= 'part' or json:GetNumChunks('parts') ~= 1u then e.enabled = false end
            if json:HasChunk('parts') or json:IsEmpty() then e.enabled = false end
            bool wrote2, string werror2 = data.WriteFile(json, 'unit_test_c4_data_library.json')
            if not wrote2 then e.enabled = false end
            -- a JsonObject is the chunk that is appended as it is, a writer works too
            json:AppendChunk('parts', part:AsWriter())
            if json:GetNumChunks('parts') ~= 2u then e.enabled = false end

            e.count = count * 100 + inside
            e.label = name
            e.speed = speed
            e.velocity = pos
        end
    )");
    World world({MakeClass("data_library", "c4_data_library")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    TEST_REQUIRE(entity->GetVar<bool>("enabled"));
    TEST_REQUIRE(entity->GetVar<int>("count") == 307);
    TEST_REQUIRE(entity->GetVar<std::string>("label") == "sam");
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 1.5f));
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(1.0f, 2.0f));
    std::remove(file.c_str());
    std::remove(file2.c_str());
    std::remove(bad.c_str());
}

// The graphics types: the material class is content that a script can read.
void unit_test_c4_gfx()
{
    TEST_CASE(test::Type::Feature)

    script::Registry registry;
    engine::BindC4Gfx(registry);

    script::CompileOptions options;
    options.registry = &registry;
    script::Program program;
    script::Error error;
    const std::string source = R"(
        function Describe(MaterialClassRef klass) : string
            return klass:GetName() .. ':' .. klass:GetId()
        end
        function Keep(MaterialClassRef klass) : bool
            return klass ~= nil
        end
    )";
    const bool compiled = script::Compile(source, options, &program, &error);
    if (!compiled)
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
    TEST_REQUIRE(compiled);

    script::VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();

    gfx::MaterialClass klass(gfx::MaterialClass::Type::Color, "id123");
    klass.SetName("red");
    // (the script gets the class as a reference that the host owns, it is const for the script)
    const auto arg = script::MakeRefSlot(&klass, nullptr);
    uint32_t index = 0;
    TEST_REQUIRE(program.FindFunction("Describe", &index));
    script::Slot result {};
    std::string call_error;
    TEST_REQUIRE(vm.Call(index, &arg, 1, &result, &call_error));
    TEST_REQUIRE(std::string(result.s.data, result.s.size) == "red:id123");

    // nothing in the class can be changed and the scripts have no SetName
    script::Program other;
    TEST_REQUIRE(!script::Compile("function f(MaterialClassRef k) k:SetName('x') end", options, &other, &error));
}

// The window system's keys: the enums, the functions and the set of keys.
void unit_test_c4_wdk()
{
    TEST_CASE(test::Type::Feature)

    WriteScript("c4_wdk", R"(
        -- (not called by the test, the state of the keyboard needs a window system. It has to compile)
        function Polling() : bool
            return wdk.TestKeyDown(KeySymbol.Space)
        end
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            e.label = wdk.KeyStr(KeySymbol.KeyA) .. ',' .. wdk.BtnStr(MouseButton.Left) .. ',' .. wdk.ModStr(KeyModifier.Control) .. ',' .. tostring(KeySymbol.Space)

            -- the modifiers of an event are bits, one bit for each modifier
            unsigned bits = (1u << unsigned(KeyModifier.Control)) | (1u << unsigned(KeyModifier.Alt))
            if not wdk.TestMod(bits, KeyModifier.Control) or not wdk.TestMod(bits, KeyModifier.Alt) or wdk.TestMod(bits, KeyModifier.Shift) then e.enabled = false end
            if wdk.ModBitStr(bits) ~= 'Ctrl+Alt' or wdk.ModBitStr(0u) ~= '' then e.enabled = false end

            KeyBitSet keys = KeyBitSet()
            keys:Set(KeySymbol.KeyA, true)
            KeyBitSet other = KeyBitSet()
            other:Set(KeySymbol.KeyB, true)
            if keys:Test(KeySymbol.KeyB) or other:Test(KeySymbol.KeyA) or not keys:AnyBit() then e.enabled = false end

            KeyBitSet both = keys | other
            if not both:Test(KeySymbol.KeyA) or not both:Test(KeySymbol.KeyB) or both:Test(KeySymbol.KeyC) then e.enabled = false end
            -- and, with a set and with a key
            KeyBitSet common = both & keys
            if not common:Test(KeySymbol.KeyA) or common:Test(KeySymbol.KeyB) then e.enabled = false end
            KeyBitSet only_b = both & KeySymbol.KeyB
            if only_b:Test(KeySymbol.KeyA) or not only_b:Test(KeySymbol.KeyB) then e.enabled = false end
            KeyBitSet with_c = keys | KeySymbol.KeyC
            if not with_c:Test(KeySymbol.KeyA) or not with_c:Test(KeySymbol.KeyC) or with_c:Test(KeySymbol.KeyB) then e.enabled = false end

            -- a value: the copy is a set of its own
            KeyBitSet copy = keys
            copy:Set(KeySymbol.KeyZ, true)
            if keys:Test(KeySymbol.KeyZ) or not copy:Test(KeySymbol.KeyZ) then e.enabled = false end
            copy:Clear()
            if copy:AnyBit() or not keys:AnyBit() then e.enabled = false end
            KeyBitSet empty = KeyBitSet()
            if empty:AnyBit() then e.enabled = false end
            e.count = 7
        end
    )");
    World world({MakeClass("wdk", "c4_wdk")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    TEST_REQUIRE(entity->GetVar<bool>("enabled"));
    TEST_REQUIRE(entity->GetVar<int>("count") == 7);
    TEST_REQUIRE(entity->GetVar<std::string>("label") == "KeyA,Left,Control,Space");

    // the key is the enum, a number is not a key, and a modifier is not a key
    script::Registry registry;
    engine::BindC4Wdk(registry);
    script::CompileOptions options;
    options.registry = &registry;
    script::Program program;
    script::Error error;
    TEST_REQUIRE(!script::Compile("function f() : string return wdk.KeyStr(3) end", options, &program, &error));
    TEST_REQUIRE(!script::Compile("function f() : string return wdk.KeyStr(KeyModifier.Alt) end", options, &program, &error));
    TEST_REQUIRE(!script::Compile("function f() : bool return wdk.TestMod(KeyModifier.Alt, 1u) end", options, &program, &error));
}


// The UI: the widgets are a class hierarchy of references (Widget is the root), the window and the widgets
// are only valid in the function that gets them, and the action and the style property are values.
uik::WidgetAction MakeTestAction(int kind)
{
    uik::WidgetAction action;
    action.name = "button";
    action.id   = "id1";
    if (kind == 0)
    {
        action.type  = uik::WidgetActionType::ButtonPress;
        action.value = true;
    }
    else if (kind == 1)
    {
        action.type  = uik::WidgetActionType::ValueChange;
        action.value = 2.5f;
    }
    else if (kind == 2)
    {
        action.type  = uik::WidgetActionType::SingleItemSelect;
        action.value = uik::ListItem {"second", 1};
    }
    else if (kind == 3)
    {
        action.type  = uik::WidgetActionType::ValueChange;
        action.value = std::string("text");
    }
    else
    {
        action.type  = uik::WidgetActionType::ValueChange;
        action.value = 7;
    }
    return action;
}

void unit_test_c4_uik()
{
    TEST_CASE(test::Type::Feature)

    script::Registry registry;
    engine::BindC4Base(registry);
    engine::BindC4Uik(registry);
    registry.BindMethod<&MakeTestAction>("MakeTestAction");

    const std::string source = R"(
        function TextOfLabel(WindowRef w) : string
            WidgetRef widget = w:FindWidgetByName('label')
            LabelRef label = widget as Label
            if label == nil then return 'not a label' end
            label:SetText('hello')
            return label:GetText()
        end
        function WrongCast(WindowRef w) : bool
            WidgetRef widget = w:FindWidgetByName('label')
            PushButtonRef button = widget as PushButton
            return button == nil
        end
        function Missing(WindowRef w) : bool
            return w:FindWidgetByName('nothing') == nil and w:FindWidgetById('nothing') == nil
        end
        -- the methods of Widget work for the derived references
        function Common(WindowRef w) : string
            WidgetRef widget = w:FindWidget('button')
            PushButtonRef button = widget as PushButton
            button:SetName('renamed')
            button:SetSize(30.0, 20.0)
            button:SetPosition(FPoint(1.0, 2.0))
            button:Translate(1.0, 1.0)
            button:Grow(2.0, 2.0)
            button:Enable(false)
            button:SetText('ok')
            FSize size = button:GetSize()
            FPoint pos = button:GetPosition()
            return button:GetName() .. ',' .. tostring(button:IsEnabled()) .. ',' .. button:GetText() .. ',' ..
                   tostring(size:GetWidth()) .. ',' .. tostring(size:GetHeight()) .. ',' .. tostring(pos:GetX()) .. ',' .. tostring(pos:GetY())
        end
        function SameWidget(WindowRef w) : bool
            WidgetRef widget = w:FindWidget('button')
            PushButtonRef button = widget as PushButton
            return button:GetId() == widget:GetId()
        end
        function TypeOf(WindowRef w, string name) : WidgetType
            WidgetRef widget = w:FindWidgetByName(name)
            return widget:GetType()
        end
        function Flags(WindowRef w) : bool
            WidgetRef widget = w:FindWidgetByName('button')
            widget:SetFlag(WidgetFlags.VisibleInGame, false)
            if widget:IsVisible() or widget:TestFlag(WidgetFlags.VisibleInGame) then return false end
            widget:SetVisible(true)
            return widget:IsVisible() and widget:TestFlag(WidgetFlags.Enabled)
        end
        function Style(WindowRef w) : string
            WidgetRef widget = w:FindWidgetByName('button')
            bool had, StyleProperty none = widget:GetStyleProperty('size')
            if had or widget:HasStyleProperty('size') then return 'has' end
            widget:SetStyleProperty('size', 12)
            widget:SetStyleProperty('scale', 1.5)
            widget:SetStyleProperty('visible', true)
            widget:SetStyleProperty('font', 'arial')
            widget:SetStyleProperty('color', Color4f(1.0, 0.0, 0.0, 1.0))
            bool has_size, StyleProperty size = widget:GetStyleProperty('size')
            bool has_scale, StyleProperty scale = widget:GetStyleProperty('scale')
            bool has_visible, StyleProperty visible = widget:GetStyleProperty('visible')
            bool has_font, StyleProperty font = widget:GetStyleProperty('font')
            bool has_color, StyleProperty color = widget:GetStyleProperty('color')
            if not (has_size and has_scale and has_visible and has_font and has_color) then return 'missing' end
            if not size:IsInt() or size:IsFloat() or not scale:IsFloat() or not visible:IsBool() or not font:IsString() or not color:IsColor() then
                return 'types'
            end
            Color4f c = color:GetColor()
            widget:DeleteStyleProperty('visible')
            bool still_visible, StyleProperty gone = widget:GetStyleProperty('visible')
            bool still_size, StyleProperty kept = widget:GetStyleProperty('size')
            if still_visible or not still_size or widget:HasStyleProperty('visible') or not widget:HasStyleProperty('size') then return 'delete' end
            widget:SetStyleMaterial('border', 'mat1')
            bool has_border, string m = widget:GetStyleMaterial('border')
            bool has_other, string other = widget:GetStyleMaterial('other')
            if not has_border or has_other or other ~= '' then return 'material' end
            if not widget:HasStyleMaterial('border') or widget:HasStyleMaterial('other') then return 'material has' end
            widget:DeleteStyleMaterial('border')
            bool border_left, string left = widget:GetStyleMaterial('border')
            if border_left or widget:HasStyleMaterial('border') then return 'material delete' end
            widget:SetColor('text-color', Color4f(0.0, 1.0, 0.0, 1.0))
            widget:SetMaterial('background', 'mat2')
            widget:SetGradient('gradient', c, c, c, c)
            return tostring(size:GetInt()) .. ',' .. tostring(scale:GetFloat()) .. ',' .. font:GetString() .. ',' .. m .. ',' .. tostring(c:GetRed())
        end
        function WrongStyleType(WindowRef w) : int
            WidgetRef widget = w:FindWidgetByName('button')
            widget:SetStyleProperty('font', 'arial')
            bool found, StyleProperty font = widget:GetStyleProperty('font')
            return font:GetInt()
        end
        -- a style that the widget doesn't have is content: the pair says so, the call is not an error
        function NoStyle(WindowRef w) : string
            WidgetRef widget = w:FindWidgetByName('button')
            bool found, StyleProperty value = widget:GetStyleProperty('nothing')
            bool found_material, string material = widget:GetStyleMaterial('nothing')
            return tostring(found) .. ',' .. tostring(found_material) .. ',' .. tostring(value:IsInt()) .. ',' .. tostring(widget:HasStyleProperty('nothing'))
        end
        function CheckBoxes(WindowRef w) : string
            CheckBoxRef box = w:FindWidgetByName('check') as CheckBox
            box:SetText('agree')
            box:SetChecked(true)
            GroupBoxRef group = w:FindWidgetByName('group') as GroupBox
            group:SetText('options')
            ToggleBoxRef toggle = w:FindWidgetByName('toggle') as ToggleBox
            toggle:SetChecked(true)
            return box:GetText() .. ',' .. tostring(box:IsChecked()) .. ',' .. group:GetText() .. ',' .. tostring(toggle:IsChecked())
        end
        function Radio(WindowRef w) : string
            RadioButtonRef radio = w:FindWidgetByName('radio') as RadioButton
            radio:SetText('choice')
            radio:Select()
            return radio:GetText() .. ',' .. tostring(radio:IsSelected())
        end
        function Numbers(WindowRef w) : string
            ProgressBarRef bar = w:FindWidgetByName('progress') as ProgressBar
            bar:SetText('loading')
            string out = tostring(bar:HasValue()) .. ',' .. tostring(bar:GetValue(0.25))
            bar:SetValue(0.5)
            out = out .. ',' .. tostring(bar:HasValue()) .. ',' .. tostring(bar:GetValue(0.25)) .. ',' .. bar:GetText()
            bar:ClearValue()
            out = out .. ',' .. tostring(bar:HasValue())
            SpinBoxRef spin = w:FindWidgetByName('spin') as SpinBox
            spin:SetMin(1.0)
            spin:SetMax(10.0)
            spin:SetValue(4.0)
            out = out .. ',' .. tostring(spin:GetMin()) .. ',' .. tostring(spin:GetMax()) .. ',' .. tostring(spin:GetValue())
            out = out .. ',' .. tostring(spin:GetSingleStep()) .. ',' .. tostring(spin:GetPrecision())
            SliderRef slider = w:FindWidgetByName('slider') as Slider
            slider:SetValue(0.75)
            return out .. ',' .. tostring(slider:GetValue())
        end
        function Shape(WindowRef w) : string
            ShapeWidgetRef shape = w:FindWidgetByName('shape') as ShapeWidget
            shape:SetMaterialId('m')
            shape:SetDrawableId('d')
            shape:SetContentRotation(1.0)
            shape:RotateContent(0.5)
            shape:SetContentRotationCenter(0.5, 0.25)
            shape:SetContentRotationCenter(FPoint(0.1, 0.2))
            shape:SetContentRotationCenter(vec2(0.3, 0.4))
            return shape:GetMaterialId() .. ',' .. shape:GetDrawableId() .. ',' .. tostring(shape:GetContentRotation())
        end
        function Windows(WindowRef w) : string
            string out = w:GetId() .. ',' .. w:GetName() .. ',' .. tostring(w:GetNumWidgets())
            WidgetRef first = w:GetWidget(0)
            -- the first widget is the root, it has no parent
            if w:FindWidgetParent(first) ~= nil then return 'root has a parent' end
            WidgetRef label = w:FindWidgetByName('label')
            WidgetRef parent = w:FindWidgetParent(label)
            if parent == nil then return 'no parent' end
            return out .. ',' .. parent:GetName()
        end
        function BadIndex(WindowRef w) : string
            return w:GetWidget(99):GetName()
        end
        function NilWidget(WindowRef w) : string
            return w:FindWidgetByName('nothing'):GetName()
        end
        function Action(int kind) : string
            WidgetAction action = MakeTestAction(kind)
            string out = action.name .. ',' .. action.id .. ',' .. tostring(action.type)
            WidgetActionValue value = action.value
            if value:IsBool() then return out .. ',bool ' .. tostring(value:GetBool()) end
            if value:IsFloat() then return out .. ',float ' .. tostring(value:GetFloat()) end
            if value:IsString() then return out .. ',string ' .. value:GetString() end
            if value:IsInt() then return out .. ',int ' .. tostring(value:GetInt()) end
            if value:IsListItem() then
                ListItem item = value:GetListItem()
                return out .. ',item ' .. item.text .. ' ' .. tostring(item.index)
            end
            return out .. ',?'
        end
        function WrongValue(int kind) : int
            return MakeTestAction(kind).value:GetInt()
        end
        function ActionIs(int kind) : bool
            WidgetAction action = MakeTestAction(kind)
            return action.type == WidgetActionType.ValueChange
        end
    )";
    script::CompileOptions options;
    options.registry = &registry;
    script::Program program;
    script::Error error;
    const bool compiled = script::Compile(source, options, &program, &error);
    if (!compiled)
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
    TEST_REQUIRE(compiled);

    script::VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();

    // a window with a widget of every type below the form
    uik::Window window;
    window.SetName("main");
    auto* form = window.AddWidget(uik::Form());
    form->SetName("form");
    window.LinkChild(nullptr, form);
    const auto add = [&](auto widget, const char* name) {
        auto* ptr = window.AddWidget(widget);
        ptr->SetName(name);
        window.LinkChild(form, ptr);
        return ptr;
    };
    add(uik::Label(), "label");
    add(uik::PushButton(), "button");
    add(uik::CheckBox(), "check");
    add(uik::ToggleBox(), "toggle");
    add(uik::GroupBox(), "group");
    add(uik::RadioButton(), "radio");
    add(uik::ProgressBar(), "progress");
    add(uik::SpinBox(), "spin");
    add(uik::Slider(), "slider");
    add(uik::ShapeWidget(), "shape");
    add(uik::ScrollArea(), "scroll");

    const auto call = [&](const char* name, std::initializer_list<script::Slot> args, std::string* error_text = nullptr) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        script::Slot result {};
        std::string call_error;
        const bool ok = vm.Call(index, args.begin(), args.size(), &result, &call_error);
        if (error_text)
            *error_text = call_error;
        else if (!ok)
            std::fprintf(stderr, "script error in %s: %s\n", name, call_error.c_str());
        return std::make_pair(ok, result);
    };
    const auto text = [](const script::Slot& slot) { return std::string(slot.s.data, slot.s.size); };
    const auto win = script::MakeRefSlot(&window, nullptr);
    const auto str = [&](const char* value) {
        // (the strings that the test gives are kept by the test)
        static std::vector<std::string> keep;
        keep.push_back(value);
        script::Slot slot {};
        slot.s.data = keep.back().c_str();
        slot.s.size = static_cast<uint32_t>(keep.back().size());
        return slot;
    };

    // the casts
    TEST_REQUIRE(text(call("TextOfLabel", {win}).second) == "hello");
    TEST_REQUIRE(call("WrongCast", {win}).second.i);
    TEST_REQUIRE(call("Missing", {win}).second.i);
    const auto expect = [&](const char* name, const char* expected) {
        const auto got = text(call(name, {win}).second);
        if (got != expected)
            std::fprintf(stderr, "%s gave '%s', expected '%s'\n", name, got.c_str(), expected);
        return got == expected;
    };
    TEST_REQUIRE(expect("Common", "renamed,false,ok,32.0,22.0,2.0,3.0"));
    // (the C++ object has what the script gave it)
    auto* button = dynamic_cast<uik::PushButton*>(window.FindWidgetByName("renamed"));
    TEST_REQUIRE(button && button->GetText() == "ok" && !button->IsEnabled());
    button->SetName("button");
    button->SetEnabled(true);
    TEST_REQUIRE(call("SameWidget", {win}).second.i);
    TEST_REQUIRE(call("Flags", {win}).second.i);
    const auto type_of = [&](const char* name) { return call("TypeOf", {win, str(name)}).second.i; };
    TEST_REQUIRE(type_of("form") == static_cast<int>(uik::Widget::Type::Form));
    TEST_REQUIRE(type_of("slider") == static_cast<int>(uik::Widget::Type::Slider));
    TEST_REQUIRE(type_of("shape") == static_cast<int>(uik::Widget::Type::ShapeWidget));
    TEST_REQUIRE(type_of("scroll") == static_cast<int>(uik::Widget::Type::ScrollArea));

    // the values of the widgets are the ones of the C++ objects
    auto* label = dynamic_cast<uik::Label*>(window.FindWidgetByName("label"));
    TEST_REQUIRE(label && label->GetText() == "hello");
    // style
    TEST_REQUIRE(expect("Style", "12,1.5,arial,mat1,1.0"));
    TEST_REQUIRE(button->GetStyleProperty("size") != nullptr);
    TEST_REQUIRE(button->GetStyleProperty("visible") == nullptr);

    TEST_REQUIRE(expect("CheckBoxes", "agree,true,options,true"));
    TEST_REQUIRE(expect("Radio", "choice,false"));
    TEST_REQUIRE(expect("Numbers", "false,0.25,true,0.5,loading,false,1.0,10.0,4.0,1.0,0,0.75"));
    TEST_REQUIRE(expect("Shape", "m,d,1.5"));
    TEST_REQUIRE(expect("Windows", (window.GetId() + ",main,12,form").c_str()));

    // a script error stops the call: a type that the value doesn't have, a style that isn't there ...
    std::string message;
    TEST_REQUIRE(!call("WrongStyleType", {win}, &message).first);
    TEST_REQUIRE(message.find("the value is a string, not an int") != std::string::npos);
    TEST_REQUIRE(expect("NoStyle", "false,false,true,false"));
    TEST_REQUIRE(!call("BadIndex", {win}, &message).first);
    TEST_REQUIRE(message.find("the widget index 99 is out of range, the window has 12 widgets") != std::string::npos);
    TEST_REQUIRE(!call("NilWidget", {win}, &message).first);

    // the actions
    const auto action = [&](int kind) { return text(call("Action", {script::MakeSlot(kind)}).second); };
    TEST_REQUIRE(action(0) == "button,id1,ButtonPress,bool true");
    TEST_REQUIRE(action(1) == "button,id1,ValueChange,float 2.5");
    TEST_REQUIRE(action(2) == "button,id1,SingleItemSelect,item second 1");
    TEST_REQUIRE(action(3) == "button,id1,ValueChange,string text");
    TEST_REQUIRE(action(4) == "button,id1,ValueChange,int 7");
    TEST_REQUIRE(call("ActionIs", {script::MakeSlot(1)}).second.i);
    TEST_REQUIRE(!call("ActionIs", {script::MakeSlot(0)}).second.i);
    TEST_REQUIRE(call("WrongValue", {script::MakeSlot(4)}).second.i == 7);
    TEST_REQUIRE(!call("WrongValue", {script::MakeSlot(1)}, &message).first);
    TEST_REQUIRE(message.find("the value is a float, not an int") != std::string::npos);

    // the window and the widgets cannot be kept: they are the UI's and go away when it likes
    script::Program other;
    TEST_REQUIRE(!script::Compile("WindowRef saved\nfunction f() end", options, &other, &error));
    TEST_REQUIRE(!script::Compile("WidgetRef saved\nfunction f() end", options, &other, &error));
    TEST_REQUIRE(!script::Compile("LabelRef saved\nfunction f() end", options, &other, &error));
    // a widget is not another type without the cast
    TEST_REQUIRE(!script::Compile("function f(WidgetRef w) w:SetText('x') end", options, &other, &error));
    TEST_REQUIRE(!script::Compile("function f(WidgetRef w) LabelRef l = w end", options, &other, &error));
    TEST_REQUIRE(script::Compile("function f(LabelRef l) WidgetRef w = l end", options, &other, &error));
    // the types of the style and the number of the flags are checked
    TEST_REQUIRE(!script::Compile("function f(WidgetRef w) w:TestFlag(1) end", options, &other, &error));
    TEST_REQUIRE(!script::Compile("function f(WidgetRef w) WidgetType t = WidgetType.Nothing end", options, &other, &error));
}

// The util library: the freestanding functions and the RandomEngine.
void unit_test_c4_util()
{
    TEST_CASE(test::Type::Feature)

    const std::string exists = "unit_test_c4_util_exists.txt";
    {
        std::ofstream stream(exists);
        stream << "x";
    }

    WriteScript("c4_util", R"(
        function Near(float a, float b) : bool
            return math.abs(a - b) < 0.001
        end
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            -- the matrix: translated, rotated and scaled
            mat4 m = math.translate(mat4(), vec3(3.0, 4.0, 0.0))
            m = math.rotate(m, 0.5, vec3(0.0, 0.0, 1.0))
            m = math.scale(m, vec3(2.0, 3.0, 1.0))
            vec2 pos = util.GetTranslationFromMatrix(m)
            vec2 scale = util.GetScaleFromMatrix(m)
            if not Near(pos.x, 3.0) or not Near(pos.y, 4.0) or not Near(scale.x, 2.0) or not Near(scale.y, 3.0) then e.enabled = false end
            if not Near(util.GetRotationFromMatrix(m), 0.5) then e.enabled = false end

            -- the vectors
            float quarter = math.pi / 2.0
            vec2 turned = util.RotateVectorAroundZ(vec2(1.0, 0.0), quarter)
            if not Near(turned.x, 0.0) or not Near(turned.y, 1.0) then e.enabled = false end
            if not Near(util.FindVectorRotationAroundZ(vec2(0.0, 1.0)), quarter) then e.enabled = false end
            vec2 as_vector = util.ToVec2(FPoint(1.0, 2.0))
            FPoint as_point = util.ToPoint(vec2(3.0, 4.0))
            if as_vector.x ~= 1.0 or as_vector.y ~= 2.0 or as_point:GetX() ~= 3.0 or as_point:GetY() ~= 4.0 then e.enabled = false end
            vec2 impulse = util.FindImpulse(vec2(1.0, 0.0), vec2(3.0, 0.0), 2.0)
            vec2 scaled = util.ScaleVector(vec2(3.0, 4.0), 10.0)
            if not Near(impulse.x, 4.0) or not Near(impulse.y, 0.0) or not Near(scaled.x, 6.0) or not Near(scaled.y, 8.0) then e.enabled = false end

            -- the functions of base/math.h
            if not Near(util.Distance(vec2(0.0, 0.0), vec2(3.0, 4.0)), 5.0) or not Near(util.SquareDistance(vec2(0.0, 0.0), vec2(3.0, 4.0)), 25.0) then e.enabled = false end
            vec2 ccw = util.ComputePerpendicularVector(vec2(1.0, 2.0))
            vec2 cw = util.ComputePerpendicularVectorCW(vec2(1.0, 2.0))
            if ccw.x ~= -2.0 or ccw.y ~= 1.0 or cw.x ~= 2.0 or cw.y ~= -1.0 then e.enabled = false end
            vec3 n3 = util.ComputeNormal(vec3(0.0, 0.0, 0.0), vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0))
            vec3 n3f = util.ComputeNormalFast(vec3(0.0, 0.0, 0.0), vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0))
            vec2 n2 = util.ComputeNormal(vec2(0.0, 0.0), vec2(1.0, 0.0))
            vec2 n2f = util.ComputeNormalFast(vec2(0.0, 0.0), vec2(1.0, 0.0))
            if not Near(n3.x, 0.0) or not Near(n3.y, 0.0) or not Near(n3.z, -1.0) then e.enabled = false end
            if math.abs(n3f.z + 1.0) > 0.01 or not Near(n2.x, 0.0) or not Near(n2.y, -1.0) or not Near(n2f.y, -1.0) then e.enabled = false end
            -- a matrix that moves by (1, 1, 1) and scales x by 2: a position is moved, a direction is not, a normal
            -- keeps its angle to the surface
            mat4 stretch = math.scale(math.translate(mat4(), vec3(1.0, 1.0, 1.0)), vec3(2.0, 1.0, 1.0))
            vec3 moved3 = util.TransformPosition(stretch, vec3(1.0, 2.0, 3.0))
            vec4 moved4 = util.TransformPosition(stretch, vec4(1.0, 2.0, 3.0, 1.0))
            vec4 moved2 = util.TransformPosition(stretch, vec2(1.0, 2.0))
            if not Near(moved3.x, 3.0) or not Near(moved3.y, 3.0) or not Near(moved3.z, 4.0) then e.enabled = false end
            if not Near(moved4.x, 3.0) or not Near(moved4.w, 1.0) or not Near(moved2.y, 3.0) or not Near(moved2.z, 1.0) or not Near(moved2.w, 1.0) then e.enabled = false end
            vec3 dir3 = util.TransformDirection(stretch, vec3(1.0, 1.0, 0.0))
            vec2 dir2 = util.TransformDirection(stretch, vec2(1.0, 1.0))
            vec4 dir4 = util.TransformDirection(stretch, vec4(1.0, 1.0, 0.0, 0.0))
            if not Near(dir3.x, 0.8944) or not Near(dir3.y, 0.4472) or not Near(dir2.x, 0.8944) or not Near(dir4.y, 0.4472) or dir4.w ~= 0.0 then e.enabled = false end
            vec3 norm3 = util.TransformNormal(stretch, vec3(1.0, 1.0, 0.0))
            vec2 norm2 = util.TransformNormal(stretch, vec2(1.0, 1.0))
            vec4 norm4 = util.TransformNormal(stretch, vec4(1.0, 1.0, 0.0, 0.0))
            if not Near(norm3.x, 0.4472) or not Near(norm3.y, 0.8944) or not Near(norm2.y, 0.8944) or not Near(norm4.x, 0.4472) or norm4.w ~= 0.0 then e.enabled = false end

            -- the distance between (0, 0) and (3, 4) is 5, with the vectors and with the points
            vec2 a = vec2(0.0, 0.0)
            vec2 b = vec2(3.0, 4.0)
            if util.DistanceIsLess(a, b, 5.0) or not util.DistanceIsLess(a, b, 5.1) then e.enabled = false end
            if not util.DistanceIsLessOrEqual(a, b, 5.0) or util.DistanceIsLessOrEqual(a, b, 4.9) then e.enabled = false end
            if util.DistanceIsMore(a, b, 5.0) or not util.DistanceIsMore(a, b, 4.9) then e.enabled = false end
            if not util.DistanceIsMoreOrEqual(a, b, 5.0) or util.DistanceIsMoreOrEqual(a, b, 5.1) then e.enabled = false end
            FPoint pa = FPoint(0.0, 0.0)
            FPoint pb = FPoint(3.0, 4.0)
            if util.DistanceIsLess(pa, pb, 5.0) or not util.DistanceIsLess(pa, pb, 5.1) then e.enabled = false end
            if not util.DistanceIsLessOrEqual(pa, pb, 5.0) or util.DistanceIsLessOrEqual(pa, pb, 4.9) then e.enabled = false end
            if util.DistanceIsMore(pa, pb, 5.0) or not util.DistanceIsMore(pa, pb, 4.9) then e.enabled = false end
            if not util.DistanceIsMoreOrEqual(pa, pb, 5.0) or util.DistanceIsMoreOrEqual(pa, pb, 5.1) then e.enabled = false end

            -- the global random numbers: the same seed gives the same numbers
            util.RandomSeed(42)
            int first = util.Random(1, 1000000)
            float first_real = util.Random(0.0, 1.0)
            int first_any = util.Random()
            util.RandomSeed(42)
            if util.Random(1, 1000000) ~= first or util.Random(0.0, 1.0) ~= first_real or util.Random() ~= first_any then e.enabled = false end
            if util.Random(5, 5) ~= 5 or util.Random(2.0, 2.0) ~= 2.0 or util.Random(9, 3) ~= 9 then e.enabled = false end
            bool in_range = true
            for int n = 0, 199 do
                int dice = util.Random(1, 6)
                float unit = util.Random(0.0, 1.0)
                if dice < 1 or dice > 6 or unit < 0.0 or unit > 1.0 then in_range = false end
            end
            if not in_range then e.enabled = false end

            -- an engine of its own: a value with a state, a copy continues from the same place
            RandomEngine one = RandomEngine()
            RandomEngine two = RandomEngine()
            one:Seed(7)
            two:Seed(7)
            int from_one = one:Random(1, 1000000)
            float from_one_real = one:Random(0.0, 1.0)
            int from_one_any = one:Random()
            if two:Random(1, 1000000) ~= from_one or two:Random(0.0, 1.0) ~= from_one_real or two:Random() ~= from_one_any then e.enabled = false end
            RandomEngine copy = one
            if copy:Random(1, 1000000) ~= one:Random(1, 1000000) then e.enabled = false end

            -- the doubles, with digits that a float does not have
            double big = 10000000000.0
            util.RandomSeed(5)
            double d_first = util.Random(big, big + 1.0)
            util.RandomSeed(5)
            if util.Random(big, big + 1.0) ~= d_first or d_first < big or d_first > big + 1.0 then e.enabled = false end
            if util.Random(big, big) ~= big or util.Random(big + 1.0, big) ~= big + 1.0 then e.enabled = false end
            bool d_in_range = true
            bool d_fraction = false
            RandomEngine d_engine = RandomEngine()
            d_engine:Seed(11)
            RandomEngine d_twin = RandomEngine()
            d_twin:Seed(11)
            for int n = 0, 199 do
                double roll = d_engine:Random(big, big + 1.0)
                if roll < big or roll > big + 1.0 then d_in_range = false end
                if roll ~= d_twin:Random(big, big + 1.0) then d_in_range = false end
                if roll > big + 0.0000001 and roll < big + 0.9999999 then d_fraction = true end
            end
            if not d_in_range or not d_fraction then e.enabled = false end

            -- the unsigned numbers, in a range that an int does not have
            unsigned u_low = 4000000000u
            unsigned u_high = 4000000010u
            util.RandomSeed(6)
            unsigned u_first = util.Random(u_low, u_high)
            util.RandomSeed(6)
            if util.Random(u_low, u_high) ~= u_first then e.enabled = false end
            if util.Random(7u, 7u) ~= 7u or util.Random(9u, 3u) ~= 9u then e.enabled = false end
            RandomEngine u_engine = RandomEngine()
            RandomEngine u_twin = RandomEngine()
            u_engine:Seed(13)
            u_twin:Seed(13)
            bool u_in_range = true
            bool u_saw_low = false
            bool u_saw_high = false
            for int n = 0, 499 do
                unsigned pick = u_engine:Random(u_low, u_high)
                if pick ~= u_twin:Random(u_low, u_high) or pick < u_low or pick > u_high then u_in_range = false end
                if pick == u_low then u_saw_low = true end
                if pick == u_high then u_saw_high = true end
            end
            if not u_in_range or not u_saw_low or not u_saw_high then e.enabled = false end
            if u_engine:Random(5u, 5u) ~= 5u then e.enabled = false end

            -- the time: the epoch is not specified, only the difference of two times means something. The milliseconds
            -- are an unsigned that starts from zero again every 49.7 days
            double seconds = util.GetSeconds()
            unsigned milliseconds = util.GetMilliseconds()
            -- the same clock: the difference, modulo 2^32, is the time that has gone between the two calls
            -- (the milliseconds are whole, so they can be a little less than the seconds: the distance has a sign, around the wrap)
            double gone = math.fmod(math.fmod(double(milliseconds) - seconds * 1000.0, 4294967296.0) + 6442450944.0, 4294967296.0) - 2147483648.0
            if gone < -5.0 or gone > 5000.0 then e.enabled = false end
            unsigned later = util.GetMilliseconds()
            if later - milliseconds > 5000u then e.enabled = false end

            -- files and strings
            string path = util.JoinPath('some', 'file.txt')
            if path:len() < 13u or util.FileExists('no_such_file_here.txt') or not util.FileExists('unit_test_c4_util_exists.txt') then e.enabled = false end
            if util.RandomString(12u):len() ~= 12u or util.RandomString(0u):len() ~= 0u then e.enabled = false end
            e.label = path
            e.count = 3
        end
    )");
    World world({MakeClass("util", "c4_util")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    TEST_REQUIRE(entity->GetVar<bool>("enabled"));
    TEST_REQUIRE(entity->GetVar<int>("count") == 3);
    const auto label = entity->GetVar<std::string>("label");
    TEST_REQUIRE(label.find("some") == 0 && label.find("file.txt") != std::string::npos);
    std::remove(exists.c_str());
}

void unit_test_c4_nodes()
{
    TEST_CASE(test::Type::Feature)

    // the methods of the nodes
    WriteScript("c4_nodes", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            EntityNodeRef node = e:GetNode(0u)
            vec2 pos = node:GetTranslation()
            node:SetTranslation(pos + vec2(10.0, 20.0))
            node:SetScale(vec2(2.0, 3.0))
            node:SetSize(node:GetSize() * 2.0)
            node:SetRotation(node:GetRotation() + 1.5)
            e.velocity = node:GetScale()
            e.count = int(e:GetNumNodes())
            if e:IsDying() or e:HasBeenKilled() then e.count = 99 end
        end
    )");
    World world({MakeClass("nodes", "c4_nodes")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    const auto& node = entity->GetNode(0);
    TEST_REQUIRE(node.GetTranslation() == glm::vec2(11.0f, 22.0f));
    TEST_REQUIRE(node.GetScale() == glm::vec2(2.0f, 3.0f));
    TEST_REQUIRE(node.GetSize() == glm::vec2(20.0f, 40.0f));
    TEST_REQUIRE(real::equals(node.GetRotation(), 1.5f));
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(2.0f, 3.0f));
    TEST_REQUIRE(entity->GetVar<int>("count") == 1);
}

void unit_test_c4_text_item()
{
    TEST_CASE(test::Type::Feature)

    // node 0 has no text item (nil), node 1 has.
    WriteScript("c4_text_item", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            EntityNodeRef body = e:GetNode(0u)
            EntityNodeRef label = e:GetNode(1u)
            if body:HasTextItem() or body:GetTextItem() ~= nil then e.enabled = false end
            if label:HasTextItem() then
                TextItemRef text = label:GetTextItem()
                e.label = text:GetText()
                text:SetText('score ' .. tostring(42))
                e.speed = text:GetLineHeight()
                e.count = int(text:GetFontSize())
            end
        end
    )");
    auto klass = MakeClass("text_item", "c4_text_item");
    game::TextItemClass text_class;
    text_class.SetText("hello text");
    text_class.SetFontSize(24);
    text_class.SetLineHeight(1.5f);
    game::EntityNodeClass label_node;
    label_node.SetName("label");
    label_node.SetTextItem(text_class);
    klass->LinkChild(nullptr, klass->AddNode(label_node));

    World world({klass});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    // the node without a text item gives nil
    TEST_REQUIRE(entity->GetVar<bool>("enabled"));
    TEST_REQUIRE(entity->GetVar<std::string>("label") == "hello text");
    TEST_REQUIRE(entity->GetVar<int>("count") == 24);
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 1.5f));
    TEST_REQUIRE(entity->GetNode(1).GetTextItem()->GetText() == "score 42");

    // The text item can go away with no way to tell, so the script has it for the function only
    // and cannot keep it in a variable.
    TEST_REQUIRE(Contains(PlayError("TextItemRef kept\nfunction Update(EntityRef e, double t, double dt) end\n", "c4_text_scoped"),
                          "a script variable cannot hold a TextItemRef, the object is only valid in the function that gets it"));
    // (a node and an entity are fine)
    TEST_REQUIRE(PlayError("EntityNodeRef node\nEntityRef other\nfunction Update(EntityRef e, double t, double dt) end\n", "c4_nodes_kept") == "");
}

void unit_test_c4_structs()
{
    TEST_CASE(test::Type::Feature)

    // A struct is a value of the script. It can carry the properties of the entity (and the vectors
    // and the numbers that come from the nodes) around the script's functions.
    WriteScript("c4_structs", R"(
        struct Motion
            vec2 velocity
            float speed = 2.0
            int steps
        end
        Motion total

        function Advance(Motion m, float dt) : Motion
            m.velocity.x += m.speed * dt
            m.steps += 1
            return m
        end
        function Update(EntityRef e, double game_time, double dt)
            Motion m = { velocity = e.velocity }
            m = Advance(m, float(dt) * 10.0)
            e.velocity = m.velocity
            e.count = m.steps
            total.steps += m.steps
            total.speed = m.speed
            EntityNodeRef node = e:GetNode(0u)
            node:SetTranslation(m.velocity)
            e.speed = total.speed + float(total.steps)
        end
    )");
    World world({MakeClass("struct_entity", "c4_structs")});
    auto* entity = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    runtime.Update(0.0, 0.1);
    // velocity (1, 2) + 2.0 * 1.0 on x
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(3.0f, 2.0f));
    TEST_REQUIRE(entity->GetVar<int>("count") == 1);
    TEST_REQUIRE(entity->GetNode(0).GetTranslation() == glm::vec2(3.0f, 2.0f));
    // the variable of the script keeps its fields from one call to the next
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 3.0f));
    runtime.Update(0.1, 0.1);
    TEST_REQUIRE(entity->GetVar<glm::vec2>("velocity") == glm::vec2(5.0f, 2.0f));
    TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 4.0f));
}

void unit_test_c4_vehicle_example()
{
    TEST_CASE(test::Type::Feature)

    // The racing game flavoured example script, with the script that it includes,
    // against the same thing in C++.
    auto klass = std::make_shared<game::EntityClass>();
    klass->SetName("car");
    klass->SetC4ScriptId(std::string(SCRIPT_EXAMPLES_DIR) + "/vehicle");
    klass->SetFlag(game::EntityClass::Flags::UpdateEntity, true);
    klass->AddScriptVar(game::ScriptVar("heading",  0.5f, false));
    klass->AddScriptVar(game::ScriptVar("velocity", glm::vec2(10.0f, 0.0f), false));
    klass->AddScriptVar(game::ScriptVar("position", glm::vec2(0.0f, 0.0f), false));
    klass->AddScriptVar(game::ScriptVar("throttle", 0.0f, false));
    klass->AddScriptVar(game::ScriptVar("brake",    0.0f, false));
    klass->AddScriptVar(game::ScriptVar("steering", 0.0f, false));

    World world({klass});
    auto* car = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, SCRIPT_EXAMPLES_DIR);
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    // the same in C++
    float heading = 0.5f;
    glm::vec2 velocity(10.0f, 0.0f);
    glm::vec2 position(0.0f, 0.0f);

    const float dt = 1.0f / 60.0f;
    for (int frame=0; frame<600; ++frame)
    {
        const float throttle = frame < 300 ? 1.0f : 0.0f;
        const float brake    = frame >= 400 ? 0.5f : 0.0f;
        const float steering = std::sin(static_cast<float>(frame) * 0.05f) * 1.5f;
        car->SetVar("throttle", throttle);
        car->SetVar("brake", brake);
        car->SetVar("steering", steering);
        runtime.Update(frame * dt, dt);

        const glm::vec2 forward(std::cos(heading), std::sin(heading));
        const glm::vec2 right(forward.y, -forward.x);
        velocity = velocity - right * glm::dot(velocity, right) * 0.9f;
        if (throttle > 0.0f)
            velocity = velocity + forward * (throttle * 40.0f * dt);
        else if (brake > 0.0f)
            velocity = velocity - forward * (brake * 60.0f * dt);
        const float speed = glm::length(velocity);
        if (speed > 80.0f)
            velocity = velocity * (80.0f / speed);
        velocity = velocity * (1.0f - 0.35f * dt);
        position = position + velocity * dt;
        heading  = heading + std::fmax(-1.0f, std::fmin(1.0f, steering)) * 2.0f * dt;

        const auto near = [](float a, float b) { return std::fabs(a - b) <= 1e-4f * std::fmax(1.0f, std::fabs(b)); };
        const auto v = car->GetVar<glm::vec2>("velocity");
        const auto p = car->GetVar<glm::vec2>("position");
        if (!near(v.x, velocity.x) || !near(v.y, velocity.y) || !near(p.x, position.x) || !near(p.y, position.y) ||
            !near(car->GetVar<float>("heading"), heading))
        {
            std::fprintf(stderr, "frame %d: velocity (%g, %g) vs (%g, %g) position (%g, %g) vs (%g, %g)\n", frame,
                         v.x, v.y, velocity.x, velocity.y, p.x, p.y, position.x, position.y);
        }
        TEST_REQUIRE(near(v.x, velocity.x) && near(v.y, velocity.y));
        TEST_REQUIRE(near(p.x, position.x) && near(p.y, position.y));
        TEST_REQUIRE(near(car->GetVar<float>("heading"), heading));
    }
    // it did move
    TEST_REQUIRE(glm::length(position) > 100.0f);
}

void unit_test_c4_entity_ref()
{
    TEST_CASE(test::Type::Feature)

    // An EntityRef is how a script remembers an entity. The entity can be killed
    // and deleted at any time. The runtime clears the references in EndLoop, before
    // the scene deletes the killed entities, so the script sees nil and not
    // a dangling pointer.
    WriteScript("c4_entity_ref", R"(
        EntityRef remembered
        function Update(EntityRef e, double game_time, double dt)
            EntityRef other = remembered
            if other == nil then
                e.count = -1
            elseif other == e then
                e.count = 2
            else
                e.count = 10 + int(other:GetName():len())
            end
            if e:GetName() == 'a' then
                remembered = e
            end
        end
    )");

    // both entities are of the same class so they share the script and its variables
    const auto klass = MakeClass("ref_entity", "c4_entity_ref");
    World world({klass, klass});
    auto* a = world.Get("a");
    auto* b = world.Get("b");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.0, 0.1);
    // 'a' runs first when nothing has been remembered yet, then 'b' sees 'a'
    TEST_REQUIRE(a->GetVar<int>("count") == -1);
    TEST_REQUIRE(b->GetVar<int>("count") == 11);
    runtime.Update(0.1, 0.1);
    // 'a' remembered itself, 'b' sees 'a' (the name has one letter)
    TEST_REQUIRE(a->GetVar<int>("count") == 2);
    TEST_REQUIRE(b->GetVar<int>("count") == 11);
    runtime.EndLoop();
    world.scene->EndLoop();

    // The entity is killed. The kill flag is on in the next iteration of the loop.
    // The entity is still there then and the reference works. The reference is
    // cleared at the end of that iteration, before the scene deletes the entity.
    world.scene->BeginLoop();
    runtime.BeginLoop();
    world.scene->KillEntity(a);
    runtime.Update(0.2, 0.1);
    TEST_REQUIRE(b->GetVar<int>("count") == 11);
    runtime.EndLoop();
    world.scene->EndLoop();

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.3, 0.1);
    TEST_REQUIRE(b->GetVar<int>("count") == 11);
    runtime.EndLoop();
    world.scene->EndLoop();

    world.scene->BeginLoop();
    runtime.BeginLoop();
    TEST_REQUIRE(world.scene->FindEntityByInstanceName("a") == nullptr);
    runtime.Update(0.4, 0.1);
    // the entity is gone and the script sees nil
    TEST_REQUIRE(b->GetVar<int>("count") == -1);
    runtime.EndLoop();
    world.scene->EndLoop();

    runtime.EndPlay(world.scene.get(), nullptr);
}

// The class library of the test. Only the entity classes that the test gives are found.
class TestContext : public engine::ClassLibrary {
public:
    explicit TestContext(game::Scene*) {}
    void AddClass(std::shared_ptr<const game::EntityClass> klass)
    { mClasses.push_back(klass); }

    // ClassLibrary
    ClassHandle<const audio::GraphClass> FindAudioGraphClassById(const std::string&) const override { return nullptr; }
    ClassHandle<const audio::GraphClass> FindAudioGraphClassByName(const std::string&) const override { return nullptr; }
    ClassHandle<const uik::Window> FindUIByName(const std::string&) const override { return nullptr; }
    ClassHandle<const uik::Window> FindUIById(const std::string&) const override { return nullptr; }
    ClassHandle<const gfx::MaterialClass> FindMaterialClassByName(const std::string&) const override { return nullptr; }
    ClassHandle<const gfx::MaterialClass> FindMaterialClassById(const std::string&) const override { return nullptr; }
    ClassHandle<const gfx::DrawableClass> FindDrawableClassById(const std::string&) const override { return nullptr; }
    ClassHandle<const game::EntityClass> FindEntityClassByName(const std::string& name) const override
    {
        for (const auto& klass : mClasses)
            if (klass->GetName() == name)
                return klass;
        return nullptr;
    }
    ClassHandle<const game::EntityClass> FindEntityClassById(const std::string&) const override { return nullptr; }
    ClassHandle<const game::SceneClass> FindSceneClassByName(const std::string&) const override { return nullptr; }
    ClassHandle<const game::SceneClass> FindSceneClassById(const std::string&) const override { return nullptr; }
    ClassHandle<const game::TilemapClass> FindTilemapClassById(const std::string&) const override { return nullptr; }

private:
    std::vector<std::shared_ptr<const game::EntityClass>> mClasses;
};

void unit_test_c4_game_object()
{
    TEST_CASE(test::Type::Feature)

    // Scene, Tilemap and Game are objects that every script has by their names.
    // The script makes the arguments of a new entity and the event, the game
    // copies what it needs from them.
    WriteScript("c4_game_object", R"(
        function Update(EntityRef e, double game_time, double dt)
            EntityArgs args = EntityArgs()
            args.name = 'spawned ' .. e:GetName()
            args.position = vec2(3.0, 4.0)
            args.scale = vec2(2.0, 2.0)
            args.rotation = 0.5
            args.render_layer = 2
            args.async_spawn = false
            args:SetVarInt('count', 5)
            args:SetVarString('label', 'made by a script')
            EntityRef spawned = Scene:SpawnEntity(args, 'spawn_target')
            if spawned == nil then
                e.count = -1
            else
                e.count = 1
            end
            EntityRef missing = Scene:SpawnEntity(args, 'no_such_class')
            if missing == nil then e.speed = 7.0 end

            GameEvent ev = GameEvent()
            ev.from = 'tester'
            ev.to = 'game'
            ev.message = 'dead'
            ev:SetInt('value', 42)
            ev:SetFloat('ratio', 0.5)
            ev:SetString('who', e:GetName())
            ev:SetBool('flag', true)
            ev:SetVec2('where', vec2(1.0, 2.0))
            Game:PostEvent(ev)
            Game:DebugPrint('hello ' .. ev.message .. ' ' .. ev.from)
        end
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            if scene == Scene and Game ~= nil then e.label = 'globals ok' end
            if Tilemap == map then e.speed = 1.0 end
        end
    )");

    const auto target = MakeClass("spawn_target", "");
    World world({MakeClass("spawner", "c4_game_object")});
    TestContext context(world.scene.get());
    context.AddClass(target);

    auto* a = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(&context, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    // the globals are the scene and the map that the runtime was given
    TEST_REQUIRE(a->GetVar<std::string>("label") == "globals ok");
    TEST_REQUIRE(real::equals(a->GetVar<float>("speed"), 1.0f));

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(a->GetVar<int>("count") == 1);
    TEST_REQUIRE(real::equals(a->GetVar<float>("speed"), 7.0f));

    // the new entity is in the scene when the next iteration of the loop begins
    TEST_REQUIRE(world.scene->FindEntityByInstanceName("spawned a") == nullptr);
    runtime.EndLoop();
    world.scene->EndLoop();
    world.scene->BeginLoop();
    runtime.BeginLoop();
    auto* spawned = world.scene->FindEntityByInstanceName("spawned a");
    TEST_REQUIRE(spawned);
    TEST_REQUIRE(spawned->GetClassName() == "spawn_target");
    TEST_REQUIRE(spawned->GetRenderLayer() == 2);
    TEST_REQUIRE(spawned->GetVar<int>("count") == 5);
    TEST_REQUIRE(spawned->GetVar<std::string>("label") == "made by a script");

    // the script's requests to the engine are the actions
    std::vector<engine::GameEvent> events;
    std::vector<std::string> prints;
    const auto drain = [&]() {
        engine::Action action;
        while (runtime.GetNextAction(&action))
        {
            if (const auto* ptr = std::get_if<engine::PostEventAction>(&action))
                events.push_back(ptr->event);
            else if (const auto* ptr = std::get_if<engine::DebugPrintAction>(&action))
                prints.push_back(ptr->message);
            else TEST_REQUIRE(!"unexpected action");
        }
    };
    drain();
    TEST_REQUIRE(events.size() == 1);
    const auto& ev = events[0];
    TEST_REQUIRE(std::get<std::string>(ev.from) == "tester");
    TEST_REQUIRE(std::get<std::string>(ev.to) == "game");
    TEST_REQUIRE(ev.message == "dead");
    TEST_REQUIRE(std::get<int>(ev.values.at("value")) == 42);
    TEST_REQUIRE(real::equals(std::get<float>(ev.values.at("ratio")), 0.5f));
    TEST_REQUIRE(std::get<std::string>(ev.values.at("who")) == "a");
    TEST_REQUIRE(std::get<bool>(ev.values.at("flag")));
    TEST_REQUIRE(std::get<glm::vec2>(ev.values.at("where")) == glm::vec2(1.0f, 2.0f));
    TEST_REQUIRE(prints.size() == 1);
    TEST_REQUIRE(prints[0] == "hello dead tester");

    // the objects of the script's call are gone but the event is a copy.
    runtime.Update(0.1, 0.1);
    drain();
    TEST_REQUIRE(events.size() == 2);
    TEST_REQUIRE(std::get<std::string>(events[0].from) == "tester");
    TEST_REQUIRE(std::get<int>(events[0].values.at("value")) == 42);
    runtime.EndLoop();
    world.scene->EndLoop();

    runtime.EndPlay(world.scene.get(), nullptr);
}

void unit_test_c4_object_literals()
{
    TEST_CASE(test::Type::Feature)

    // The arguments of a new entity and the events are made with { name = value, ... }. The
    // type is the one that the parameter has, or it is written before the brace.
    WriteScript("c4_object_literals", R"(
        function Update(EntityRef e, double game_time, double dt)
            EntityRef spawned = Scene:SpawnEntity({
                name = 'spawned ' .. e:GetName(),
                position = vec2(3.0, 4.0),
                scale = vec2(2.0, 2.0),
                rotation = 0.5,
                render_layer = 2,
                async_spawn = false,
            }, 'spawn_target')
            if spawned == nil then
                e.count = -1
            else
                e.count = 1
            end

            EntityArgs args = EntityArgs{ name = 'second' }
            args:SetVarInt('count', 5)
            EntityRef second = Scene:SpawnEntity(args, 'spawn_target')

            GameEvent ev = { from = 'tester', to = 'game', message = 'dead' }
            ev:SetInt('value', 42)
            Game:PostEvent(ev)
            Game:PostEvent(GameEvent{ from = 'inline', message = 'hello' })
        end
    )");

    const auto target = MakeClass("spawn_target", "");
    World world({MakeClass("literal_spawner", "c4_object_literals")});
    TestContext context(world.scene.get());
    context.AddClass(target);

    auto* a = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(&context, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(a->GetVar<int>("count") == 1);
    runtime.EndLoop();
    world.scene->EndLoop();
    world.scene->BeginLoop();
    runtime.BeginLoop();

    auto* spawned = world.scene->FindEntityByInstanceName("spawned a");
    TEST_REQUIRE(spawned);
    TEST_REQUIRE(spawned->GetClassName() == "spawn_target");
    TEST_REQUIRE(spawned->GetRenderLayer() == 2);
    auto* second = world.scene->FindEntityByInstanceName("second");
    TEST_REQUIRE(second);
    TEST_REQUIRE(second->GetVar<int>("count") == 5);

    // the events
    std::vector<engine::GameEvent> events;
    engine::Action action;
    while (runtime.GetNextAction(&action))
    {
        if (const auto* ptr = std::get_if<engine::PostEventAction>(&action))
            events.push_back(ptr->event);
    }
    TEST_REQUIRE(events.size() == 2);
    TEST_REQUIRE(std::get<std::string>(events[0].from) == "tester");
    TEST_REQUIRE(std::get<std::string>(events[0].to) == "game");
    TEST_REQUIRE(events[0].message == "dead");
    TEST_REQUIRE(std::get<int>(events[0].values.at("value")) == 42);
    TEST_REQUIRE(std::get<std::string>(events[1].from) == "inline");
    TEST_REQUIRE(events[1].message == "hello");

    runtime.EndLoop();
    world.scene->EndLoop();
    runtime.EndPlay(world.scene.get(), nullptr);

    // a field that the class doesn't have is an error of the script that tells which ones there are
    const auto error = PlayError("function Update(EntityRef e, double t, double dt)\n"
                                 "  EntityRef x = Scene:SpawnEntity({ nmae = 'x' }, 'any')\nend", "c4_literal_typo");
    TEST_REQUIRE(Contains(error, "the type 'EntityArgs' has no field 'nmae' (the fields are: name, position, scale, rotation, delay, "
                                 "render_layer, async_spawn, enable_logging)"));
}

void unit_test_c4_game_actions()
{
    TEST_CASE(test::Type::Feature)

    // What the game asks of the engine are actions in a queue, in the order that
    // the script made them.
    WriteScript("c4_game_actions", R"(
        function Update(EntityRef e, double game_time, double dt)
            Game:Suspend()
            Game:Resume()
            Game:Delay(1.5)
            Game:Quit(3)
            Game:EnableEffect('bloom', true)
            Game:ShowDeveloperUI(true)
            Game:GrabMouse(true)
            Game:BlockKeyboard(true)
            Game:SetFullScreen(true)
            Game:DebugPause(true)
            Game:EnableTracing(true)
            Game:EndPlay()
            SceneRef played = Game:Play('no_such_scene')
            if played == nil then e.count = 1 end
        end
    )");
    World world({MakeClass("actions_entity", "c4_game_actions")});
    TestContext context(world.scene.get());
    auto* a = world.Get("a");
    TestLoader loader;
    engine::C4Runtime runtime(&context, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    // nothing has been asked yet
    engine::Action action;
    TEST_REQUIRE(!runtime.GetNextAction(&action));

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.0, 0.1);
    TEST_REQUIRE(a->GetVar<int>("count") == 1);

    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::holds_alternative<engine::SuspendAction>(action));
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::holds_alternative<engine::ResumeAction>(action));
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(real::equals(std::get<engine::DelayAction>(action).seconds, 1.5f));
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::QuitAction>(action).exit_code == 3);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::EnableEffectAction>(action).name == "bloom");
    TEST_REQUIRE(std::get<engine::EnableEffectAction>(action).value);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::ShowDeveloperUIAction>(action).show);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::GrabMouseAction>(action).grab);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::BlockKeyboardAction>(action).block);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::RequestFullScreenAction>(action).full_screen);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::DebugPauseAction>(action).pause);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::get<engine::EnableTracing>(action).enabled);
    TEST_REQUIRE(runtime.GetNextAction(&action));
    TEST_REQUIRE(std::holds_alternative<engine::EndPlayAction>(action));
    // Play of a scene that doesn't exist is not an action
    TEST_REQUIRE(!runtime.GetNextAction(&action));

    runtime.EndLoop();
    world.scene->EndLoop();
    runtime.EndPlay(world.scene.get(), nullptr);
}

void unit_test_c4_entity_list()
{
    TEST_CASE(test::Type::Feature)

    // The scene's functions give the script lists of entities, that the script
    // goes through with a for loop.
    WriteScript("c4_entity_list", R"(
        function Update(EntityRef e, double game_time, double dt)
            int same = 0
            for EntityRef other in Scene:ListEntitiesByClassName('list_entity') do
                if other == e then same = same + 1 end
            end
            int none = 0
            for EntityRef other in Scene:ListEntitiesByClassName('no_such_class') do
                none = none + 1
            end
            int total = 0
            for EntityRef other in Scene:ListEntitiesByClassName('list_entity') do
                total = total + 1
                if other:GetName() == 'b' then break end
            end
            e.count = same * 100 + none * 10 + total
            EntityRef found = Scene:FindEntityByInstanceName('c')
            if found == nil then e.speed = 1.0 else e.speed = float(Scene:GetNumEntities()) end
            EntityRef first = Scene:GetEntity(0u)
            e.label = first:GetName()
        end
    )");

    const auto klass = MakeClass("list_entity", "c4_entity_list");
    World world({klass, klass, klass});
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.0, 0.1);
    // every entity finds itself once in the list, there are no entities
    // of the other class, and the loop stops at 'b' (a and b are counted).
    for (const auto* name : {"a", "b", "c"})
    {
        auto* entity = world.Get(name);
        TEST_REQUIRE(entity->GetVar<int>("count") == 100 + 0 + 2);
        TEST_REQUIRE(real::equals(entity->GetVar<float>("speed"), 3.0f));
        TEST_REQUIRE(entity->GetVar<std::string>("label") == "a");
    }
    runtime.EndLoop();
    world.scene->EndLoop();
    runtime.EndPlay(world.scene.get(), nullptr);
}

void unit_test_c4_import_export()
{
    TEST_CASE(test::Type::Feature)

    // The script of an entity class calls the exported functions of the script of
    // another entity class. The two classes here import each other. Every class
    // has one script instance, so the exporting script's variables are shared
    // by all of its callers.
    WriteScript("c4_exporter", R"(
        import('importer_class') as Imp
        int total = 0
        export function Add(EntityRef e, int amount) : int
            total = total + amount
            return total
        end
        export function Describe(EntityRef e) : string return 'seen by the exporter: ' .. e:GetName() end
        export function Total() : int return total end
        export function Pong(int n) : int return n + 1 end
        function Update(EntityRef e, double game_time, double dt)
            e.count = total
        end
    )");
    WriteScript("c4_importer", R"(
        import('exporter_class') as Ex
        export function Ping(int n) : int return n * 2 end
        function Update(EntityRef e, double game_time, double dt)
            e.count = Ex.Add(e, 5)
            e.label = Ex.Describe(e)
            e.speed = float(Ex.Total()) + float(Ex.Pong(1))
        end
    )");

    const auto exporter = MakeClass("exporter_class", "c4_exporter");
    const auto importer = MakeClass("importer_class", "c4_importer");
    World world({importer, exporter});
    TestContext context(world.scene.get());
    context.AddClass(importer);
    context.AddClass(exporter);
    auto* a = world.Get("a");
    auto* b = world.Get("b");
    TestLoader loader;
    engine::C4Runtime runtime(&context, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);

    world.scene->BeginLoop();
    runtime.BeginLoop();
    runtime.Update(0.0, 0.1);
    // 'a' runs the importer: it adds to the exporter's total. 'b' runs the exporter's
    // own Update and reads the same variable.
    TEST_REQUIRE(a->GetVar<int>("count") == 5);
    TEST_REQUIRE(a->GetVar<std::string>("label") == "seen by the exporter: a");
    TEST_REQUIRE(real::equals(a->GetVar<float>("speed"), 5.0f + 2.0f));
    TEST_REQUIRE(b->GetVar<int>("count") == 5);
    runtime.Update(0.1, 0.1);
    TEST_REQUIRE(a->GetVar<int>("count") == 10);
    TEST_REQUIRE(b->GetVar<int>("count") == 10);
    runtime.EndLoop();
    world.scene->EndLoop();
    runtime.EndPlay(world.scene.get(), nullptr);

    // the problems are errors of the script, shown by the editor
    const auto play_error = [&](const std::string& name, const std::string& source, bool with_classes) {
        WriteScript(name, source);
        const auto klass = MakeClass(name + "_class", name);
        const auto plain = std::make_shared<game::EntityClass>();
        plain->SetName("no_script_class");
        World world({klass});
        TestContext context(world.scene.get());
        context.AddClass(klass);
        context.AddClass(plain);
        TestLoader loader;
        engine::C4Runtime runtime(with_classes ? &context : nullptr, ".");
        runtime.SetDataLoader(&loader);
        try
        {
            runtime.BeginPlay(world.scene.get(), nullptr);
        }
        catch (const engine::C4RuntimeError& error)
        {
            return std::string(error.what());
        }
        return std::string();
    };
    TEST_REQUIRE(Contains(play_error("c4_imp1", "import('nothing')", true), "cannot load the script of 'nothing' to import it"));
    TEST_REQUIRE(Contains(play_error("c4_imp2", "import('no_script_class')", true), "cannot load the script of 'no_script_class' to import it"));
    TEST_REQUIRE(Contains(play_error("c4_imp3", "export function Update(EntityRef e, double t, double dt) end", true),
                          "'Update' is called by the engine and cannot be exported"));
    TEST_REQUIRE(Contains(play_error("c4_imp4", "export function F(Self s) end", true), "an exported function cannot use Self, use EntityRef"));
    TEST_REQUIRE(Contains(play_error("c4_imp4b", "export function F(EntityRef e) : Self return e end", true),
                          "an exported function cannot use Self, use EntityRef"));
    TEST_REQUIRE(Contains(play_error("c4_imp5", "export function F() : EntityArgs return EntityArgs() end", true),
                          "an exported function cannot return a EntityArgs"));
    // without a class library no other script can be found
    TEST_REQUIRE(Contains(play_error("c4_imp6", "import('c4_imp6_class')", false), "cannot load the script of 'c4_imp6_class' to import it"));
}

// Collects what is logged.
class CaptureLogger : public base::Logger {
public:
    void Write(base::LogEvent type, const char*, int, const char* msg, double) override
    { if (type == base::LogEvent::Error) errors.push_back(msg); }
    void Write(base::LogEvent type, const char* msg) override
    { if (type == base::LogEvent::Error) errors.push_back(msg); }
    void Flush() override {}
    base::bitflag<WriteType> GetWriteMask() const override
    {
        base::bitflag<WriteType> writes;
        writes.set(WriteType::WriteRaw);
        return writes;
    }
    std::vector<std::string> errors;
};

void unit_test_c4_script_errors_propagate_to_the_top()
{
    TEST_CASE(test::Type::Feature)

    // The scripts are content and they are wrong sometimes. A mistake in a script
    // (a node index that is out of range, a nil object) is not an engine bug so
    // the engine does not assert. The script halts and the error, with the script
    // call stack, propagates as an exception to the top level (the editor's play
    // window or the main app) where it is shown to the game programmer.
    // Same as the native application hitting a SIGSEGV and being killed.
    WriteScript("c4_failing", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            e.label = 'began'
        end
        function Update(EntityRef e, double game_time, double dt)
            e.count = e.count + 1
            if e:GetName() == 'a' then
                EntityNodeRef node = e:GetNode(7u)
                e.speed = 99.0
            end
            e.label = 'ran'
        end
        function Tick(EntityRef e, double game_time, double dt)
            EntityRef nothing = nil
            e.count = int(nothing:GetNumNodes())
        end
    )");

    const auto klass = MakeClass("failing", "c4_failing");
    World world({klass, klass});
    auto* a = world.Get("a");
    auto* b = world.Get("b");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);

    CaptureLogger log;
    base::SetGlobalLog(&log);

    runtime.BeginPlay(world.scene.get(), nullptr);
    world.scene->BeginLoop();
    runtime.BeginLoop();

    std::string error;
    try
    {
        runtime.Update(0.1, 0.1);
    }
    catch (const engine::C4RuntimeError& e)
    {
        error = e.what();
    }
    // the exception carries what happened and the script call stack
    TEST_REQUIRE(Contains(error, "the node index 7 is out of range, the entity 'a' has 1 nodes"));
    TEST_REQUIRE(Contains(error, "Script call stack:"));
    TEST_REQUIRE(Contains(error, "at Update (c4_failing.c4:"));
    // what the script did before the error stays, what it would have done after doesn't happen
    TEST_REQUIRE(a->GetVar<int>("count") == 1);
    TEST_REQUIRE(real::equals(a->GetVar<float>("speed"), 4.0f));
    TEST_REQUIRE(a->GetVar<std::string>("label") == "began");
    // the failure was also logged
    TEST_REQUIRE(log.errors.size() == 2);
    TEST_REQUIRE(Contains(log.errors[1], "at Update (c4_failing.c4:"));

    // a nil object in a callback is the same
    error.clear();
    try
    {
        runtime.Tick(0.1, 0.1);
    }
    catch (const engine::C4RuntimeError& e)
    {
        error = e.what();
    }
    TEST_REQUIRE(Contains(error, "the object is nil"));
    TEST_REQUIRE(Contains(error, "at Tick (c4_failing.c4:"));
    (void)b;
    base::SetGlobalLog(nullptr);

    // a mistake in the initial values of the variables is an error when the script is
    // loaded, with the position in the script
    const auto init_error = PlayError("int one = 1\nint bad = 1 / zero()\nfunction zero() : int return 0 end\n"
                                 "function Update(EntityRef e, double game_time, double dt) end", "c4_failing_init2");
    TEST_REQUIRE(Contains(init_error, "integer division by zero"));
    TEST_REQUIRE(Contains(init_error, "c4_failing_init2.c4:2"));
}

void unit_test_c4_nil_arguments_of_game_are_faults()
{
    TEST_CASE(test::Type::Feature)

    // A class that doesn't exist is the content of the game and it is not a script error
    // (see unit_test_c4_game_object, the script gets nil). The arguments and the event are
    // objects of the script (Owned) and they can't be nil: the compiler refuses nil for
    // them, so the engine never sees a nil there. (The natives take them by reference as well,
    // and the binder raises a script error for nil if that is ever not so.)
    const auto body = [](const std::string& statements) {
        return "function Update(EntityRef e, double game_time, double dt)\n" + statements + "\nend\n";
    };
    auto error = PlayError(body("EntityArgs args = nil\nEntity x = Scene:SpawnEntity(args, 'any')"), "c4_nil_args");
    TEST_REQUIRE(Contains(error, "c4_nil_args.c4:2:"));
    TEST_REQUIRE(Contains(error, "must be EntityArgs but it is nil"));
    error = PlayError(body("GameEvent ev = nil\nGame:PostEvent(ev)"), "c4_nil_event");
    TEST_REQUIRE(Contains(error, "must be GameEvent but it is nil"));
}

void unit_test_c4_strings_and_doubles()
{
    TEST_CASE(test::Type::Feature)

    // The time of the callbacks is a double. The strings of the entities
    // (properties) are copied when they are stored, the strings that the
    // script makes are only for the call.
    WriteScript("c4_strings", R"(
        function BeginPlay(EntityRef e, SceneRef scene, TilemapRef map)
            e.label = 'begin'
        end
        function Update(EntityRef e, double game_time, double dt)
            e.label = e.label .. '!'
            e.count = int(game_time * 1000.0)
            if e:GetClassName() == 'strings_entity' and e:GetName() == 'a' then
                e.speed = 1.0
            end
            e.velocity = vec2(float(dt * 1000.0), 0.0)
        end
        function Tick(EntityRef e, double game_time, double dt)
            e.label = 'tick ' .. tostring(e.count) .. ' ' .. e:GetNode(0u):GetName() .. ' ' .. tostring(e:GetId():len())
        end
    )");

    World world({MakeClass("strings_entity", "c4_strings"), MakeClass("other_entity", "c4_strings")});
    auto* a = world.Get("a");
    auto* b = world.Get("b");
    TestLoader loader;
    engine::C4Runtime runtime(nullptr, ".");
    runtime.SetDataLoader(&loader);
    runtime.BeginPlay(world.scene.get(), nullptr);
    TEST_REQUIRE(a->GetVar<std::string>("label") == "begin");

    // 10 hours of game time. A float has lost the milliseconds by then.
    const double time = 36000.016;
    runtime.Update(time, 0.016);
    TEST_REQUIRE(a->GetVar<std::string>("label") == "begin!");
    TEST_REQUIRE(a->GetVar<int>("count") == static_cast<int>(time * 1000.0));
    // (a float cannot hold this time)
    TEST_REQUIRE(static_cast<double>(static_cast<float>(time)) != time);
    TEST_REQUIRE(real::equals(a->GetVar<float>("speed"), 1.0f));
    // the name and the class decide: this is not the entity 'a' of the class
    TEST_REQUIRE(real::equals(b->GetVar<float>("speed"), 4.0f));
    TEST_REQUIRE(real::equals(a->GetVar<glm::vec2>("velocity").x, 16.0f));

    runtime.Tick(time, 0.016);
    const auto expected = "tick " + std::to_string(static_cast<int>(time * 1000.0)) + " body " + std::to_string(a->GetId().size());
    TEST_REQUIRE(a->GetVar<std::string>("label") == expected);

    // the strings grow by one every update and every one of them is a copy
    // that is made when the value is stored.
    a->SetVar("label", std::string("x"));
    for (int i=0; i<200; ++i)
        runtime.Update(time + i, 0.016);
    TEST_REQUIRE(a->GetVar<std::string>("label") == "x" + std::string(200, '!'));
    // (the tick had set the label of the other entity)
    TEST_REQUIRE(b->GetVar<std::string>("label") ==
                 "tick " + std::to_string(static_cast<int>(time * 1000.0)) + " body " + std::to_string(b->GetId().size()) +
                 std::string(200, '!'));
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_c4_entity_lifecycle();
    unit_test_c4_shared_script_state();
    unit_test_c4_property_types();
    unit_test_c4_array_properties();
    unit_test_c4_self_and_other_entities();
    unit_test_c4_script_errors();
    unit_test_c4_other_runtimes_scripts();
    unit_test_c4_include();
    unit_test_c4_nodes();
    unit_test_c4_base_library();
    unit_test_c4_data_library();
    unit_test_c4_gfx();
    unit_test_c4_wdk();
    unit_test_c4_uik();
    unit_test_c4_util();
    unit_test_c4_text_item();
    unit_test_c4_structs();
    unit_test_c4_vehicle_example();
    unit_test_c4_strings_and_doubles();
    unit_test_c4_entity_ref();
    unit_test_c4_game_object();
    unit_test_c4_game_actions();
    unit_test_c4_object_literals();
    unit_test_c4_entity_list();
    unit_test_c4_import_export();
    unit_test_c4_script_errors_propagate_to_the_top();
    unit_test_c4_nil_arguments_of_game_are_faults();
    return 0;
}
) // TEST_MAIN
