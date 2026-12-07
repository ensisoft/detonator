// Copyright (C) 2020-2023 Sami Väisänen
// Copyright (C) 2020-2023 Ensisoft http://www.ensisoft.com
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
#  include <QApplication>
#  include <QIcon>
#  include <QPalette>
#  include <QString>
#  include <QStringList>
#  include <QTextStream>
#  include <neargye/magic_enum.hpp>
#include "warnpop.h"

#include <algorithm>
#include <map>

#include "base/assert.h"
#include "base/easing.h"
#include "base/logging.h"
#include "base/color4f.h"
#include "base/format.h"
#include "base/utility.h"
#include "editor/app/utility.h"
#include "editor/app/format.h"
#include "editor/app/lua-doc.h"

#include "wdk/keys.h"

namespace {

const char* DescribeCurve(easing::Curve curve) noexcept
{
    switch (curve)
    {
        case easing::Curve::StepStart:          return "No interpolation, a discrete jump from y0 to y1 when t > 0.0";
        case easing::Curve::Step:               return "No interpolation, a discrete jump from y0 to y1 when t is >= 0.5.";
        case easing::Curve::StepEnd:            return "No interpolation, a discrete jump from y0 to y1 when t is >= 1.0";
        case easing::Curve::Linear:             return "Linear interpolation also known as 'lerp'. Take a linear mix of y0 and y1 in exact proportions per t.";
        case easing::Curve::Cosine:             return "Use cosine function to smooth t before doing linear interpolation.";
        case easing::Curve::SmoothStep:         return "Use a polynomial function to smooth t before doing linear interpolation.";
        case easing::Curve::Acceleration:       return "Accelerate increase in y1 value when t approaches 1.0";
        case easing::Curve::Deceleration:       return "Decelerate increase in y1 value when t approaches 1.0";
        case easing::Curve::EaseInSine:         return "Gentle ease in using a sine curve. Starts slow, finishes at full speed.";
        case easing::Curve::EaseOutSine:        return "Gentle ease out using a sine curve. Starts at full speed, finishes slow.";
        case easing::Curve::EaseInOutSine:      return "Gentle ease in-out using a sine curve. Slow at both ends, fastest in the middle.";
        case easing::Curve::EaseInQuadratic:    return "Ease in using a quadratic (t^2) curve. Starts slow, accelerates.";
        case easing::Curve::EaseOutQuadratic:   return "Ease out using a quadratic curve. Decelerates into the end value.";
        case easing::Curve::EaseInOutQuadratic: return "Ease in-out using a quadratic curve. Slow at both ends, faster than sine in the middle.";
        case easing::Curve::EaseInCubic:        return "Ease in using a cubic (t^3) curve. Stronger acceleration than quadratic.";
        case easing::Curve::EaseOutCubic:       return "Ease out using a cubic curve. Stronger deceleration than quadratic.";
        case easing::Curve::EaseInOutCubic:     return "Ease in-out using a cubic curve. More pronounced slow/fast contrast than quadratic.";
        case easing::Curve::EaseInBack:         return "Ease in with a brief backward pull before accelerating forward (anticipation).";
        case easing::Curve::EaseOutBack:        return "Ease out with a slight overshoot past the target before settling (follow-through).";
        case easing::Curve::EaseInOutBack:      return "Ease in-out with backward pull at the start and overshoot at the end.";
        case easing::Curve::EaseInElastic:      return "Spring-like oscillation at the beginning before moving toward the target.";
        case easing::Curve::EaseOutElastic:     return "Spring-like oscillation around the target value at the end.";
        case easing::Curve::EaseInOutElastic:   return "Spring-like oscillation at both the start and end of the transition.";
        case easing::Curve::EaseInBounce:       return "Bouncing motion at the start, as if the value bounces off the origin.";
        case easing::Curve::EaseOutBounce:      return "Bouncing motion at the end, like a ball landing and bouncing to rest.";
        case easing::Curve::EaseInOutBounce:    return "Bouncing motion at both the start and end of the transition.";
    }
    BUG("No such easing curve");
    return "";
}

using namespace app;
QString table_name;
std::vector<LuaMemberDoc> g_method_docs;
std::unordered_map<QString, QString> g_table_docs;

void SetTable(const QString& name, const QString& doc = QString())
{
    g_table_docs[name] = doc;

    table_name = name;

    if (const auto i = name.indexOf("."); i != -1)
    {
        const auto& parent_table = name.mid(0, i);
        const auto& child_table = name.mid(i+1);
        LuaMemberDoc doc;
        doc.type  = LuaMemberType::Table;
        doc.table = parent_table;
        doc.name  = child_table;
        doc.desc  = app::toString("Nested table '%1'", child_table);
        g_method_docs.push_back(doc);
    }
}

void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    g_method_docs.push_back(std::move(doc));
}

void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc,
               const QString& arg0_type, const QString& arg0_name)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    doc.args.push_back({arg0_name,  arg0_type});
    g_method_docs.push_back(std::move(doc));
}
void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc,
               const QString& arg0_type, const QString& arg0_name,
               const QString& arg1_type, const QString& arg1_name)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    doc.args.push_back({arg0_name,  arg0_type});
    doc.args.push_back({arg1_name,  arg1_type});
    g_method_docs.push_back(std::move(doc));
}
void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc,
               const QString& arg0_type, const QString& arg0_name,
               const QString& arg1_type, const QString& arg1_name,
               const QString& arg2_type, const QString& arg2_name)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    doc.args.push_back({arg0_name,  arg0_type});
    doc.args.push_back({arg1_name,  arg1_type});
    doc.args.push_back({arg2_name,  arg2_type});
    g_method_docs.push_back(std::move(doc));
}

void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc,
               const QString& arg0_type, const QString& arg0_name,
               const QString& arg1_type, const QString& arg1_name,
               const QString& arg2_type, const QString& arg2_name,
               const QString& arg3_type, const QString& arg3_name)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    doc.args.push_back({arg0_name,  arg0_type});
    doc.args.push_back({arg1_name,  arg1_type});
    doc.args.push_back({arg2_name,  arg2_type});
    doc.args.push_back({arg3_name,  arg3_type});
    g_method_docs.push_back(std::move(doc));
}
void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc,
               const QString& arg0_type, const QString& arg0_name,
               const QString& arg1_type, const QString& arg1_name,
               const QString& arg2_type, const QString& arg2_name,
               const QString& arg3_type, const QString& arg3_name,
               const QString& arg4_type, const QString& arg4_name)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    doc.args.push_back({arg0_name,  arg0_type});
    doc.args.push_back({arg1_name,  arg1_type});
    doc.args.push_back({arg2_name,  arg2_type});
    doc.args.push_back({arg3_name,  arg3_type});
    doc.args.push_back({arg4_name,  arg4_type});
    g_method_docs.push_back(std::move(doc));
}
void AddMethod(LuaMemberType type, const QString& ret, const QString& name, const QString& desc,
               const QString& arg0_type, const QString& arg0_name,
               const QString& arg1_type, const QString& arg1_name,
               const QString& arg2_type, const QString& arg2_name,
               const QString& arg3_type, const QString& arg3_name,
               const QString& arg4_type, const QString& arg4_name,
               const QString& arg5_type, const QString& arg5_name)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    doc.args.push_back({arg0_name,  arg0_type});
    doc.args.push_back({arg1_name,  arg1_type});
    doc.args.push_back({arg2_name,  arg2_type});
    doc.args.push_back({arg3_name,  arg3_type});
    doc.args.push_back({arg4_name,  arg4_type});
    doc.args.push_back({arg5_name,  arg5_type});
    g_method_docs.push_back(std::move(doc));
}

void AddProperty(LuaMemberType type, const QString& ret, const QString& name, const QString& desc)
{
    LuaMemberDoc doc;
    doc.type  = type;
    doc.table = table_name;
    doc.ret   = ret;
    doc.name  = name;
    doc.desc  = desc;
    g_method_docs.push_back(std::move(doc));
}

} // namespace

#define DOC_TABLE(name) SetTable(name)
#define DOC_TABLE2(name, doc) SetTable(name, doc)
#define DOC_METHOD_0(ret, name, desc) AddMethod(LuaMemberType::Method, ret, name, desc)
#define DOC_METHOD_1(ret, name, desc, a0type, a0name) AddMethod(LuaMemberType::Method, ret, name, desc, a0type, a0name)
#define DOC_METHOD_2(ret, name, desc, a0type, a0name, a1type, a1name) AddMethod(LuaMemberType::Method, ret, name, desc, a0type, a0name, a1type, a1name)
#define DOC_METHOD_3(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name) AddMethod(LuaMemberType::Method, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name)
#define DOC_METHOD_4(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name) AddMethod(LuaMemberType::Method, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name)
#define DOC_METHOD_5(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name, a4type, a4name) AddMethod(LuaMemberType::Method, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name, a4type, a4name)
#define DOC_METHOD_6(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name, a4type, a4name, a5type, a5name) AddMethod(LuaMemberType::Method, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name, a4type, a4name, a5type, a5name)

#define DOC_META_METHOD_0(ret, name, desc) AddMethod(LuaMemberType::MetaMethod, ret, name, desc)
#define DOC_META_METHOD_1(ret, name, desc, a0type, a0name) AddMethod(LuaMemberType::MetaMethod, ret, name, desc, a0type, a0name)
#define DOC_META_METHOD_2(ret, name, desc, a0type, a0name, a1type, a1name) AddMethod(LuaMemberType::MetaMethod, ret, name, desc, a0type, a0name, a1type, a1name)
#define DOC_META_METHOD_3(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name) AddMethod(LuaMemberType::MetaMethod, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name)
#define DOC_META_METHOD_4(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name) AddMethod(LuaMemberType::MetaMethod, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name)

#define DOC_FUNCTION_0(ret, name, desc) AddMethod(LuaMemberType::Function, ret, name, desc)
#define DOC_FUNCTION_1(ret, name, desc, a0type, a0name) AddMethod(LuaMemberType::Function, ret, name, desc, a0type, a0name)
#define DOC_FUNCTION_2(ret, name, desc, a0type, a0name, a1type, a1name) AddMethod(LuaMemberType::Function, ret, name, desc, a0type, a0name, a1type, a1name)
#define DOC_FUNCTION_3(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name) AddMethod(LuaMemberType::Function, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name)
#define DOC_FUNCTION_4(ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name) AddMethod(LuaMemberType::Function, ret, name, desc, a0type, a0name, a1type, a1name, a2type, a2name, a3type, a3name)

#define DOC_TABLE_PROPERTY(type, name, desc) AddProperty(LuaMemberType::TableProperty, type, name, desc)
#define DOC_OBJECT_PROPERTY(type, name, desc) AddProperty(LuaMemberType::ObjectProperty, type, name, desc)


namespace app
{

void InitLuaDoc()
{
    static bool done = false;
    if (done == true) return;

    // global objects
    DOC_TABLE2("_G", "Lua's built-in global data table.");
    DOC_TABLE_PROPERTY("game.Audio", "Audio", "Global audio engine instance.");
    DOC_TABLE_PROPERTY("game.Physics", "Physics", "Global physics engine instance.");
    DOC_TABLE_PROPERTY("game.ClassLibrary", "ClassLib", "Global class library instance.");
    DOC_TABLE_PROPERTY("game.KeyValueStore", "State", "Global key-value store instance.");
    DOC_TABLE_PROPERTY("game.Engine", "Game", "Global game engine instance.");
    DOC_TABLE_PROPERTY("game.Scene", "Scene", "Global scene instance or nil if no scene is being played.");
    DOC_FUNCTION_3("...", "CallMethod", "Call a method on an entity, scene or UI with variable arguments.",
                   "game.Entity|game.Scene|uik.Window", "object", "string", "method", "...", "...");
    DOC_TABLE_PROPERTY("unsigned", "SurfaceWidth", "Current rendering surface width in pixels.");
    DOC_TABLE_PROPERTY("unsigned", "SurfaceHeight", "Current rendering surface height in pixels.");
    DOC_TABLE_PROPERTY("unsigned", "Frame", "Currently running frame number. Starts at zero, can wrap over.");
    DOC_TABLE_PROPERTY("bool", "PreviewMode", "True when doing a preview of an entity, scene or UI.");
    DOC_TABLE_PROPERTY("bool", "EditingMode", "True when live edits to game content are enabled.");

    // Lua built-in functions.
    DOC_FUNCTION_2("void", "assert", "Raises an error if the value of its argument arg is false (i.e., nil or false); otherwise, returns all its arguments. "
                                   "In case of error, message is the error object; when absent, it defaults to \"assertion failed!\" string",
                 "bool|object", "arg", "object", "message = \"assertion failed\"");
    DOC_FUNCTION_2("void", "error", "Raises an error with message as the error object. This function never returns. <br>"
                                  "Usually, error adds some information about the error position at the beginning of the message, "
                                  "if the message is a string. The level argument specifies how to get the error position.<br>"
                                  "With level 1 (the default), the error position is where the error function was called. "
                                  "Level 2 points the error to where the function that called error was called; and so on.<br>"
                                  "Passing a level 0 avoids the addition of error position information to the message.",
                                  "string", "message", "int", "level");
    DOC_FUNCTION_1("string", "tostring", "Receives a value of any type and converts it to a string in a human-readable format.", "object", "v");
    DOC_FUNCTION_2("void", "warn", "Emits a warning with a message composed by the concatenation of all its arguments (which should be strings).",
                   "string", "msg", "string", "...");
    DOC_FUNCTION_1("void", "print", "Receives any number of arguments and prints their values to stdout, converting each argument to a string following the same rules of tostring. ",
                   "...", "...");
    DOC_TABLE_PROPERTY("string", "_VERSION", "The Lua version number.");

    DOC_TABLE("gfx");
    DOC_TABLE("gfx.MaterialClass");
    DOC_FUNCTION_0("string", "GetName", "Get the material class name.");
    DOC_FUNCTION_0("string", "GetId", "Get the material class ID.");

    DOC_TABLE("gfx.Material");

    DOC_TABLE("util");
    DOC_FUNCTION_1("int", "signum", "Find the sign of the number. Returns -1 if the value is negative, zero if the value is zero or 1 if the value is positive.",
                   "int|float", "value");
    DOC_FUNCTION_2("glm.vec2", "ScaleVector", "Scale the vector so that it has the required magnitude without changing direction.",
                   "glm.vec2", "vector", "float", "magnitude");
    DOC_FUNCTION_3("glm.vec2", "FindImpulse", "Find the required impulse in order to change the current velocity of an object to target velocity.",
                                              "glm.vec2", "current_velocity", "glm.vec2", "target_velocity", "float", "mass");
    DOC_FUNCTION_3("bool", "DistanceIsLess", "Check whether the distance between two points is less than the maximum.",
                   "glm.vec2|base.FPoint", "a", "glm.vec2|base.FPoint", "b", "float", "maximum");
    DOC_FUNCTION_3("bool", "DistanceIsLessOrEqual", "Check whether the distance between two points is less or equal to maximum",
                   "glm.vec2|base.FPoint", "a", "glm.vec2|base.FPoint", "b", "float", "maximum");
    DOC_FUNCTION_3("bool", "DistanceIsMore", "Check whether the distance between two points is more than the minimum.",
                   "glm.vec2|base.FPoint", "a", "glm.vec2|base.FPoint", "b", "float", "minimum");
    DOC_FUNCTION_3("bool", "DistanceIsMoreOrEqual", "Check whether the distance between two points is more or equal to minimum.",
                   "glm.vec2|base.FPoint", "a", "glm.vec2|base.FPoint", "b", "float", "minimum");
    DOC_FUNCTION_1("float", "GetRotationFromMatrix", "Get the rotational component from the given matrix.",
                 "glm.mat4", "matrix");
    DOC_FUNCTION_1("glm.vec2", "GetScaleFromMatrix", "Get the scale component from the given matrix.",
                 "glm.vec2", "matrix");
    DOC_FUNCTION_1("glm.vec2", "GetTranslationFromMatrix", "Get the translation component from the given matrix.",
                 "glm.vec2", "matrix");
    DOC_FUNCTION_2("glm.vec2", "RotateVectorAroundZ",  "Transform a vector through a rotation matrix based on the given angle in radians.",
                 "glm.vec2", "vector", "float", "angle");
    DOC_FUNCTION_1("glm.vec2", "FindVectorRotationAroundZ", "Find the angle of rotation for the given vector relative to the X basis vector.",
                                                            "Returns the angle in radians between [-Pi, Pi] "
                                                            "glm.vec2", "vector");

    DOC_FUNCTION_1("glm.vec2", "ToVec2", "glm.vec2 conversion helper", "base.FPoint", "point");
    DOC_FUNCTION_1("base.FPoint", "ToPoint", "base.FPoint conversion  helper", "glm.vec2", "vec2");

    DOC_FUNCTION_0("number", "GetSeconds", "Get elapsed time in fractional seconds since undefined epoch.");
    DOC_FUNCTION_0("unsigned", "GetMilliseconds", "Get elapsed time in milliseconds since undefined epoch.");

    DOC_FUNCTION_1("void", "RandomSeed", "Seed the random engine with the given seed value.<br>"
                                         "For any given seed the the generated pseudo random number sequence will always be same on every platform.<br>"
                                         "You can use this random number generation for game events etc. that always need to take place in the same order.<br>"
                                         "After having seeded the random engine call Random in order to get the next random number.",
                   "int", "seed");
    DOC_FUNCTION_2("int|float", "Random", "Generate a new pseudo random number between the given (inclusive) min/max values.<br>"
                                          "The random number generation is based on the seed used in RandomSeed.",
                 "int|float", "min", "int|float", "max");
    DOC_FUNCTION_2("int|flot", "rand", "Generate a new pseudo random number with arbitrary seed.<br>"
                                       "Do not use this random number generator if you need always the same sequence.",
                                       "int|float", "min", "int|float", "max");
    DOC_FUNCTION_2("string", "JoinPath", "Concatenate file system paths together.<br>"
                                       "No assumption is made regarding the validity of the paths.",
                 "string", "a", "string", "b");
    DOC_FUNCTION_1("bool", "FileExists", "Check whether the given file exists on the file system or not. <br>"
                                       "The given filename is expected to be UTF-8 encoded."
                                       "Returns true if the file exists otherwise false. ",
                 "string", "filename");
    DOC_FUNCTION_1("string", "RandomString", "Generate a random alpha numeric string of specified length.<br>"
                                           "Useful for things such as pseudo-unique identifiers.",
                 "unsigned", "length");
    DOC_FUNCTION_2("string", "FormatString", "Format a string with %1, %2,...%n placeholders with N variable arguments.<br>"
                                           "For example: FormatString('this is %1 that is %2', 123, 'foo') returns 'this is 123 that is foo'.<br>"
                                           "Any given index can be repeated multiple times.",
                 "string", "fmt", "bool|int|float|string|glm.vec2|glm.vec3|glm.vec4|base.Color4f|base.FSize|base.FRect|base.FPoint", "...");
    DOC_FUNCTION_2("string", "Join", "Concatenate and join the items in a string array together with a separator.",
                   "util.StringArrayInterface", "array", "string", "separator");

    DOC_TABLE("util.RandomEngine");
    DOC_METHOD_1("void", "RandomSeed", "Seed the random engine with the given seed value.<br>"
                                       "For any given seed the generated pseudo random number sequence will always be the same on every platform.",
                 "int", "seed");
    DOC_METHOD_2("int|float", "Random", "Generate a new pseudo random number between the given (inclusive) min/max values.<br>",
                 "int|float", "min", "int|float", "max");

    DOC_TABLE("util.FBox");
    DOC_METHOD_2("util.FBox", "new", "Construct a new object aligned FBox.",
                 "float", "width", "float", "height");
    DOC_METHOD_3("util.FBox", "new", "Construct a new object aligned FBox.",
                 "glm.mat4", "transform", "float", "width", "float", "height");
    DOC_METHOD_1("util.FBox", "new", "Construct a new object aligned FBox. Assumes width=1.0 and height=1.0.",
                 "glm.mat4", "transform");
    DOC_METHOD_0("float", "GetWidth", "Get the width of the box.");
    DOC_METHOD_0("float", "GetHeight", "Get the height of the box.");
    DOC_METHOD_0("float", "GetTopLeft", "Get the the top left corner position.");
    DOC_METHOD_0("float", "GetTopRight", "Get the top right corner position.");
    DOC_METHOD_0("float", "GetBotLeft", "Get the bottom left corner position.");
    DOC_METHOD_0("float", "GetBotRight", "Get the bottom right corner position.");
    DOC_METHOD_0("float", "GetCenter", "Get the position of the center of the box.");
    DOC_METHOD_0("glm.vec2", "GetSize", "Get the size of the box.");
    DOC_METHOD_0("float", "GetRotation", "Get the rotation of the box.");
    DOC_METHOD_1("void", "Transform", "Transform this box by the given transformation matrix.",
                 "glm.mat4", "matrix");
    DOC_METHOD_0("void", "Reset", "Reset the FBox to a unit box with 1.0 width and height.");
    DOC_METHOD_2("void", "Reset", "Reset the FBox to a box with the given with and height.",
                 "float", "width", "float", "height");

    DOC_TABLE("util.IntArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("int", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "int", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("int", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("int", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "int", "value");

    DOC_TABLE("util.ColorArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("base.Color4f", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "base.Color4f", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("base.Color4f", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("base.Color4f", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "base.Color4f", "value");

    DOC_TABLE("util.FloatArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("float", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "float", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("float", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("float", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "float", "value");

    DOC_TABLE("util.BoolArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("bool", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "bool", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("bool", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("bool", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "bool", "value");

    DOC_TABLE("util.StringArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("string", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "string", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("string", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("string", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "string", "value");

    DOC_TABLE("util.Vec2ArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("glm.vec2", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "glm.vec2", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("glm.vec2", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("glm.vec2", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "glm.vec2", "value");

    DOC_TABLE("util.Vec3ArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("glm.vec3", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "glm.vec3", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("glm.vec3", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("glm.vec3", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "glm.vec3", "value");

    DOC_TABLE("util.Vec4ArrayInterface");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("glm.vec4", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "glm.vec4", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("glm.vec4", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("glm.vec4", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "glm.vec4", "value");

    DOC_TABLE("util.MaterialRefArray");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the array is empty or not.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the array.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether the array is read only.");
    DOC_METHOD_1("glm.vec2", "GetItem", "Get an array item at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index");
    DOC_METHOD_2("void", "SetItem", "Set an array item to a new value at the given index. The index must be valid. The first item is at index 1.",
                 "unsigned", "index", "glm.vec2", "value");
    DOC_METHOD_0("void", "PopBack", "Pop the last item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("void", "PopFront", "Pop the first item off of the array. If the array is empty nothing is done.");
    DOC_METHOD_0("glm.vec2", "First", "Get the first item in the array. The array must not be empty.");
    DOC_METHOD_0("glm.vec2", "Last", "Get the last item in the array. The array must not be empty.");
    DOC_METHOD_1("void", "PushBack", "Push back (append) a new item at the end of the array.", "glm.vec2", "value");

    DOC_TABLE("base");
    DOC_FUNCTION_1("void", "debug", "Print a debug message in the application log.",
                 "string", "message");
    DOC_FUNCTION_1("void", "warn", "Print a warning message in the application log.",
                 "string", "message");
    DOC_FUNCTION_1("void", "error", "Print an error message in the application log.",
                 "string", "message");
    DOC_FUNCTION_1("void", "info", "Print an information message in the application log.",
                 "string", "message");
    DOC_FUNCTION_3("float|int", "clamp", "Clamp a value to a min/max range.",
                   "float|int", "min", "float|int", "max", "float|int", "value");
    DOC_FUNCTION_3("float|int", "wrap", "Wrap a value from min to max and from max to min.",
                   "float|int", "min", "float|int", "max", "float|int", "value");

    DOC_TABLE("easing");
    DOC_METHOD_2("float", "ease", "Adjust the value of t based on the easing curve.",
                                    "float", "t", "easing.Curves", "curve");
    DOC_METHOD_2("float", "ease", "Adjust the value of t based on the easing curve.",
                 "float", "t", "string", "curve");
    DOC_TABLE("easing.Curves");
    for (const auto& value : magic_enum::enum_values<easing::Curve>())
    {
        const std::string name(magic_enum::enum_name(value));
        DOC_TABLE_PROPERTY("int", QString::fromStdString(name), DescribeCurve(value));
    }

    DOC_TABLE("trace");
    DOC_FUNCTION_1("void", "marker", "Set a marker message in the application trace.",
                 "string", "message");

    DOC_FUNCTION_2("void", "marker", "Set a marker message in the application trace in the given trace entry.<br>"
                                   "The given trace entry index MUST BE VALID.<br>"
                                   "Do not call this function unless you know what you're doing.<br>"
                                   "For a safer alternative use the overload without index.",
                 "string", "message", "unsigned", "index");
    DOC_FUNCTION_1("void", "marker", "Set a marker message in the application trace in the current trace entry.<br>",
                   "string", "message");

    DOC_FUNCTION_2("void", "comment", "Set a comment message in the application trace in the given trace entry.<br>"
                                     "The given trace entry index MUST BE VALID.<br>"
                                     "Do not call this function unless you know what you're doing.<br>"
                                     "For a safer alternative use the overload without index.",
                   "string", "message", "unsigned", "index");
    DOC_FUNCTION_1("void", "comment", "Set a comment message in the application trace in the current trace entry.<br>",
                   "string", "message");

    DOC_FUNCTION_1("unsigned", "enter", "Enter a new tracing scope for measuring time spent inside the scope.<br>"
                                 "You must manually call trace.leave with index that you received from this call. "
                                 "Not doing so will likely crash the application. ",
                 "string", "scope_name");
    DOC_FUNCTION_2("unsigned", "enter", "Enter a new tracing scope for measuring time spent inside the scope.<br>"
                                        "You must manually call trace.leave with index that you received from this call. "
                                        "Not doing so will likely crash the application. ",
                   "string", "scope_name", "string", "comment");
    DOC_FUNCTION_1("void", "leave", "Leave a tracing scope that was entered previously.<br>"
                                  "The index must be from a previous call to trace.enter.",
                 "unsigned", "index");
    DOC_FUNCTION_1("void", "event", "Record an instantaneous trace event.", "string", "name");

    DOC_TABLE("base.FRect");
    DOC_METHOD_0("base.FRect", "new", "Construct a new axis aligned rectangle without any size.");
    DOC_METHOD_4("base.FRect", "new", "Construct a new axis aligned rectangle.",
                 "float", "x", "float", "y", "float", "width", "float", "height");
    DOC_METHOD_0("base.FRect", "Copy", "Create a copy of this object.");
    DOC_METHOD_0("float", "GetHeight", "Get the height of the rectangle.");
    DOC_METHOD_0("float", "GetWidth", "Get the width of the rectangle.");
    DOC_METHOD_0("float", "GetX", "Get the X position of the rectangle.");
    DOC_METHOD_0("float", "GetY", "Get the Y position of the rectangle.");
    DOC_METHOD_1("void", "SetX", "Set a new X position for the rectangle.", "float", "x");
    DOC_METHOD_1("void", "SetY", "Set a new Y position for the rectangle.", "float", "y");
    DOC_METHOD_1("void", "SetWidth", "Set a new rectangle width.", "float", "width");
    DOC_METHOD_1("void", "SetHeight", "Set a new rectangle height.", "float", "height");
    DOC_METHOD_2("void", "Resize", "Resize the rectangle to new width and height.", "float", "width", "float", "height");
    DOC_METHOD_1("void", "Resize", "Resize the rectangle to new width and height.", "base.FSize|glm.vec2", "size");
    DOC_METHOD_2("void", "Grow", "Grow (or shrink) the dimensions of the rectangle.", "float", "dx", "float", "dy");
    DOC_METHOD_1("void", "Grow", "Grow (or shrink) the dimensions of the rectangle.", "base.FSize|glm.vec2", "delta");
    DOC_METHOD_2("void", "Move", "Move the rectangle to a new position.", "float", "x", "float", "y");
    DOC_METHOD_1("void", "Move", "Move the rectangle to a new position.", "base.FPoint|glm.vec2", "pos");
    DOC_METHOD_2("void", "Translate", "Translate (offset) the rectangle relative to the current position.", "float", "dx", "float", "dy");
    DOC_METHOD_1("void", "Translate", "Translate (offset) the rectangle relative to the current position.", "base.FPoint|glm.vec2", "translate");
    DOC_METHOD_0("bool", "IsEmpty", "Returns true if the rectangle is empty.<br>An empty rectangle has either zero width or height.");
    DOC_METHOD_2("bool", "TestPoint", "Test whether the given point is inside the rectangle or not.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("bool", "TestPoint", "Test whether the given point is inside the rectangle or not.",
                 "base.FPoint|glm.vec2", "point");
    DOC_METHOD_2("base.FPoint", "MapToGlobal", "Map a local point relative to the rect origin to a global point.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("base.FPoint", "MapToGlobal", "Map a local point relative to the rect origin to a global point.",
                 "base.FPoint|glm.vec2", "point");
    DOC_METHOD_2("base.FPoint", "MapToLocal", "Map a global point to a local point relative to the rect origin.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("base.FPoint", "MapToLocal", "Map a global point to a local point relative to the rect origin.",
                 "base.FPoint|glm.vec2", "point");
    DOC_METHOD_0("base.FRect, base.FRect, base.FRect, base.FRect", "GetQuadrants",
                 "Split the rectangle into 4 quadrants.<br>"
                 "The returned quadrants are top_left, bottom_left, top_right, bottom_right");
    DOC_METHOD_0("base.FPoint, base.FPoint, base.FPoint, base.FPoint", "GetCorners",
                 "Get the 4 corners of the rectangle.<br>"
                 "The corners are top_left, bottom_left, top_right, bottom_right");
    DOC_METHOD_0("base.FPoint", "GetCenter", "Get the center point of the rectangle.");
    DOC_FUNCTION_2("base.FRect", "Combine", "Create an union of the given rectangles.<br>"
                                            "If a is an empty rect then b is returned.<br>"
                                            "If b is an empty rect then a is returned.<br>",
                 "base.FRect", "a", "base.FRect", "b");
    DOC_FUNCTION_2("base.FRect", "Intersect", "Create an intersection of the given rectangles.<br>",
                 "base.FRect", "a", "base.FRect", "b");
    DOC_FUNCTION_2("bool", "TestIntersect", "Test whether the rectangles intersect.<br>"
                                            "If either rect is an empty rect then an empty rect is returned.",
                 "base.FRect", "a", "base.FRect", "b");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.",
                 "base.FRect", "rect");

    DOC_TABLE("base.FSize");
    DOC_METHOD_0("base.FSize", "new", "Construct a new size with zero width and height.");
    DOC_METHOD_2("base.FSize", "new", "Construct a new size with the given width and height.",
               "float", "width", "float", "height");
    DOC_METHOD_0("base.FSize", "Copy", "Create a copy of this object.");
    DOC_METHOD_0("float", "GetWidth", "Get the width of the size.");
    DOC_METHOD_0("float", "GetHeight", "Get the height of the size.");
    DOC_METHOD_0("bool", "IsZero", "Check whether the size is a zero size. A size is zero when it has no width or height.");
    DOC_META_METHOD_2("base.FSize", "operator *", "Lua multiplication meta method.", "base.FSize", "size", "float", "scalar");
    DOC_META_METHOD_2("base.FSize", "operator +", "Lua addition meta method.", "base.FSize", "lhs", "base.FSize", "rhs");
    DOC_META_METHOD_2("base.FSize", "operator -", "Lua subtraction meta method.", "base.FSize", "lhs", "base.FSize", "rhs");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.", "base.FSize", "size");

    DOC_TABLE("base.FPoint");
    DOC_METHOD_0("base.FPoint", "new", "Construct a new point with zero x, y position.");
    DOC_METHOD_2("base.FPoint", "new", "Construct a new point with the given x,y position.", "float", "x", "float", "y");
    DOC_METHOD_0("base.FPoint", "Copy", "Create a copy of this object.");
    DOC_METHOD_0("float", "GetX", "Get the x position.");
    DOC_METHOD_0("float", "GetY", "Get the y position.");
    DOC_METHOD_1("void", "SetX", "Set the x position.", "float", "x");
    DOC_METHOD_1("void", "SetY", "Set the y position.", "float", "x");
    DOC_META_METHOD_2("base.FPoint", "operator +", "Lua addition meta method.", "base.FPoint", "lhs", "base.FPoint", "rhs");
    DOC_META_METHOD_2("base.FPoint", "operator -", "Lua subtraction meta method.", "base.FPoint", "lhs", "base.FPoint", "rhs");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.", "base.FPoint", "point");
    DOC_FUNCTION_2("float", "Distance", "Compute the actual distance between two points.", "base.FPoint", "a", "base.FPoint", "b");
    DOC_FUNCTION_2("float", "SquareDistance", "Compute the square distance between two points. This function offers better performance when "
                                              "the actual distance is not needed but only a value that can be compared to other squared distances. "
                                              "This is sufficient when for example finding the object closest to any other object and the actual distance is irrelevant.",
                   "base.FPoint", "a", "base.FPoint", "b");

    DOC_TABLE("base.Colors");
    for (const auto& color : magic_enum::enum_values<base::Color>())
    {
        const std::string name(magic_enum::enum_name(color));
        DOC_TABLE_PROPERTY("int", QString::fromStdString(name), app::toString("Color value for '%1'.", name));
    }

    DOC_TABLE("base.Color4f");
    DOC_METHOD_0("base.Color4f", "new", "Construct a new color with default channel value.");
    DOC_METHOD_4("base.Color4f", "new", "Construct a new color with normalized float [0.0, 1.0] channel values.",
                 "float", "r", "float", "g", "float", "b", "float", "a");
    DOC_METHOD_4("base.Color4f", "new", "Construct a new color with int [0, 255] channel values.",
                 "int", "r", "int", "g", "int", "b", "int", "a");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.", "base.Color4f", "color");
    DOC_META_METHOD_2("base.Color4f", "operator *", "Lua multiplication meta method.", "base.Color4f", "color", "float", "scalar");
    DOC_META_METHOD_2("base.Color4f", "operator /", "Lua division meta method.", "base.Color4f", "color", "float", "scalar");
    DOC_METHOD_0("string", "ToHexStr", "Convert to a hexadecimal string in web notation. #RRGGBBAA");
    DOC_METHOD_0("base.Color4f", "Copy", "Create a copy of this object.");
    DOC_METHOD_0("float", "GetRed", "Get normalized red channel value.");
    DOC_METHOD_0("float", "GetGreen", "Get normalized green channel value.");
    DOC_METHOD_0("float", "GetBlue", "Get normalized blue channel value.");
    DOC_METHOD_0("float", "GetAlpha", "Get normalized alpha channel value.");
    DOC_METHOD_1("void", "SetRed", "Set normalized red channel value.", "float", "red");
    DOC_METHOD_1("void", "SetGreen", "Set normalized green channel value.", "float", "green");
    DOC_METHOD_1("void", "SetBlue", "Set normalized blue channel value.", "float", "blue");
    DOC_METHOD_1("void", "SetAlpha", "Set normalized alpha channel value.", "float", "alpha");
    DOC_METHOD_1("void", "SetColor", "Set color based on base.Colors color value.", "base.Colors", "color");
    DOC_METHOD_1("void", "SetColor", "Set color based on base.Colors color name.", "string", "color");
    DOC_METHOD_1("bool", "SetFromHex", "Set the color value based on a web style hexadecimal string."
                                       "Returns true if the string was valid or false on an invalid string.", "string", "hex");
    DOC_FUNCTION_1("base.Color4f", "FromEnum", "Construct a new color from base.Colors color value.", "base.Colors", "color");
    DOC_FUNCTION_1("base.Color4f", "FromEnum", "Construct a new color from base.Colors color name.", "string", "color");
    DOC_FUNCTION_1("base.Color4f", "FromHex", "Construct anew color object by parsing a  web style hexadecimal string, such as #ff0000ff."
                                              "Returns a nil object if the given string could not be parsed.", "string", "hex");

    DOC_TABLE("data.Reader");
    DOC_METHOD_1("bool, float", "ReadFloat", "Read a float value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, int", "ReadInt", "Read an int value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, bool", "ReadBool", "Read a bool value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, string", "ReadString", "Read a string value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, glm.vec2", "ReadVec2", "Read a glm.vec2 value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, glm.vec3", "ReadVec3", "Read a glm.vec3 value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, glm.vec4", "ReadVec4", "Read a glm.vec4 value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, base.FRect", "ReadFRect", "Read a base.FRect value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, base.FPoint", "ReadFPoint", "Read a base.FPoint value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, base.FSize", "ReadFSize", "Read a base.FSize value from the data chunk.", "string", "key");
    DOC_METHOD_1("bool, base.Color4f", "ReadColor4f", "Read a base.Color4f value from the data chunk.", "string", "key");
    DOC_METHOD_2("bool, float", "Read", "Read a float value from the data chunk.", "string", "key", "float", "default");
    DOC_METHOD_2("bool, int", "Read", "Read an int value from the data chunk.", "string", "key", "int", "default");
    DOC_METHOD_2("bool, bool", "Read", "Read a bool value from the data chunk.", "string", "key", "bool", "default");
    DOC_METHOD_2("bool, string", "Read", "Read a string value from the data chunk.", "string", "key", "string", "default");
    DOC_METHOD_2("bool, glm.vec2", "Read", "Read a glm.vec2 value from the data chunk.", "string", "key", "glm.vec2", "default");
    DOC_METHOD_2("bool, glm.vec3", "Read", "Read a glm.vec3 value from the data chunk.", "string", "key", "glm.vec3", "default");
    DOC_METHOD_2("bool, glm.vec4", "Read", "Read a glm.vec4 value from the data chunk.", "string", "key", "glm.vec4", "default");
    DOC_METHOD_2("bool, base.FRect", "Read", "Read a base.FRect value from the data chunk.", "string", "key", "base.FRect", "default");
    DOC_METHOD_2("bool, base.FPoint", "Read", "Read a base.FPoint value from the data chunk.", "string", "key", "base.FPoint", "default");
    DOC_METHOD_2("bool, base.FSize", "Read", "Read a base.FSize value from the data chunk.", "string", "key", "base.FSize", "default");
    DOC_METHOD_2("bool, base.Color4f", "Read", "Read a base.Color4f value from the data chunk.", "string", "key", "base.Color4f", "default");
    DOC_METHOD_1("bool", "HasValue", "Check whether the given key exists in the data chunk or not.","string", "key");
    DOC_METHOD_1("bool", "HasChunk", "Check whether a data chunk by the given key exists or not.","string", "key");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the data chunk is empty or not.<br>"
                                   "A data chunk is considered empty when it has no values or child data chunks.");
    DOC_METHOD_1("unsigned", "GetNumChunks", "Get the number of data chunks under the given key.","string", "key");
    DOC_METHOD_2("data.Reader", "GetReadChunk", "Get a read chunk at the given index under the given key.<br>"
                                                "Returns a new data reader object for that chunk.<br>"
                                                "Both key and index must be valid.",
                 "string", "key", "unsigned", "index");

    DOC_TABLE("data.Writer");
    DOC_METHOD_2("void", "Write", "Write a float value to the data chunk.", "string", "key", "float", "value");
    DOC_METHOD_2("void", "Write", "Write an int value to the data chunk.", "string", "key", "int", "value");
    DOC_METHOD_2("void", "Write", "Write a bool value to the data chunk.", "string", "key", "bool", "value");
    DOC_METHOD_2("void", "Write", "Write a string value to the data chunk.", "string", "key", "string", "value");
    DOC_METHOD_2("void", "Write", "Write a glm.vec2 value to the data chunk.", "string", "key", "glm.vec2", "value");
    DOC_METHOD_2("void", "Write", "Write a glm.vec3 value to the data chunk.", "string", "key", "glm.vec3", "value");
    DOC_METHOD_2("void", "Write", "Write a glm.vec4 value to the data chunk.", "string", "key", "glm.vec4", "value");
    DOC_METHOD_2("void", "Write", "Write a base.FRect value to the data chunk.", "string", "key", "base.FRect", "value");
    DOC_METHOD_2("void", "Write", "Write a base.FPoint value to the data chunk.", "string", "key", "base.FPoint", "value");
    DOC_METHOD_2("void", "Write", "Write a base.FSize value to the data chunk.", "string", "key", "base.FSize", "value");
    DOC_METHOD_2("void", "Write", "Write a base.Color4f value to the data chunk.", "string", "key", "base.Color4f", "value");
    DOC_METHOD_1("bool", "HasValue", "Check whether the given key exists in the data chunk or not.", "string", "key");
    DOC_METHOD_0("data.Writer", "NewWriteChunk", "Create a new writer object for a new data chunk.");
    DOC_METHOD_2("void", "AppendChunk", "Append the data chunk to a chunk array under the given key.",
                 "string", "key", "data.Writer", "chunk");
    DOC_METHOD_1("bool, string", "WriteFile", "Write the contents of this writer chunk to a file.<br>"
                                              "Returns true and an empty string on success or false and error string on error.",
                 "string", "file");

    DOC_TABLE("data.JsonObject");
    DOC_METHOD_0("data.JsonObject", "new", "Construct a new JsonObject.<br>"
                                           "A JsonObject is both a data.Reader and data.Writer so you can call all those methods on it.");
    DOC_METHOD_1("bool, string", "ParseString", "Try to parse the given JSON string.<br>"
                                                "Returns true and an empty string on success or false and error string on error.",
                 "string", "json");
    DOC_METHOD_0("string", "ToString", "Dump the contents of the JsonObject into a string.");

    DOC_TABLE("data");
    DOC_METHOD_1("data.JsonObject, string", "ParseJsonString", "Create a new JsonObject based on the JSON string.<br>"
                                                               "Returns a new JsonObject object and an empty string on success or nil and an error string on error.",
                 "string", "json");
    DOC_FUNCTION_2("data.JsonObject, string", "ParseJsonString", "Create a new JsonObject based on the JSON data buffer.<br>"
                                                                 "Returns a new JsonObject and an empty string on success or nil and an error string on error.",
                 "todo", "json_data", "size_t", "data_len");
    DOC_FUNCTION_2("bool, string", "WriteJsonFile", "Write the contents of the JsonObject into a file.<br>"
                                                    "Returns true and an empty string on success or false and error string on error.",
                 "data.JsonObject", "json", "string", "filename");
    DOC_FUNCTION_1("data.JsonObject, string", "ReadJsonFile", "Try to read the given JSON file. <br>"
                                                              "Returns new JsonObject object and en empty string on success or nil and error string on error.",
                 "string", "filename");
    DOC_FUNCTION_1("data.Writer", "CreateWriter", "Create a new data.Writer object based on the given format string.<br>"
                                                  "Format string can be one of the following: 'JSON'<br>"
                                                  "Returns nil on unsupported format.",
                 "string", "format");
    DOC_FUNCTION_2("bool, string", "WriteFile", "Dump the contents of the given Writer into a file.<br>"
                                                "Returns true and en empty string on success or false and an error string on error.",
                 "data.Writer", "data", "string", "filename");
    DOC_FUNCTION_1("data.Reader, string", "ReadFile", "Try to read the given file in some supported format.<br>"
                                                      "Currently supported formats: JSON.<br>"
                                                      "Returns a new data.Reader object and an empty string on success or nil and an error string on error.",
                 "string", "filename");

    DOC_TABLE("glm");
    DOC_FUNCTION_2("glm.vec2", "dot", "Compute the dot product between two vectors.", "glm.vec2", "a", "glm.vec2", "b");
    DOC_FUNCTION_2("glm.vec3", "dot", "Compute the dot product between two vectors.", "glm.vec3", "a", "glm.vec3", "b");
    DOC_FUNCTION_2("glm.vec4", "dot", "Compute the dot product between two vectors.", "glm.vec4", "a", "glm.vec4", "b");
    DOC_FUNCTION_1("float", "length", "Return the length (magnitude) of the vector.", "glm.vec2", "vec");
    DOC_FUNCTION_1("float", "length", "Return the length (magnitude) of the vector.", "glm.vec3", "vec");
    DOC_FUNCTION_1("float", "length", "Return the length (magnitude) of the vector.", "glm.vec4", "vec");
    DOC_FUNCTION_1("glm.vec2", "normalize", "Return a normalized copy of the vector.", "glm.vec2", "vec");
    DOC_FUNCTION_1("glm.vec3", "normalize", "Return a normalized copy of the vector.", "glm.vec3", "vec");
    DOC_FUNCTION_1("glm.vec4", "normalize", "Return a normalized copy of the vector.", "glm.vec4", "vec");

    DOC_TABLE("glm.mat4");
    DOC_FUNCTION_0("glm.vec2, glm.vec2, float", "decompose",
                   "Decompose the given 4x4 transformation matrix into components.<br>"
                   "Returns: <br>"
                   "a glm.vec2 with the translation coefficients.<br>"
                   "a glm.vec2 with the scale coefficients.<br>"
                   "a float with the rotation around Z axis in radians.");
    DOC_FUNCTION_0("glm.mat4", "inverse", "Compute the matrix inverse of the given transformation matrix."
                                          "Returns the inverse matrix.");

    DOC_TABLE("glm.vec2");
    DOC_METHOD_0("glm.vec2", "new", "Construct a new glm.vec2.");
    DOC_METHOD_2("glm.vec2", "new", "Construct a new glm.vec2.", "float", "x", "float", "y");
    DOC_META_METHOD_2("float", "operator []", "Lua index meta method.", "glm.vec2", "vec", "unsigned", "index");
    DOC_META_METHOD_2("glm.vec2", "operator +", "Lua addition meta method.", "glm.vec2", "a", "glm.vec2", "b");
    DOC_META_METHOD_2("glm.vec2", "operator -", "Lua subtraction meta method.", "glm.vec2", "a", "glm.vec2", "b");
    DOC_META_METHOD_2("glm.vec2", "operator *", "Lua multiplication meta method.", "glm.vec2|float", "a", "glm.vec2|float", "b");
    DOC_META_METHOD_2("glm.vec2", "operator /", "Lua division meta method.", "glm.vec2|float", "a", "glm.vec2|float", "b");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.", "glm.vec2", "vec");
    DOC_METHOD_0("float", "length", "Return length (magnitude) of the vector.");
    DOC_METHOD_0("glm.vec2", "normalize", "Return a normalized copy of the vector.");
    DOC_OBJECT_PROPERTY("float", "x", "X component of the vector 2.");
    DOC_OBJECT_PROPERTY("float", "y", "Y component of the vector 2.");
    DOC_METHOD_2("void", "mul_add", "Add a multiple of some vector to this vector in place.",
                 "glm.vec2", "vec", "float", "multiple");

    DOC_TABLE("glm.vec3");
    DOC_METHOD_0("glm.vec3", "new", "Construct a new glm.vec3.");
    DOC_METHOD_3("glm.vec3", "new", "Construct a new glm.vec3.", "float", "x", "float", "y", "float", "z");
    DOC_META_METHOD_2("float", "operator []", "Lua index meta method.", "glm.vec3", "vec", "unsigned", "index");
    DOC_META_METHOD_2("glm.vec3", "operator +", "Lua addition meta method.", "glm.vec3", "a", "glm.vec3", "b");
    DOC_META_METHOD_2("glm.vec3", "operator -", "Lua subtraction meta  method.", "glm.vec3", "a", "glm.vec3", "b");
    DOC_META_METHOD_2("glm.vec3", "operator *", "Lua multiplication meta method.", "glm.vec3|float", "a", "glm.vec3|float", "b");
    DOC_META_METHOD_2("glm.vec3", "operator /", "Lua division meta method.", "glm.vec3|float", "a", "glm.vec3|float", "b");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.", "glm.vec3", "vec");
    DOC_METHOD_0("float", "length", "Return length (magnitude) of the vector.");
    DOC_METHOD_0("glm.vec3", "normalize", "Return a normalized copy of the vector.");
    DOC_OBJECT_PROPERTY("float", "x", "X component of the vector 3.");
    DOC_OBJECT_PROPERTY("float", "y", "Y component of the vector 3.");
    DOC_OBJECT_PROPERTY("float", "z", "Z component of the vector 3.");
    DOC_METHOD_2("void", "mul_add", "Add a multiple of some vector to this vector in place.",
                 "glm.vec3", "vec", "float", "multiple");

    DOC_TABLE("glm.vec4");
    DOC_METHOD_0("glm.vec4", "new", "Construct a new glm.vec3.");
    DOC_METHOD_4("glm.vec4", "new", "Construct a new glm.vec3.", "float", "x", "float", "y", "float", "z", "float", "w");
    DOC_META_METHOD_2("float", "operator []", "Lua index meta method.", "glm.vec4", "vec", "unsigned", "index");
    DOC_META_METHOD_2("glm.vec4", "operator +", "Lua addition meta method.", "glm.vec4", "a", "glm.vec4", "b");
    DOC_META_METHOD_2("glm.vec4", "operator -", "Lua subtraction meta method.", "glm.vec4", "a", "glm.vec4", "b");
    DOC_META_METHOD_2("glm.vec4", "operator *", "Lua multiplication meta method.", "glm.vec4|float", "a", "glm.vec4|float", "b");
    DOC_META_METHOD_2("glm.vec4", "operator /", "Lua division meta method.", "glm.vec4|float", "b", "glm.vec4|float", "b");
    DOC_META_METHOD_1("string", "tostring", "Lua tostring meta method.", "glm.vec4", "vec");
    DOC_METHOD_0("float", "length", "Return length (magnitude) of the vector.");
    DOC_METHOD_0("glm.vec4", "normalize", "Return a normalized copy of the vector.");
    DOC_OBJECT_PROPERTY("float", "x", "X component of the vector 4.");
    DOC_OBJECT_PROPERTY("float", "y", "Y component of the vector 4.");
    DOC_OBJECT_PROPERTY("float", "z", "Z component of the vector 4.");
    DOC_OBJECT_PROPERTY("float", "w", "W component of the vector 4.");
    DOC_METHOD_2("void", "mul_add", "Add a multiple of some vector to this vector in place.",
                 "glm.vec4", "vec", "float", "multiple");

    DOC_TABLE("wdk");
    DOC_FUNCTION_1("string", "KeyStr", "Convert a key symbol to a named key string.", "wdk.Keys", "key");
    DOC_FUNCTION_1("string", "BtnStr", "Convert a mouse button to a named button string.", "wdk.Buttons", "button");
    DOC_FUNCTION_1("string", "ModStr", "Convert a modifier key symbol to a named modifier string.", "wdk.Mods", "modifier");
    DOC_FUNCTION_1("string", "ModBitStr", "Map keyboard key modifier bit set to a named modifier string.", "unsigned", "modifier_bits");
    DOC_FUNCTION_1("bool", "TestKeyDown", "Test whether the given keyboard key is currently down.<br>"
                                        "The key value is one of the symbolic keys in wdk.Keys. <br>"
                                        "This function is only available on desktop Windows and Linux. ",
                                        "wdk.Keys", "key");

    DOC_FUNCTION_2("bool", "TestMod", "Test whether the given modifier bit is set in the bitset of modifier keys.",
                 "unsigned", "modifier_bits", "wdk.Mods", "modifier");

    DOC_TABLE("wdk.Keys");
    for (const auto& key : magic_enum::enum_values<wdk::Keysym>())
    {
        const std::string name(magic_enum::enum_name(key));
        DOC_TABLE_PROPERTY("unsigned", QString::fromStdString(name), app::toString("Key value for '%1'.", name));
    }
    DOC_TABLE("wdk.Mods");
    for (const auto& mod : magic_enum::enum_values<wdk::Keymod>())
    {
        const std::string name(magic_enum::enum_name(mod));
        DOC_TABLE_PROPERTY("unsigned", QString::fromStdString(name), app::toString("Modifier value for '%1'.", name));
    }
    DOC_TABLE("wdk.Buttons");
    for (const auto& btn : magic_enum::enum_values<wdk::MouseButton>())
    {
        const std::string name(magic_enum::enum_name(btn));
        DOC_TABLE_PROPERTY("unsigned", QString::fromStdString(name), app::toString("Mouse button value for '%1'.", name));
    }
    DOC_TABLE("wdk.KeyBitSet");
    DOC_METHOD_0("wdk.KeyBitSet", "new", "Construct new key symbol bit set.");
    DOC_METHOD_2("void", "Set", "Set a key symbol bit on or off.", "unsigned", "key", "bool", "on");
    DOC_METHOD_1("bool", "Test", "Test whether a key symbol bit is on or off.", "unsigned", "key");
    DOC_METHOD_0("bool", "AnyBit", "Check whether any bit is set.");
    DOC_METHOD_0("void", "Clear", "Clear all bits.");
    DOC_META_METHOD_2("wdk.KeyBitSet", "operator &", "Lua bitwise and meta method.", "wdk.KeyBitSet", "lhs", "wdk.KeyBitSet", "rhs");
    DOC_META_METHOD_2("wdk.KeyBitSet", "operator &", "Lua bitwise and meta method.", "wdk.KeyBitSet", "bits", "unsigned", "key");
    DOC_META_METHOD_2("wdk.KeyBitSet", "operator |", "Lua bitwise or meta method.", "wdk.KeyBitSet", "lhs", "wdk.KeyBitSet", "rhs");
    DOC_META_METHOD_2("wdk.KeyBitSet", "operator |", "Lua bitwise or meta method.", "wdk.KeyBitSet", "bits", "unsigned", "key");

    DOC_TABLE("uik");
    DOC_TABLE("uik.Widget");
    DOC_METHOD_0("string", "GetId", "Get the widget ID.");
    DOC_METHOD_0("string", "GetName", "Get the widget name.");
    DOC_METHOD_0("size_t", "GetHash", "Get the widget hash value based on its contents.");
    DOC_METHOD_0("base.FSize", "GetSize", "Get the size of the widget.");
    DOC_METHOD_0("base.FPoint", "GetPosition", "Get the widget position relative to its parent.");
    DOC_METHOD_0("string", "GetType", "Get the dynamic name of the widget object type.");
    DOC_METHOD_1("void", "SetName", "Set the widget name.", "string", "name");
    DOC_METHOD_1("void", "SetSize", "Set the widget size.", "base.FSize", "size");
    DOC_METHOD_2("void", "SetSize", "Set the widget size.", "float", "width", "float", "height");
    DOC_METHOD_1("void", "SetPosition", "Set the widget position relative to its parent.", "base.FPoint", "position");
    DOC_METHOD_2("void", "SetPosition", "Set the widget position relative to its parent.", "float", "x", "float", "y");
    DOC_METHOD_1("bool", "TestFlag", "Test for a widget flag.", "string", "flag_name");
    DOC_METHOD_0("bool", "IsEnabled", "Check whether the widget is enabled or not.");
    DOC_METHOD_0("bool", "IsVisible", "Check whether the widget is visible or not.");
    DOC_METHOD_2("void", "Grow", "Grow the widget in size.", "float", "dw", "float", "dh");
    DOC_METHOD_2("void", "Translate", "Translate the widget relative to it's current position.", "float", "dx", "float", "dy");
    DOC_METHOD_1("void", "SetVisible", "Change widget visibility.", "bool", "visible");
    DOC_METHOD_1("void", "Enable", "Enable widget.", "bool", "enable");
    DOC_METHOD_2("void", "SetStyleProperty", "Set a painter specific styling property value on the widget.<br>"
                                             "These style properties take precedence over any other styling.",
                 "string", "key", "int|float|bool|string|base.Color4f", "value");
    DOC_METHOD_1("void", "DeleteStyleProperty", "Delete a specific styling property by the given key.",
                 "string", "key");
    DOC_METHOD_1("int|float|bool|string|base.Color4f", "GetStyleProperty", "Get a styling property by the given key.<br>"
                                                                           "Returns nil if no such property exists.",
                 "string", "key");
    DOC_METHOD_2("void", "SetStyleMaterial", "Set a painter specific material style property string.",
                 "string", "key", "string", "material_style_string");
    DOC_METHOD_1("void", "DeleteStyleMaterial", "Delete a styling material property by the given key.", "string", "key");
    DOC_METHOD_1("string", "GetStyleMaterial", "Get a material styling property by the given key.<br>"
                                               "Returns nil if no such material key exists.", "string", "key");
    DOC_METHOD_2("void", "SetColor", "Set a widget material by the given key to a solid color material.",
                 "string", "key", "base.Color4f", "color");
    DOC_METHOD_2("void", "SetMaterial", "Set a widget material to a material identified by its class ID or name.",
                 "string", "key", "string", "material");
    DOC_METHOD_5("void", "SetGradient", "Set a widget material to a color gradient material.",
                 "string", "key", "base.Color4f", "top_left", "base.Color4f", "top_right", "base.Color4f", "bottom_left", "base.Color4f", "bottom_right");

    DOC_METHOD_0("uik.Label", "AsLabel", "Cast the widget to Label. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.PushButton", "AsPushButton", "Cast the widget to PushButton. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.CheckBox", "AsCheckBox", "Cast the widget to CheckBox. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.GroupBox", "AsGroupBox", "Cast the widget to GroupBox. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.SpinBox", "AsSpinBox", "Cast the widget to SpinBox. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.ProgressBar", "AsProgressBar", "Cast the widget to ProgressBar. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.Form", "AsForm", "Cast the widget to Form. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.Slider", "AsSlider", "Cast the widget to Slider. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.RadioButton", "AsRadioButton", "Cast the widget to RadioButton. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.ScrollArea", "AsScrollArea", "Cast the widget to ScrollArea. Returns nil if the cast failed.");
    DOC_METHOD_0("uik.ShapeWidget", "AsShapeWidget", "Cast the widget to ShapeWidget. Returns nil if the cast failed.");
    DOC_TABLE("uik.Label");
    DOC_METHOD_0("string", "GetText", "Get the label text.");
    DOC_METHOD_1("void", "SetText", "Set the label text.", "string", "text");
    DOC_TABLE("uik.CheckBox");
    DOC_METHOD_0("string", "GetText", "Get the checkbox text.");
    DOC_METHOD_1("void", "SetText", "Set the checkbox text.", "string", "text");
    DOC_METHOD_0("bool", "IsChecked", "Check whether the checkbox is checked or not.");
    DOC_METHOD_1("void", "SetChecked", "Set the checkbox check value", "bool", "checked");
    DOC_TABLE("uik.GroupBox");
    DOC_METHOD_0("string", "GetText", "Get the groupbox text.");
    DOC_METHOD_1("void", "SetText", "Set the groupbox text.", "string", "text");
    DOC_TABLE("uik.PushButton");
    DOC_METHOD_0("string", "GetText", "Get the pushbutton text.");
    DOC_METHOD_1("void", "SetText", "Set the pushbutton text.", "string", "text");
    DOC_TABLE("uik.ProgressBar");
    DOC_METHOD_0("string", "GetText", "Get the progress bar text.");
    DOC_METHOD_1("void", "SetText", "Set the progress bar text.", "string", "text");
    DOC_METHOD_0("void", "ClearValue", "Clear progress bar progress value. <br>"
                                       "After this the progress bar has no progress value and will show a busy indicator instead.");
    DOC_METHOD_1("void", "SetValue", "Set the normalized progress bar progress value.", "float", "value");
    DOC_METHOD_0("bool", "HasValue", "Check whether progress bar currently has a progress value or not.");
    DOC_METHOD_0("float", "GetValue", "Get the current progress bar value if any. If no progress value is set then 0.0 is returned.");

    DOC_TABLE("uik.SpinBox");
    DOC_METHOD_1("void", "SetMin", "Set the minimum value allowed by the spin box.", "float", "min");
    DOC_METHOD_1("void", "SetMax", "Set the maximum value allowed by the spin box.", "float", "max");
    DOC_METHOD_1("void", "SetValue", "Set the current spin box value.", "float", "value");
    DOC_METHOD_0("float", "GetMin", "Get the minimum value allowed by the spin box.");
    DOC_METHOD_0("float", "GetMax", "Get the maximum value allowed by the spin box.");
    DOC_METHOD_0("float", "GetValue", "Get the current spin box value.");
    DOC_METHOD_0("float", "GetSingleStep", "Get the single step increment/decrement value.");
    DOC_METHOD_0("unsigned", "GetPrecision", "Get the precision value, i.e. how many decimals are shown.");

    DOC_TABLE("uik.Slider");
    DOC_METHOD_1("void", "SetValue", "Set the current (normalized) slider value.", "float", "value");
    DOC_METHOD_0("float", "GetValue", "Get the current (normalized) slider value.");
    DOC_TABLE("uik.RadioButton");
    DOC_METHOD_0("void", "Select", "Select this radio button in this radio button group.");
    DOC_METHOD_0("bool", "IsSelected", "Check whether this radio button is currently selected or not");
    DOC_METHOD_0("string", "GetText", "Get the radio button text.");
    DOC_METHOD_1("void", "SetText", "Set the radio button text.", "string", "text");
    DOC_TABLE("uik.ScrollArea");
    // no scroll area specific methods
    DOC_TABLE("uik.ShapeWidget");
    DOC_METHOD_1("void", "SetMaterialId", "Set the material based on material ID.", "string", "id");
    DOC_METHOD_1("void", "SetDrawableId", "Set the drawable based on drawable ID.", "string", "id");
    DOC_METHOD_1("void", "SetContentRotation", "Set the shape's rotation around Z axis in radians.", "float", "rotation");
    DOC_METHOD_1("void", "SetContentRotationCenter", "Set the normalized center point for content rotation. x=0.5, y=0.5 is the center point.",
                 "glm.vec2|base.FPoint", "point");
    DOC_METHOD_2("void", "SetContentRotationCenter", "Set the normalized center point for content rotation. x=0.5, y=0.5 is the center point.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "RotateContent", "Add some rotation in radians to the current content rotation", "float", "rotation");
    DOC_METHOD_0("float", "GetContentRotation", "Ge the current content rotation value in radians.");
    DOC_METHOD_0("string", "GetMaterialId", "Get the current material ID");
    DOC_METHOD_0("string", "GetDrawableId", "Get the current drawable ID.");

    DOC_TABLE("uik.Window");
    DOC_METHOD_0("string", "GetId", "Get the window ID.");
    DOC_METHOD_0("string", "GetName", "Get the window name.");
    DOC_METHOD_0("unsigned", "GetNumWidgets", "Get the number of widgets in the window.");
    DOC_METHOD_1("uik.Widget", "FindWidgetById", "Find a widget by the given Widget ID.<br>"
                                                 "The returned widget will already be downcast to the right widget type.<br>"
                                                 "Returns nil if there's no such widget.",
                 "string", "id");
    DOC_METHOD_1("uik.Widget", "FindWidgetByName", "Find a widget by the given Widget name.<br>"
                                                   "If there are multiple widgets by the same name it's unspecified which one will be returned.<br>"
                                                   "The returned widget will already be downcast to the right widget type.<br>"
                                                   "Returns nil if there's no such widget.",
                 "string", "name");
    DOC_METHOD_1("uik.Widget", "FindWidget", "Shorthand for FindWidgetByName", "string", "name");
    DOC_METHOD_1("uik.Widget", "FindWidgetParent", "Find the parent widget of the given widget.<br>"
                                                   "Returns nil if the widget is the root widget and doesn't have a parent."
                                                   "The returned widget will already be downcast to the right widget type.<br>",
                 "uik.Widget", "widget");
    DOC_METHOD_1("uik.Widget", "GetWidget", "Get a widget by the given index. The indexing is zero based and the index must be a valid index.<br>"
                                            "The returned widget will already be downcast to the right widget type.<br>",
                 "unsigned", "index");

    DOC_TABLE("uik.Action");
    DOC_TABLE_PROPERTY("string", "name", "Name of the widget that triggered the action.");
    DOC_TABLE_PROPERTY("string", "id", "ID of the widget that triggered the action.");
    DOC_TABLE_PROPERTY("string", "type", "Type of the action in question.");
    DOC_TABLE_PROPERTY("int|float|bool|string", "value", "The value associated with the action.");

    DOC_TABLE("game");
    DOC_TABLE_PROPERTY("glm.vec2", "X", "Unit length X vector. Defined as glm.vec2(1.0, 0.0)");
    DOC_TABLE_PROPERTY("glm.vec2", "Y", "Unit length Y vector. Defined as glm.vec2(0.0, 1.0)");
    DOC_TABLE_PROPERTY("string", "home", "Platform specific filesystem path to game's 'home' folder.<br>"
                                         "For example on Linux: /home/user/.GameStudio/<ID>");
    DOC_TABLE_PROPERTY("string", "name", "Name of the game. See the project settings for how to change the name.");
    DOC_TABLE_PROPERTY("string", "OS", "Name of the underlying operating system.<br>"
                                       "One of 'LINUX', 'WIN32' or 'WASM'");

    DOC_TABLE("game.Engine");
    DOC_METHOD_1("game.Scene", "Play", "Play a scene. Any previous scene is deleted and the new scene is started.<br>"
                                       "Returns a reference to the new scene for convenience.",
                 "game.SceneClass|string", "klass|name");

    // todo: resume/suspend
    DOC_METHOD_0("void", "EndPlay", "End the play of the current scene. Will invoke EndPlay callbacks and end game play cleanly.");
    DOC_METHOD_1("void", "Quit", "Quit the game by asking the host application to exit.", "int", "exit_code");
    DOC_METHOD_1("void", "Delay", "Insert a time delay into the engine request queue. <br>"
                                  "All the functions in the game.Engine interface are pushed into a queue and "
                                  "adding a delay will postpone the processing of all subsequent engine requests.<br>"
                                  "For example if Delay(2.0) OpenUI('MyUI') the UI will be opened after 2 seconds.",
                 "float", "seconds");
    DOC_METHOD_1("void", "GrabMouse", "Request the host application to enable/disable mouse grabbing.", "bool", "grab");
    DOC_METHOD_1("void", "ShowMouse", "Request the host application to show/hide the OS mouse cursor.", "bool", "show");
    DOC_METHOD_1("void", "ShowDebug", "Toggle debug messages on/off in the engine.", "bool", "show");
    DOC_METHOD_1("void", "SetFullScreen", "Request the host application to toggle full screen mode.", "bool", "full_screen");
    DOC_METHOD_1("void", "BlockKeyboard", "Toggle blocking keyboard events on/off.<br>"
                                          "When keyboard block is enabled the keyboard events coming from the OS are not processed, "
                                          "and none of the entity/scene keyboard handlers are called.<br>"
                                          "Note that this does not block low level keyboard polling such as wdk.TestKeyDown from working "
                                          "but only *event* based keyboard processing is affected.",
                 "bool", "block");
    DOC_METHOD_1("void", "BlockMouse", "Turn mouse blocking on or off.<br>"
                                       "When mouse block is enabled the mouse events coming from the OS are not processed "
                                       "and none of the entity/scene mouse event handlers are called.",
                 "bool", "block");
    DOC_METHOD_1("void", "EnableTracing", "Request to enable/disable application tracing.<br>"
                                          "Since tracing can be potentially enabled/disabled through this API call and also"
                                          "by the user via the (developer/debug) UI this actually only controls a global counter"
                                          "and only when every caller has turned the tracing off will the actual tracing stop.",
                 "bool", "enabled");
    DOC_METHOD_1("void", "EnableDebugDraw", "Request to enable / disable debug drawing.<br>"
                                            "Debug drawing is ultimately controlled by the combination of game state<br>"
                                            "and the state set by the user via any developer UI.<br>"
                                            "Debug drawing will be off when both states are off and on when either one is on.",
                                            "bool", "enabled");
    DOC_METHOD_1("void", "DebugPause", "Initiate a debug pause or leave previous debug pause.", "bool", "pause");
    DOC_METHOD_1("void", "DebugPrint", "Print a debug message in the game window.", "string", "message");
    DOC_METHOD_4("void", "DebugDrawCircle", "Draw a debug circle with the given radius around the center point in game space.",
                 "glm.vec2|base.FPoint", "center", "float", "radius", "base.Color4f", "color", "float", "line_width");
    DOC_METHOD_4("void", "DebugDrawLine", "Draw a debug line from point A to point B in game space.",
                 "glm.vec2|base.FPoint", "a", "glm.vec2|base.FPoint", "b", "base.Color4f", "color", "float", "line_width");
    DOC_METHOD_6("void", "DebugDrawLine", "Draw a debug line from point x0,y0 to x1,y1 in game space.",
                 "float", "x0", "float", "y0", "float", "x1", "float", "y1", "base.Color4f", "color", "float", "line_width");
    DOC_METHOD_4("void", "DebugDrawRect", "Draw a debug rect from top left corner to bottom right corner in game space.",
                 "glm.vec2|base.FPoint", "top_left", "glm.vec2|base.FPoint", "bottom_right", "base.Color4f", "color", "float", "line_width");
    DOC_METHOD_0("void", "DebugClear", "Clear all previous debug prints from the game window.");
    DOC_METHOD_1("uik.Window", "OpenUI", "Open a new uik.Window and place it on the top of the UI Window stack.<br>"
                                         "The window will remain open until CloseUI is called.<br>"
                                         "Returns a reference to the window that was opened so it's possible to use the "
                                         "returned window object to query for widgets etc. and set their initial values conveniently.",
                 "uik.Window|string", "window|name");
    DOC_METHOD_1("void", "CloseUI", "Request to close the topmost UI and pop it off of the window stack. <br>"
                                    "If there's no UI open when the request executes nothing is done.<br>"
                                    "This method is deprecated and should not be used. There's no conditional "
                                    "to check whether the close is a duplicate so it's easy to manipulate the UI"
                                    " stack incorrectly by adding superfluous close commands. A better alternative is "
                                    "to use CloseUI(ui, exit_code) which will filter out duplicate close requests."
                                    "The associated exit_code will be passed to any OnUIClose event handlers as the result value.",
                 "int", "exit_code");
    DOC_METHOD_2("void", "CloseUI", "Request to conditionally close the topmost UI if the UI name matches the given name.<br>"
                                    "If there's no UI open or if the UI's name does not match the name_filer then nothing is done.<br>"
                                    "The associated exit_code will be passed to any OnUIClose event handlers as the result value.",
                 "string", "name_filter", "int", "exit_code");
    DOC_METHOD_1("void", "PostEvent", "Post a GameEvent to all OnGameEvent handlers.", "game.GameEvent", "event");
    DOC_METHOD_1("void", "ShowDeveloperUI", "Show or hide the developer UI when supported by the host app/platform.", "bool", "show");
    DOC_METHOD_2("void", "EnableEffect", "Enable/disable a rendering effect. <br>Possible effects: 'Bloom'.",
                 "string", "name", "bool", "on_off");
    DOC_METHOD_1("void", "SetViewport", "Set the game's logical (in game units) viewport that covers the currently visible part of the game world.<br>"
                                        "The initial viewport is a viewport without any dimensions.",
                 "base.FRect", "viewport");
    DOC_METHOD_4("void", "SetViewport", "Set the game's logical (in game units) viewport that covers the currently visible part of the game world.<br>"
                                        "The initial viewport is a viewport without any dimensions.",
                 "float", "x", "float", "y", "float", "width", "float", "height");
    DOC_METHOD_2("void", "SetViewport", "Set the game's logical (in game units) viewport that covers the currently visible part of the game world.<br>"
                                        "The initial viewport is a viewport without any dimensions.<br>"
                                        "This function keeps the viewport at 0,0 and resizes it to the given width and height.",
                 "float", "width", "float", "height");
    DOC_METHOD_2("void", "SetCameraPosition", "Set the camera's game world position in game units.<br>"
                                      "Initially the camera is at 0.0, 0.0.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetCameraPosition", "Set the camera's game world position in game units.<br>"
                                      "Initially the camera is at 0.0, 0.0.",
                 "glm.vec2|base.FPoint", "position");
    DOC_METHOD_2("void", "TranslateCamera", "Apply a change to camera's game world position in game units.<br>"
                                              "Initially the camera is at 0.0, 0.0.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "TranslateCamera", "Apply a change to camera's game world position in game units.<br>"
                                              "Initially the camera is at 0.0, 0.0.",
                 "glm.vec2", "position");


    DOC_METHOD_0("uik.Window", "GetTopUI", "Get the topmost UI Window from the window stack. If no window is currently open then nil is returned.<br>");

    DOC_TABLE("game.ClassLibrary");
    DOC_METHOD_1("game.EntityClass", "FindEntityClassByName", "Find an entity class by name.<br>"
                                                              "Returns nil if no such class object could be found.","string", "name");
    DOC_METHOD_1("game.EntityClass", "FindEntityClass", "Shorthand for FindEntityClassByName", "string", "name");
    DOC_METHOD_1("game.EntityClass", "FindEntityClassById", "Find an entity class by class ID.<br>"
                                                            "Returns nil if no such class object could be found.","string", "id");
    DOC_METHOD_1("game.SceneClass", "FindSceneClassByName", "Find a scene class by name.<br>"
                                                            "Returns nil if no such class object could be found.","string", "name");
    DOC_METHOD_1("game.SceneClass", "FindSceneClass", "Shorthand for FindSceneClassByName", "string", "name");
    DOC_METHOD_1("game.SceneClass", "FindSceneClassById", "Find a scene class by class ID.<br>"
                                                          "Returns nil if no such class object could be found.","string", "id");
    DOC_METHOD_1("audio.GraphClass", "FindAudioGraphClassByName", "Find an audio graph class by name.<br>"
                                                            "Returns nil if no such class object could be found.","string", "name");
    DOC_METHOD_1("audio.GraphClass", "FindAudioGraphClass", "Shorthand for FindAudioGraphClassByName", "string", "name");
    DOC_METHOD_1("audio.GraphClass", "FindAudioGraphClassById", "Find an audio graph class by class ID.<br>"
                                                          "Returns nil if no such class object could be found.","string", "id");
    DOC_METHOD_1("uik.Window", "FindUIByName", "Find a UI Window by name.<br>"
                                               "Returns nil if no such window object could be found.","string", "name");
    DOC_METHOD_1("uik.Window", "FindUI", "Shorthand for FindUIByName", "string", "name");
    DOC_METHOD_1("uik.Window", "FindUIById", "Find a UI Window by ID.<br>"
                                               "Returns nil if no such window object could be found.","string", "id");

    DOC_TABLE2("game.DrawableCommand", "The drawable command type is used to send commands to the gfx drawable object associated "
                                       "with the game.Drawable inside the renderer.<br>"
                                       "It carries a command name and a variable number of arguments. You can use a DrawableCommand "
                                       "to for example send a command to a particle engine to emit some particles.");
    DOC_META_METHOD_0("...", "index", "Lua index meta method.");
    DOC_META_METHOD_0("...", "newindex", "Lua new index meta method.");
    DOC_OBJECT_PROPERTY("string", "name", "The name of the command.");

    DOC_TABLE2("game.LinearMover", "Simple node motion and animation.");
    DOC_METHOD_0("bool", "IsEnabled", "Check whether the transformer is enabled.");
    DOC_METHOD_0("glm.vec2", "GetLinearVelocity", "Get the current linear velocity (u/s) of motion.");
    DOC_METHOD_0("glm.vec2", "GetLinearAcceleration", "Get the current linear acceleration (u/s²) of motion.");
    DOC_METHOD_0("float", "GetAngularVelocity", "Get the current angular (rotation) velocity (rad/s).");
    DOC_METHOD_0("float", "GetAngularAcceleration", "Get the current angular (rotation) acceleration. (rad/s²).");
    DOC_METHOD_0("string", "GetIntegrator", "Get the integrator name. ");
    DOC_METHOD_1("void", "SetLinearVelocity", "Set the linear velocity.", "glm.vec2", "velocity");
    DOC_METHOD_1("void", "SetLinearAcceleration", "Set the linear velocity.", "glm.vec2", "velocity");
    DOC_METHOD_2("void", "SetLinearVelocity", "Set the linear velocity.", "float", "x", "float", "y");
    DOC_METHOD_2("void", "SetLinearAcceleration", "Set the linear velocity.", "float", "x", "float", "y");
    DOC_METHOD_1("void", "Enable", "Enable or disable the transformer.", "bool", "enable");
    DOC_METHOD_1("void", "SetRotateToDirection", "Enable automatic rotation to face the direction of travel.", "bool", "on_off");
    DOC_METHOD_0("bool", "GetRotateToDirection", "Check whether automatic rotation to face the direction of travel is on or off.");
    DOC_METHOD_1("void", "SetDirection", "Set a new direction while keeping the current speed.", "glm.vec2", "direction");
    DOC_METHOD_2("void", "SetDirection", "Set a new direction while keeping the current speed.", "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetLinearSpeed", "Set the new speed on the same direction as before. If the current velocity vector is a null vector nothing is done.",
        "float", "speed");

    DOC_TABLE2("game.SplineMover", "Move a node along a spline curve.");
    DOC_METHOD_0("bool", "IsEnabled", "Check whether the spline mover is enabled.");
    DOC_METHOD_1("void", "Enable", "Enable or disable the spline mover.", "bool", "enable");
    DOC_METHOD_0("float", "GetSpeed", "Get the current speed (u/s) of motion along the spline.");
    DOC_METHOD_0("float", "GetAcceleration", "Get the current acceleration (u/s²) of motion along the spline.");
    DOC_METHOD_1("void", "SetSpeed", "Set the current speed (u/s) of motion along the spline.", "float", "speed");
    DOC_METHOD_1("void", "SetAcceleration", "Set the current acceleration (u/s²) of motion along the spline.", "float", "acceleration");
    DOC_METHOD_0("float", "GetCurrentDirection", "Get the current direction of travel along the spline. 1.0 means towards the end and -1.0 towards the start.");
    DOC_METHOD_0("float", "GetCurrentDisplacement", "Get the current displacement (u) i.e. the distance travelled along the spline from its start.");
    DOC_METHOD_0("float", "GetPathLength", "Get the total length (u) of the spline path.");
    DOC_METHOD_0("bool", "IsComplete", "Check whether the mover has completed the path. Only applies to the 'Once' iteration mode.");

    DOC_TABLE("game.Drawable");
    DOC_METHOD_1("void", "Command", "Send a command to the gfx drawable in the renderer.", "string", "cmd_name");
    DOC_METHOD_2("void", "Command", "Send a command to the gfx drawable in the renderer.", "string", "cmd_name", "int|float|string", "cmd_arg");
    DOC_METHOD_2("void", "Command", "Send a command to the gfx drawable in the renderer.<br><br>"
                                    "my_drawable:Command('example', { arg = 123, other_arg = 321.0 })"
                                    "", "string", "cmd_name", "table", "cmd_ags");

    DOC_METHOD_1("void", "SetMaterialId", "Set drawable material to a material specified by its class ID.<br>"
                                          "Remember that you most likely also want to reset the material time, active texture map and clear any previous uniforms.",
                 "string", "id");
    DOC_METHOD_1("bool", "SetMaterial", "Set drawable material to a material specified by its name. If no such material exists no change is done."
                                        "Returns true on success or false on failure."
                                        "Remember that you most likely also want to reset the material time, active texture map and clear any previous uniforms.",
                 "string", "name");
    DOC_METHOD_1("bool", "SetMaterial", "Set drawable item material to a new material class. The class object must be a valid object.",
                 "gfx.MaterialClass", "material");
    DOC_METHOD_1("bool", "SetActiveTextureMap", "Set the currently active texture map on this drawable item's material to the one identified by its name."
                                                "If no such material map exists no change is done. Returns true on success or false on failure.",
                 "string", "name");
    DOC_METHOD_1("bool", "RunSpriteCycle", "Run a material map sprite cycle on the drawable item."
                                           "If no such sprite cycle (material map) exists nothing is done. Returns true on success or false on failure.",
                 "string", "name");
    DOC_METHOD_0("float", "GetSpriteCycleTime", "Get the current sprite cycle time if any. If there's no current sprite cycle returns 0.0.");
    DOC_METHOD_0("string", "GetSpriteCycleName", "Get the current sprite cycle name if any. If there's no current sprite cycle returns an empty string.");
    DOC_METHOD_0("bool", "HasSpriteCycle", "Returns whether the drawable has a current sprite cycle.");
    DOC_METHOD_0("string", "GetMaterialId", "Get the graphics subsystem material ID.");
    DOC_METHOD_0("string", "GetDrawableId", "Get the graphics subsystem drawable ID.");
    DOC_METHOD_0("int", "GetLayer", "Get the render layer index.");
    DOC_METHOD_0("float", "GetTimeScale", "Get the scaler value used to modify the drawable item time.");
    DOC_METHOD_1("void", "SetTimeScale", "Set the scaler value for scaling the drawable item time.", "float", "scaler");
    DOC_METHOD_1("bool", "TestFlag", "Test the drawable for a set flag.", "string", "flag");
    DOC_METHOD_2("void", "SetFlag", "Set a drawable flag.", "string", "flag", "bool", "on_off");
    DOC_METHOD_0("bool", "IsVisible", "Check whether the drawable is currently visible or not.");
    DOC_METHOD_1("void", "SetVisible", "Hide or show the drawable.", "bool", "visible");
    DOC_METHOD_2("void", "SetUniform", "Set a material parameter (shader uniform) value.<br>"
                                       "The parameter is identified by its uniform name in the material shader.<br>",
                 "string", "name", "float|int|base.Color4f|glm.vec2|glm.vec3|glm.vec4", "value");
    DOC_METHOD_1("float|int|base.Color4f|glm.vec2|glm.vec3|glm.vec4", "FindUniform",
                 "Find a material parameter (shader uniform) value by name.<br>"
                 "The parameter is identified by its uniform name in the material shader.<br>"
                 "Returns nil if no such uniform exists.",
                 "string", "name");
    DOC_METHOD_1("bool", "HasUniform", "Returns whether the given material parameter (shader uniform) exists.", "string", "name");
    DOC_METHOD_1("void", "DeleteUniform", "Delete the given material parameter (shader uniform) value.<br>"
                                          "After the value has been removed the parameter will use the default value defined in the material.",
                 "string", "name");
    DOC_METHOD_0("void", "ClearUniforms", "Clear all previously set uniforms from the drawable item.<br>"
                                          "You likely want to do this after having change the material ID.");
    DOC_METHOD_0("bool", "HasMaterialTimeAdjustment", "Check whether the drawable item has a pending material time adjustment.");
    DOC_METHOD_1("void", "AdjustMaterialTime", "Adjust the material time to the given value on the next renderer update.",
                 "float", "time");
    DOC_METHOD_0("float", "GetMaterialTime", "Get the current material time based on the renderer's material time for this drawable item.");

    DOC_TABLE2("game.RigidBodyJoint", "Connection between two rigid bodies");
    DOC_METHOD_0("string", "GetId", "Get the joint instance ID.");
    DOC_METHOD_0("string", "GetClassId", "Get the joint class ID.");
    DOC_METHOD_0("string", "GetName", "Get the joint name.");
    DOC_METHOD_0("string", "GetType", "Get the type of the joint. Possible types:<br>"
                                      "'Distance','Revolute', 'Prismatic', 'Weld', 'Pulley', 'Motor'");
    DOC_METHOD_0("game.EntityNode", "GetNodeA", "Get the 1st node (A) this joint is connected to.");
    DOC_METHOD_0("game.EntityNode", "GetNodeB", "Get the 2nd node (B) this joint is connected to.");
    DOC_METHOD_2("bool", "AdjustJoint",
                 "Change a joint setting. If the setting is valid it will take place on the next "
                 "iteration of the physics engine update and the function returns true.<br>"
                 "If the setting is not valid for the joint, false is returned.<br>"
                 "Joint settings per joint type: <br>"

                 "<b>Prismatic Joint:</b><br>"
                 "EnableMotor, bool, enable/disable the joint motor.<br>"
                 "EnableLimit, bool, enable/disable the joint limits.<br>"
                 "MotorTorque, float, set the maximum motor torque. Nm.<br>"
                 "MotorSpeed, float, set the maximum motor speed. M/s.<br><br>"

                 "<b>Revolute Joint:</b><br>"
                 "EnableMotor, bool, enable/disable the joint motor.<br>"
                 "EnableLimit, bool, enable/disable the joint limits.<br>"
                 "MotorTorque, float, set the maximum motor torque. Nm<br>"
                 "MotorSpeed, float, set the maximum motor speed. rad/s<br><br>"

                 "<b>Motor Joint:</b><br>"
                 "MotorTorque, float, set the maximum motor torque. Nm<br>"
                 "MotorForce, float, set the maximum motor force. N<br>"

                 "<b>Weld Joint:</b><br>"
                 "Stiffness, float, set the stiffness of the joint. Nm <br>"
                 "Damping, float, set the damping of the joint. Nm/s<br>"

                 "<b>Distance Joint:</b><br>"
                 "Stiffness, float, set the stiffness of the joint. N/m <br>"
                 "Damping, float, set the damping of the joint. N*s/m <br>"

    ,"string", "setting", "bool|float", "value");


    DOC_TABLE("game.RigidBody");
    DOC_METHOD_0("bool", "IsEnabled", "Check whether the body is enabled in the physics simulation or not.");
    DOC_METHOD_0("bool", "IsSensor", "Check whether the body is a sensor only body.");
    DOC_METHOD_0("bool", "IsBullet", "Check whether the body is a fast moving (bullet) body.");
    DOC_METHOD_0("bool", "CanSleep", "Check whether the body can sleep in the physics simulation or not.");
    DOC_METHOD_0("bool", "DiscardRotation", "Check whether the body discards any rotation or not.");
    DOC_METHOD_0("float", "GetFriction", "Get the friction value of the rigid body.");
    DOC_METHOD_0("float", "GetRestitution", "Get the restitution value of the rigid body.");
    DOC_METHOD_0("float", "GetAngularDamping", "Get the angular damping of the rigid body.");
    DOC_METHOD_0("float", "GetLinearDamping", "Get the linear damping of the rigid body.");
    DOC_METHOD_0("float", "GetDensity", "Get the density value of the rigid body.");
    DOC_METHOD_0("string", "GetPolygonShapeId", "Get the ID of the polygonal shape for the physics body.");
    DOC_METHOD_0("glm.vec2", "GetLinearVelocity", "Get the current linear velocity (m/s) of the rigid body.");
    DOC_METHOD_0("float", "GetAngularVelocity", "Get the current angular (rotational) velocity (rad/s) of the rigid body.");
    DOC_METHOD_1("void", "Enable", "Enable or disable the body in physics simulation.", "bool", "enabled");
    DOC_METHOD_1("void", "ApplyImpulse", "Apply linear impulse to the center of the body.<br>"
                                         "The impulse will be applied on the next iteration of the physics update.<br>"
                                         "Warning: This method will overwrite any previously set impulse! "
                                         "If you don't want this use AddImpulse to combine the impulses.",
                 "glm.vec2", "impulse");
    DOC_METHOD_2("void", "ApplyImpulse", "Apply linear impulse to the center of the body.<br>"
                                         "The impulse will be applied on the next iteration of the physics update.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "AddImpulse", "Add a new linear impulse to the center of the body.<br>"
                                       "Unlike ApplyImpulse this method will combine the impulse with any previous impulse "
                                       "thus letting the impulses to accumulate.",
                 "glm.vec2", "impulse");
    DOC_METHOD_2("void", "AddImpulse", "Add a new linear impulse to the center of the body.<br>"
                                       "Unlike ApplyImpulse this method will combine the impulse with any previous impulse "
                                       "thus letting the impulses to accumulate.",
                 "float", "x", "float", "y");
    DOC_METHOD_2("void", "ApplyForce", "Apply force to the center of the body.<br>"
                                       "The force will be applied on the next iteration of the physics update.<br"
                                       "Warning: This method will overwrite any previously set pending force!",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "ApplyForce", "Apply force to the center of the body.<br>"
                                       "The force will be applied on the next iteration of the physics update.<br"
                                       "Warning: This method will overwrite any previously set pending force!",
                 "glm.vec2", "force");
    DOC_METHOD_0("void", "ClearImpulse", "Clear any pending impulse set on the rigid body.");
    DOC_METHOD_0("bool", "HasPendingImpulse", "Check whether the rigid body has a any currently pending impulse.");
    DOC_METHOD_0("bool", "HasPendingLinearVelocityAdjustment", "Check whether the rigid body has any currently pending linear velocity adjustment.");
    DOC_METHOD_0("bool", "HasPendingAngularVelocityAdjustment", "Check whether the rigid body has any currently pending angular velocity adjustment.");
    DOC_METHOD_0("glm.vec2", "GetPendingImpulse", "Get the currently pending impulse. If no impulse is set then returns null vector (0.0, 0.0).");
    DOC_METHOD_0("glm.vec2", "GetPendingLinearVelocityAdjustment", "Get the currently pending linear velocity adjustment if any. "
                                                             "If no adjustment is set then returns the null vector (0.0, 0.0)");
    DOC_METHOD_0("float", "GetPendingAngularVelocityAdjustment", "Get the currently pending angular velocity adjustment if any. "
                                                                 "If no adjustment is set then return 0.0");

    DOC_METHOD_1("void", "AdjustLinearVelocity", "Set a value (m/s) to adjust the linear velocity of the the rigid body.<br>"
                                                 "The adjustment will be applied on the next iteration of the physics update",
                 "glm.vec2", "velocity");
    DOC_METHOD_2("void", "AdjustLinearVelocity", "Set a value (m/s) to adjust the linear velocity of the the rigid body.<br>"
                                                 "The adjustment will be applied on the next iteration of the physics update",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "AdjustAngularVelocity", "Set a value (rad/s) to adjust the rotational velocity of the rigid body.<br>"
                                                  "The adjustment will be applied on the next iteration of the physics update.",
                 "float", "velocity");
    DOC_METHOD_1("bool", "TestFlag", "Test rigid body for a set flag. Returns true if the flag is set, otherwise false.<br>"
                                     "Possible flags: 'Bullet', 'Sensor', 'Enabled', 'CanSleep', 'DiscardRotation'",
                 "string", "flag_name");
    DOC_METHOD_2("void", "SetFlag", "Set a rigid body flag. <br>"
                                    "Possible flags: 'Bullet', 'Sensor', 'Enabled', 'CanSleep', 'DiscardRotation'.",
                 "string", "flag_name",
                 "bool",  "on_off");
    DOC_METHOD_0("string", "GetSimulationType", "Get the type of the rigid body simulation.<br>"
                                                "Possible values: 'Static', 'Kinematic', 'Dynamic'");
    DOC_METHOD_0("string", "GetCollisionShapeType", "Get the rigid body collision shape.<br>"
                                                    "Possible values. 'Box', 'Circle', 'RightTriangle', 'IsoscelesTriangle', 'Trapezoid', 'Parallelogram', 'SemiCircle', 'Polygon'<br>"
                                                    "When the type is 'Polygon' you can get the shape's ID through GetPolygonShapeId.");
    DOC_METHOD_0("void", "ResetTransform", "Force the physics engine to reset the body's world transformation from the node transformation.<br>"
                                           "Essentially if you're moving the entity node yourself and want the physics engine to realize those changes then you need to call this "
                                           "method to let the physics engine know that someone else has messed with the node's world transform.");

    DOC_TABLE("game.BasicLight");
    DOC_METHOD_0("bool", "IsEnabled", "Check whether the light is enabled or not.");
    DOC_METHOD_1("void", "Enable", "Enable or disable the light.", "bool", "enable");
    DOC_METHOD_0("glm.vec3", "GetDirection", "Get the light direction that applies to spot and directional lights."
                                             "The direction vector is relative to the node. In order to transform the light"
                                             "direction to world coordinates you can use Scene.MapVectorFromEntityNode.");
    DOC_METHOD_0("glm.vec3", "GetTranslation", "Get the light's 3D translation relative to the entity node.");
    DOC_METHOD_0("base.Color4f", "GetAmbientColor", "Get the light's ambient color component.");
    DOC_METHOD_0("base.Color4f", "GetDiffuseColor", "Get the light's diffuse color component.");
    DOC_METHOD_0("base.Color4f", "GetSpecularColor", "Get the light's specular color component.");
    DOC_METHOD_0("float", "GetSpotHalfAngle", "Get spotlight's light cone's half angle. I.e. the angle formed between the "
                                              "direction vector and the light cone's upper or lower edge. The angle is measure in degrees.");
    DOC_METHOD_0("float", "GetConstantAttenuation", "Get the light's constant attenuation factor. ");
    DOC_METHOD_0("float", "GetLinearAttenuation", "Get the light's linear attenuation factor. Linear attenuation is the linear reduction of the light's "
                                                  "strength over distance from surface.");
    DOC_METHOD_0("float", "GetQuadraticAttenuation", "Get the light's quadratic attenuation factor. Quadratic attenuation is the quadratic reduction of the light's "
                                                     "strength over distance from surface.");
    DOC_METHOD_0("int", "GetLayer", "Get the entity layer assigned to the light.");
    DOC_METHOD_0("string", "GetType", "Get the light type. Possible types:<br>"
                                      "Ambient: Applies ambient light only.<br>"
                                      "Directional: Applies light that is infinitely far away with all rays of the light parallel to each other.<br>"
                                      "Point: Applies local point light that radiates light evenly in all directions and attenuates over distance.<br>"
                                      "Spot: Applies local light that has a light bean in a cone shape that attenuates over distance.");
    DOC_METHOD_1("void", "SetDirection", "Set the light's local direction vector relative to the entity node. If the vector is a null vector the results are undefined.", "glm.vec3", "direction");
    DOC_METHOD_1("void", "SetTranslation", "Set the light's 3D translation relative to the entity node.", "glm.vec3", "translation");
    DOC_METHOD_1("void", "SetAmbientColor", "Set the light's ambient color component.", "base.Color4f", "color");
    DOC_METHOD_1("void", "SetDiffuseColor", "Set the light's diffuse color component.", "base.Color4f", "color");
    DOC_METHOD_1("void", "SetSpecularColor", "Set the light's specular color component.", "base.Color4f", "color");
    DOC_METHOD_1("void", "SetSpotHalfAngle",
                 "Sets the spotlight's light cone half-angle in degrees. The valid range is [0.0, 180.0]. Applies only when the light type is 'Spot'.",
                 "float", "angle");

    DOC_METHOD_1("void", "SetConstantAttenuation",
                 "Sets the light's constant attenuation factor. The value must be >= 1.0. Applies only when the light type is 'Spot' or 'Point'.",
                 "float", "attenuation");

    DOC_METHOD_1("void", "SetLinearAttenuation",
                 "Sets the light's linear attenuation factor. The value must be >= 0.0. Applies only when the light type is 'Spot' or 'Point'.",
                 "float", "attenuation");

    DOC_METHOD_1("void", "SetQuadraticAttenuation",
                 "Sets the light's quadratic attenuation factor. The value must be >= 0.0. Applies only when the light type is 'Spot' or 'Point'.",
                 "float", "attenuation");

    DOC_TABLE("game.TextItem");
    DOC_METHOD_0("string", "GetText", "Get the current UTF-8 encoded text.");
    DOC_METHOD_0("base.Color4f", "GetColor", "Get the current text color.");
    DOC_METHOD_0("int", "GetLayer", "Get the render layer index.");
    DOC_METHOD_0("string", "GetFontName", "Get the (encoded) name of the font used to render the text. E.g., &quot;app://fonts/font.otf&quot;");
    DOC_METHOD_0("int", "GetFontSize", "Get the size of the pixel font size used to render the text.");
    DOC_METHOD_0("float", "GetLineHeight", "Get the fractional line height scaler value used to advance the text rasterizer from one line to another.");
    DOC_METHOD_1("void", "SetText", "Set a new UTF-8 encoded text to be displayed.<br>"
                                    "If the item has 'StaticContent' flag set this will have no effect.",
                 "string", "text");
    DOC_METHOD_1("void", "SetColor", "Set the new color for rendering the text.<br>"
                                     "If the item has 'StaticContent' flag set this will have no effect.",
                 "base.Color4f", "color");
    DOC_METHOD_0("bool", "TestFlag", "Test text item for a set flag. Returns true if the flag is set, otherwise false.<br>"
                                     "Possible flags: 'VisibleInGame', 'BlinkText', 'UnderlineText', 'StaticContent'");
    DOC_METHOD_2("void", "SetFlag", "Set a text item flag.<br>"
                                    "Possible flags: 'VisibleInGame', 'BlinkText', 'UnderlineText', 'StaticContent'",
                 "string", "flag_name","bool", "on_off");

    DOC_TABLE("game.SpatialNode");
    DOC_METHOD_0("string", "GetShape", "Get the shape used for spatial indexing.<br>"
                                       "Possible values. 'AABB'");
    DOC_METHOD_0("bool", "IsEnabled", "Check whether the spatial node is enabled or not.<br>"
                                      "Nodes that are not enabled will not be indexed.");
    DOC_METHOD_1("void", "Enable", "Enable or disable spatial index.", "bool", "on_off");


    DOC_TABLE2("game.EntityNodeTransform", "Entity node transform data.");
    DOC_OBJECT_PROPERTY("glm.vec2", "translation", "Translation value relative to parent node.");
    DOC_OBJECT_PROPERTY("glm.vec2", "scale", "Scale factor that applies to this node and its descendants.");
    DOC_OBJECT_PROPERTY("glm.vec2", "size", "Node size in game units. Affects drawable items, rigid bodies, spatial nodes etc.");
    DOC_OBJECT_PROPERTY("float", "rotation", "Rotation around the Z axis in radians.");
    DOC_METHOD_1("void", "SetRotation", "Set a new rotation value in radians.", "float", "rotation");
    DOC_METHOD_1("void", "SetScale", "Set a new scale value.", "glm.vec2", "scale");
    DOC_METHOD_2("void", "SetScale", "Set a new scale value.", "float", "sx", "float", "sy");
    DOC_METHOD_1("void", "SetSize", "Set a new size value.", "glm.vec2", "size");
    DOC_METHOD_2("void", "SetSize", "Set a new size value", "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetTranslation", "Set a new translation value.", "glm.vec2", "translation");
    DOC_METHOD_2("void", "SetTranslation", "Set a new translation value.", "float", "x", "float", "y");
    DOC_METHOD_1("void", "Grow", "Apply a change in size.", "glm.vec2", "change");
    DOC_METHOD_2("void", "Grow", "Apply a change in size.", "float", "dx", "float", "dy");
    DOC_METHOD_2("void", "Translate", "Apply a change in translation.", "float", "dx", "float", "dy");
    DOC_METHOD_1("void", "Translate", "Apply a change in translation", "glm.vec2", "change");
    DOC_METHOD_1("void", "Rotate", "Apply a change in rotation in radians. ", "float", "r");
    DOC_METHOD_0("glm.vec2", "GetTranslation", "Get the translation relative to parent.");
    DOC_METHOD_0("glm.vec2", "GetSize", "Get the size value.");
    DOC_METHOD_0("glm.vec2", "GetScale", "Get the scaling factor values.");
    DOC_METHOD_0("float", "GetWidth", "Get the node's width.");
    DOC_METHOD_0("float", "GetHeight", "Get the node's height.");
    DOC_METHOD_0("float", "GetX", "Get the node's X position relative to parent.");
    DOC_METHOD_0("float", "GetY", "Get the node's Y position relative to parent.");

    DOC_TABLE2("game.EntityNodeData", "Generic entity node (meta) data.");
    DOC_METHOD_0("string", "GetName", "Get the node instance name.");
    DOC_METHOD_0("string", "GetId", "Get the node instance ID.");
    DOC_METHOD_0("game.Entity", "GetEntity", "Get the entity this node belongs to.");


    DOC_TABLE2("game.EntityNodeAllocator", "Entity node component allocator. One instance exists per each entity type.");
    DOC_METHOD_0("unsigned", "GetHighIndex", "Get the maximum valid index for accessing node components.<br>"
                                             "When iterating over the nodes' components this is the index to iterate to.<br>"
                                             "Example: <br>"
                                             "local hi = allocator:GetHighIndex()<br>"
                                             "for i = 0, hi do<br>"
                                             "  local transform = allocator:GetTransform(i)<br>"
                                             "  if transform ~= nil then<br>"
                                             "    ...<br>"
                                             "  end<br>"
                                             "end<br>");
    DOC_METHOD_1("game.EntityNodeTransform", "GetTransform", "Get the entity node transform component.<br>"
                                                             "Keep in mind that the returned object MAY BE nil.",
                 "unsigned", "index");
    DOC_METHOD_1("game.EntityNodeData", "GetNodeData", "Get the entity node data component. <br>"
                                                       "Keep in mind that the returned object MAY BE nil.",
                 "unsigned", "index");
    // todo: document the iterator approach once the perf problem is solved.


    DOC_TABLE("game.EntityNode");
    DOC_METHOD_0("string", "GetName", "Get the entity node's human readable instance name.");
    DOC_METHOD_0("string", "GetId", "Get the entity node instance ID.");
    DOC_METHOD_0("string", "GetTag", "Get the node's instance tag string.");
    DOC_METHOD_0("string", "GetClassName", "Get the entity node class name.");
    DOC_METHOD_0("string", "GetClassId", "Get the entity node class ID.");
    DOC_METHOD_0("string", "GetClassTag", "Get the entity node class tag string.");
    DOC_METHOD_0("glm.vec2", "GetTranslation", "Get the node's translation relative to its parent.");
    DOC_METHOD_0("glm.vec2", "GetSize", "Get the node's size. Remember that this might not be the same as the node's world size "
                                        "because there might be a scaling transform at some point.");
    DOC_METHOD_0("glm.vec2", "GetScale", "Get the node's scaling factor that applies to this node and all of its children.");
    DOC_METHOD_0("float", "GetRotation", "Get the node's rotation relative to its parent.");
    DOC_METHOD_0("bool", "HasRigidBody", "Checks whether the node has a rigid body.");
    DOC_METHOD_0("bool", "HasTextItem", "Checks whether the node has a text item.");
    DOC_METHOD_0("bool", "HasDrawable", "Checks whether the node has a drawable item.");
    DOC_METHOD_0("bool", "HasSpatialNode", "Checks whether the node has a spatial indexing node.");
    DOC_METHOD_0("bool", "HasBasicLight", "Checks whether the node has a basic light attachment.");
    DOC_METHOD_0("game.BasicLight", "GetBasicLight", "Get the node's basic light if any. Returns nil if node has no light.");
    DOC_METHOD_0("game.RigidBody", "GetRigidBody", "Get the node's rigid body item if any. Returns nil if node has no rigid body.");
    DOC_METHOD_0("game.TextItem", "GetTextItem", "Get the node's text item if any. Returns nil if node has no text item.");
    DOC_METHOD_0("game.Drawable", "GetDrawable", "Get the node's drawable item if any. Returns nil if node has no drawable item.");
    DOC_METHOD_0("game.SpatialNode", "GetSpatialNode", "Get the node's spatial node if any. Returns nil if node has no spatial node.");
    DOC_METHOD_0("game.LinearMover", "GetLinearMover", "Get the node's linear mover if any. Returns nil if node has no linear mover.");
    DOC_METHOD_0("game.SplineMover", "GetSplineMover", "Get the node's spline mover if any. Returns nil if node has no spline mover.");
    DOC_METHOD_0("game.Entity", "GetEntity", "Get the entity that owns this entity node.");
    DOC_METHOD_1("void", "SetScale", "Set the node's scaling factor that applies to this node and its children.", "glm.vec2", "scale");
    DOC_METHOD_2("void", "SetScale", "Set the node's scaling factor that applies to this node and its children.", "float", "sx", "float", "sy");
    DOC_METHOD_1("void", "SetSize", "Set the size that applies to this node.", "glm.vec2", "size");
    DOC_METHOD_2("void", "SetSize", "Set the size that applies to this node.", "float", "width", "float", "height");
    DOC_METHOD_1("void", "SetTranslation", "Set the node's translation relative to its parent.", "glm.vec2", "translation");
    DOC_METHOD_2("void", "SetTranslation", "Set the node's translation relative to its parent.", "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetName", "Set the node's instance name.", "string", "name");
    DOC_METHOD_1("void", "SetRotation", "Set the new rotation value in radians relative to the node's parent.", "float", "angle");
    DOC_METHOD_1("void", "Translate", "Translate the node relative to its current translation.", "glm.vec2", "delta");
    DOC_METHOD_2("void", "Translate", "Translate the node relative to its current translation.", "float", "dx", "float", "dy");
    DOC_METHOD_1("void", "Rotate", "Rotate the node in radians relative to its current rotation.", "float", "delta");
    DOC_METHOD_1("void", "Grow", "Grow the node in size by some amount.", "glm.vec2", "size");
    DOC_METHOD_2("void", "Grow", "Grow the node in size by some amount.", "float", "dx", "float", "dy");

    DOC_TABLE("game.EntityClass");
    DOC_METHOD_0("string", "GetId", "Get the entity class ID.");
    DOC_METHOD_0("string", "GetName", "Get the entity class name.");
    DOC_METHOD_0("string", "GetTag", "Get entity tag string.");
    DOC_METHOD_0("float", "GetLifetime", "Get the entity lifetime.");
    DOC_METHOD_0("bool|float|string|int|vec2", "index",
                 "Lua index meta method.<br>"
                 "The entity class's script variables are accessible as properties of the entity class object.<br>"
                 "For example a script variable named 'score' would be accessible as object.score.<br>");

    DOC_TABLE("game.AnimatorClass");
    DOC_METHOD_0("string", "GetName", "Get the animator class name.");
    DOC_METHOD_0("string", "GetId", "Get the animator class ID.");
    DOC_METHOD_0("string", "GetNodeId", "Get the entity node ID that the animator will apply on.");
    DOC_METHOD_0("float", "GetStartTime", "Get the animation time in seconds when the animator will start.");
    DOC_METHOD_0("float", "GetDuration", "Get the duration of the animator's operation in seconds.");
    DOC_METHOD_0("string", "GetType", "Get the type of animator. <br>"
                                      "One of: 'TransformAnimator', 'KinematicAnimator', 'PropertyAnimator', 'BooleanPropertyAnimator', 'MaterialAnimator'");
    DOC_TABLE("game.Animator");
    DOC_METHOD_0("string", "GetClassId", "Get the animator class ID.");
    DOC_METHOD_0("string", "GetName", "Get the animator class name.");
    DOC_METHOD_0("string", "GetNodeId", "Get the entity node ID that the animator will apply on.");
    DOC_METHOD_0("float", "GetStartTime", "Get the animation time in seconds when the animator will start.");
    DOC_METHOD_0("float", "GetDuration", "Get the duration of the animator's operation.");

    DOC_TABLE("game.TransformAnimator");
    DOC_METHOD_1("void", "SetEndPosition", "Set the ending position for animator movement.<br>"
                                           "This takes effect only when the animator is not static.",
                 "glm.vec2", "position");
    DOC_METHOD_2("void", "SetEndPosition", "Set the ending position for animator movement.<br>"
                                           "This takes effect only when the animator is not static.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetEndScale", "Set the ending scale for animator movement.<br>"
                                           "This takes effect only when the animator is not static.",
                 "glm.vec2", "scale");
    DOC_METHOD_2("void", "SetEndScale", "Set the ending scale for animator movement.<br>"
                                           "This takes effect only when the animator is not static.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetEndSize", "Set the ending size for animator movement.<br>"
                                        "This takes effect only when the animator is not static.",
                 "glm.vec2", "scale");
    DOC_METHOD_2("void", "SetEndSize", "Set the ending size for animator movement.<br>"
                                        "This takes effect only when the animator is not static.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("void", "SetEndRotation", "Set the ending rotation in radians for the animator movement.<br>"
                                           "This takes effect only when the animator is not static.",
                 "float", "angle");

    // todo:
    DOC_TABLE("game.BooleanPropertyAnimator");
    DOC_TABLE("game.PropertyAnimator");
    DOC_TABLE("game.KinematicAnimator");
    DOC_TABLE("game.MaterialAnimator");


    DOC_TABLE("game.EntityState");
    DOC_METHOD_0("string", "GetName", "Get the entity state name.");
    DOC_METHOD_0("string", "GetId", "Get the entity state ID.");

    DOC_TABLE("game.EntityStateController");
    DOC_METHOD_0("string", "GetName", "Get the controller name.");
    DOC_METHOD_0("string", "GetId", "Get the controller class ID.");
    DOC_METHOD_1("bool", "HasValue", "Check whether the controller has a value by the given name.", "string", "name");
    DOC_METHOD_2("void", "SetValue", "Set a controller value.",
                 "string", "name", "bool|int|float|string|glm.vec2", "value");
    DOC_METHOD_1("bool|int|float|string|glm.vec2", "FindValue", "Find a controller value if any. If no such value exists then return nil.",
                 "string", "name");
    DOC_METHOD_0("float", "GetTime", "Get the controller time. When the controller is not transitioning from one state to another the time "
                                     "measures the time spent in the current state. When a transition to another state is taking "
                                     "place the time measures the time spent in transition.");
    DOC_META_METHOD_0("...", "index", "Lua index meta method.");
    DOC_META_METHOD_0("...", "newindex", "Lua new index meta method.");
    DOC_METHOD_0("string", "GetState", "Get the controller state. 'InTransition' or 'InState'");
    DOC_METHOD_0("game.EntityState", "GetCurrentState", "Get the current state the controller is in. This is not available during "
                                                      "transitions but then you should use GetNextState and GetPrevState.");
    DOC_METHOD_0("game.EntityState", "GetNextState", "Get the next (target) state the controller is transitioning to. Only valid during transition.");
    DOC_METHOD_0("game.EntityState", "GetPrevState", "Get the previous (starting) state the controller started transitioning away from. Only valid during transition");
    DOC_METHOD_1("bool", "IsInState", "Check whether the controller is currently in the given state.",
                 "string", "name");
    DOC_METHOD_0("bool", "IsInState", "Check whether the controller is currently in any state (i.e. not in transition).");
    DOC_METHOD_2("bool", "IsInTransition", "Check whether the controller is currently transitioning from one specific state to another.",
                 "string", "from", "string", "to");
    DOC_METHOD_0("bool", "IsInTransition", "Check whether the controller is currently transitioning from one state to another.");
    DOC_METHOD_0("string", "GetStateName", "Get the name of the current state. If in transition an empty string is returned.");
    DOC_METHOD_0("void", "TriggerTransition", "Trigger evaluation whether any state transition should be taken.<br>"
                                              "When your entity state controller's state transition mode is 'OnTrigger' call this to trigger evaluation "
                                              "to see whether any state transition should take place.");
    DOC_METHOD_0("bool", "IsReceivingKeyboardEvents", "Check whether the controller is currently configured to receive keyboard events.");
    DOC_METHOD_0("bool", "IsReceivingMouseEvents", "Check whether the controller is currently configured to receive mouse events.");

    DOC_TABLE("game.Animation");
    DOC_METHOD_0("string", "GetName", "Get the animation class name.");
    DOC_METHOD_0("string", "GetId", "Get the animation class ID.");
    DOC_METHOD_0("float", "GetDuration", "Get the duration of the animation in seconds.");
    DOC_METHOD_0("float", "GetDelay", "Get the animation delay in seconds.");
    DOC_METHOD_0("bool", "IsLooping", "Check whether the animation is looping or not.");

    DOC_TABLE("game.Animation");
    DOC_METHOD_0("string", "GetClassName", "Get the animation class name.");
    DOC_METHOD_0("string", "GetClassId", "Get the animation class ID.");
    DOC_METHOD_0("bool", "IsComplete", "Check whether the animation has finished or not.");
    DOC_METHOD_0("bool", "IsLooping", "Check whether the animation is looping or not.");
    DOC_METHOD_1("void", "SetDelay", "Set the animation delay in seconds.", "float", "delay");
    DOC_METHOD_0("float", "GetDelay", "Get the animation delay in seconds.");
    DOC_METHOD_0("float", "GetCurrentTime", "Get the current animation time in seconds.");
    DOC_METHOD_0("float", "GetDuration", "Get the animation duration in seconds.");
    DOC_METHOD_0("game.AnimationClass", "GetClass", "Get the class object.");
    DOC_METHOD_1("game.Animator", "FindAnimatorById", "Find an animator by its class ID.<br>"
                                                      "Returns nil if no such animator could be found.<br>",
                 "string", "id");
    DOC_METHOD_1("game.Animator", "FindAnimatorByName", "Find an animator by its class name.<br>"
                                                        "Returns nil if no such animator could be found.<br>"
                                                        "In case multiple animator have the same name it's unspecified which one is returned.<br>",
                 "string", "name");
    DOC_METHOD_1("game.Animator", "FindAnimator", "Shorthand for FindAnimatorByName", "string", "name");

    DOC_TABLE("game.Entity");
    DOC_METHOD_0("bool|float|string|int|vec2", "index", "Lua index meta method.<br>"
                                                        "The entity's script variables are accessible as properties of the entity object.<br>"
                                                        "For example a script variable named 'score' would be accessible as object.score.<br>");
    DOC_METHOD_0("bool|float|string|int|vec2", "newindex", "Lua new index meta method.<br>"
                                                           "The entity's script variables are accessible as properties of the entity object.<br>"
                                                           "For example a script variable named 'score' would be accessible as object.score.<br>"
                                                           "Note that you cannot write to the variable if it is marked as 'Read Only'");
    DOC_METHOD_0("string", "GetName", "Get the entity's human readable name.");
    DOC_METHOD_0("string", "GetId", "Get entity instance ID.");
    DOC_METHOD_0("string", "GetClassName", "Get the entity class name.");
    DOC_METHOD_0("string", "GetClassId", "Get the entity class ID.");
    DOC_METHOD_0("string", "GetTag", "Get the entity tag string.");
    DOC_METHOD_0("unsigned", "GetNumNodes", "Get the number of entity nodes in this entity.");
    DOC_METHOD_0("float", "GetTime", "Get the entity's current accumulated (life) time.");
    DOC_METHOD_0("int" , "GetRenderLayer", "Get the entity's render layer in the scene rendering.");
    DOC_METHOD_1("void", "SetRenderLayer", "Set the entity's render layer in the scene rendering.", "int", "layer");
    DOC_METHOD_1("void", "SetTag", "Set entity tag string.", "string", "tag");
    DOC_METHOD_0("bool", "IsVisible", "Checks whether the entity is currently visible or not.");
    DOC_METHOD_0("bool", "IsAnimating", "Checks whether the entity is currently playing an animation or not.");
    DOC_METHOD_0("bool", "HasPendingAnimations", "Checks whether the entity has any pending (queued) animations.");
    DOC_METHOD_0("bool", "IsDying", "Checks whether the entity has been killed, I.e. someone called Die or KillEntity on it.");
    DOC_METHOD_0("bool", "HasExpired", "Checks whether the entity has expired, i.e. exceeded it's max lifetime.");
    DOC_METHOD_0("bool", "HasBeenKilled", "Checks whether the entity has been killed.<br>"
                                          "Entities that have been killed will be deleted from the scene at the end of this game loop.");
    DOC_METHOD_0("bool", "HasBeenSpawned", "Checks whether the entity has just been spawned and exists for the first iteration of the game loop.<br>"
                                           "This flag is only ever true on the first iteration of the game loop during the entity's lifetime.");
    DOC_METHOD_0("bool", "HasStateController", "Checks whether the entity has a state controller component or not.");
    DOC_METHOD_1("game.Animation", "GetAnimation", "Get a current entity animation."
                                                   "The indexing is 0 based and the index must be a valid index.",
                 "unsigned", "index");
    DOC_METHOD_0("unsigned", "GetNumAnimations", "Get the number of current animations.");
    DOC_METHOD_0("game.EntityStateController", "GetStateController", "Get the entity animator instance if any.");
    DOC_METHOD_0("game.Scene", "GetScene", "Get the current scene.");
    DOC_METHOD_1("game.EntityNode", "GetNode", "Get an entity node at the the given index. The indexing is 0 based and the index must be a valid index.",
                 "unsigned", "index");
    DOC_METHOD_1("game.EntityNode", "FindNode", "Find a node in the entity by its class name. Returns nil if no such node could be found.<br>"
                                                           "If multiple nodes have the same class name it's unspecified which one is returned.<br>",
                 "string", "name");
    DOC_METHOD_1("game.EntityNode", "FindNodeByClassName", "Find a node in the entity by its class name. Returns nil if no such node could be found.<br>"
                                                           "If multiple nodes have the same class name it's unspecified which one is returned.<br>",
                 "string", "name");
    DOC_METHOD_1("game.EntityNode", "FindNodeByClassId", "Find a node in the entity by class ID. Returns nil if no such node could be found.",
                 "string", "id");
    DOC_METHOD_1("game.EntityNode", "FindNodeByInstanceId", "Find a node in the entity by instance ID. Returns nil if no such node could be found.<br>",
                 "string", "id");
    DOC_METHOD_0("game.Animation", "PlayIdle", "Play the entity's idle animation (if any).<br>"
                                               "Returns nil if the entity doesn't have any idle animation or is already playing an animation.");
    DOC_METHOD_1("game.Animation", "QueueAnimation", "Queue an entity animation for playback as soon as the previous animations finish playing.<br>"
                                                     "This is a shorthand for 'QueueAnimationByName'.",
                                                     "string", "name");
    DOC_METHOD_1("game.Animation", "QueueAnimation", "Queue an animation object for playback as soon as the previous animations finish playing.<br>"
                                                     "The animation object, for example one created with 'CreateTranslationAnimation', is copied: "
                                                     "the entity plays and owns its own copy and your animation object stays yours. "
                                                     "You can change the animation object and queue it again.<br>"
                                                     "A queued animation starts from the position that the entity node has when the animation starts to play, "
                                                     "i.e. after the previous animations have finished.<br>"
                                                     "Returns the queued animation instance, owned by the entity. Don't keep it around, it's deleted after the animation has finished.",
                                                     "game.Animation", "animation");
    DOC_METHOD_1("game.Animation", "QueueAnimationByName", "Queue an entity animation for playback as soon as the previous animations finish playing.<br>"
                                                           "Returns the animation instance or nil if no animation could be found.",
                 "string", "name");

    DOC_METHOD_1("game.Animation", "PlayAnimation", "Play an entity animation by the given name if found. This is a shorthand for 'PlayAnimationByName'.<br>",
                 "string", "name");
    DOC_METHOD_1("game.Animation", "PlayAnimation", "Play an animation object immediately.<br>"
                                                    "The animation object, for example one created with 'CreateTranslationAnimation', is copied: "
                                                    "the entity plays and owns its own copy and your animation object stays yours. "
                                                    "You can change the animation object and play it again.<br>"
                                                    "The animation starts from the position that the entity node has at that moment, "
                                                    "also when another animation of the node is still playing.<br>"
                                                    "Returns the playing animation instance, owned by the entity. Don't keep it around, it's deleted after the animation has finished.",
                 "game.Animation", "animation");
    DOC_METHOD_6("game.Animation", "CreateTranslationAnimation", "Create a new animation that moves an entity node to a position.<br>"
                                                                 "The animation is not played. Play it with 'PlayAnimation' or queue it with 'QueueAnimation'. "
                                                                 "Those take a copy so the animation object can be changed and played again.<br>"
                                                                 "The animation always starts from the current position of the node when it starts to play.<br>"
                                                                 "The translation is the end position when the mode is 'Absolute' and the distance to move "
                                                                 "from the start position when the mode is 'Relative'. The position is the position of the node "
                                                                 "relative to its parent, the same position that 'EntityNode.SetTranslation' sets. "
                                                                 "The root node of an entity (node 0) is the position of the entity.<br>"
                                                                 "The curve is the name of an easing curve, see the values of 'easing.Curves', for example 'Linear' or 'EaseOutCubic'.<br>"
                                                                 "The mode is either 'Absolute' or 'Relative'.<br>"
                                                                 "The duration is the length of the movement in seconds, the shortest allowed duration is 0.01 seconds. "
                                                                 "The delay is the time in seconds that the animation waits before the movement starts.<br>"
                                                                 "Throws an error if the curve or the mode isn't a valid name. The node must be a valid node of this entity.<br>"
                                                                 "For example: local move = entity:CreateTranslationAnimation(entity:GetNode(0), glm.vec2:new(100.0, 50.0), 'EaseOutCubic', 'Absolute', 0.25, 0.0) "
                                                                 "followed by entity:PlayAnimation(move) moves the entity to (100, 50) in a quarter of a second.",
                 "game.EntityNode", "node", "vec2", "translation", "string", "curve", "string", "mode", "float", "duration", "float", "delay");
    DOC_METHOD_1("game.Animation", "PlayAnimationByName", "Play an animation by the given name if found.<br>"
                                                          "Any current animation is replaced by this new animation.<br>"
                                                          "Returns the animation instance or nil if no such animation could be found.",
                 "string", "name");
    DOC_METHOD_1("game.Animation", "PlayAnimationById", "Play an animation by the given ID.<br>"
                                                        "Any current animation is replaced by this new animation.<br>"
                                                        "Returns the animation instance or nil if no such animation could be found.",
                 "string", "id");
    DOC_METHOD_1("bool", "TestFlag", "Test entity flag.<br>"
                                     "Possible flags: 'VisibleInGame', 'LimitLifetime', 'KillAtLifetime', 'KillAtBoundary', 'TickEntity', 'UpdateEntity', 'WantsKeyEvents', 'WantsMouseEvents'",
                 "string", "flag_name");
    DOC_METHOD_2("void", "SetFlag", "Set entity flag. Possible flags: 'VisibleInGame', 'LimitLifetime', 'KillAtLifetime', 'KillAtBoundary', 'TickEntity', 'UpdateEntity', 'WantsKeyEvents', 'WantsMouseEvents'",
                 "string", "name", "bool", "on_off");
    DOC_METHOD_1("void", "SetVisible", "Set entity visibility flag.", "bool", "on_off");
    DOC_METHOD_0("void", "Die", "Schedule immediate entity death and have it removed from the scene.");
    DOC_METHOD_1("void", "DieLater", "Schedule future entity death after time in seconds elapses.", "float", "seconds");
    DOC_METHOD_0("bool", "HasScheduledDeath", "Check whether the entity has been told to die later.");
    DOC_METHOD_2("void", "SetTimer", "Set a named timer on the entity.<br>"
                                     "The timer's resolution is based on the game's update resolution configured in the project settings.<br>"
                                     "When the timer fires OnTimer entity callback is called and the provided value 'jitter' indicates the delta time "
                                     "between the ideal time and the actual time when he timer fired. A negative value indicates that the timer"
                                     "fired late.",
                 "string", "name", "float", "time");
    DOC_METHOD_3("void", "PostEvent", "Post an event to this entity.<br>"
                                      "The entity will be able to process this event in its OnEvent callback.",
                 "string", "message", "string", "sender", "bool|int|float|string|glm.vec2|glm.vec3|glm.vec4", "value");
    DOC_METHOD_1("void", "PostEvent", "Post an event to this entity.<br>"
                                      "The entity will be able to process this event in its OnEvent callback.",
                 "game.EntityEvent", "event");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVarById", "Find a script variable by ID. Returns nil if no such variable was found.", "string", "id");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVarByName", "Find a script variable byt name. Returns nil if no such variable was found.", "string", "name");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVar", "Shorthand for FindScriptVarByName", "string", "name");
    DOC_METHOD_2("game.EntityNodeList", "HitTest", "Perform a simplistic hit test to see which nodes boxes intersect with the given point.",
                 "float", "x", "float", "y");
    DOC_METHOD_1("game.EntityNodeList", "HitTest", "Perform a simplistic hit test to see which nodes boxes intersect with the given point.",
                 "glm.vec2|base.FPoint", "point");
    DOC_METHOD_1("bool", "EmitParticles", "Send a command to a drawable attached to the entity node to emit particles.<br>"
                                          "If the entity has no such node or the node has no drawable or the drawable is not a particle engine nothing is done.<br>"
                                          "The number of particles to emitted is controlled by the particle engine's emission parameter.<br>"
                                          "Returns false on error or true on success.",
                 "string", "emitter_node_name");
    DOC_METHOD_2("bool", "EmitParticles", "Send a command to a drawable attached to the entity node to emit particles.<br>"
                                          "If the entity has no such node or the node has no drawable or the drawable is not a particle engine nothing is done.<br>"
                                          "Count parameter can be used to control the number of particles to be emitted.<br>"
                                          "Returns false on error or true on success.",
                 "string", "emitter_node_name", "unsigned", "count");


    DOC_TABLE("game.EntityNodeList");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the list is an empty list or not.");
    DOC_METHOD_0("bool", "HasNext", "Check whether the list has a next item or not.");
    DOC_METHOD_0("bool", "Next", "Move to the next item (if any) in the list. <br>"
                                 "Returns true if there is a next item or false when there are no more items.");
    DOC_METHOD_0("void", "Begin", "(Re)start the iteration over the list. <br>"
                                  "The iteration is already started automatically when the list is created,<br>"
                                  "so this only needs to be called if restarting.");
    DOC_METHOD_0("game.EntityNode", "Get", "Get the current item at this point of iteration over the list.");
    DOC_METHOD_1("game.EntityNode", "GetAt", "Get an item at a given index. The indexing is zero based and the index must be a valid index.", "unsigned", "index");
    DOC_METHOD_0("game.EntityNode", "GetNext", "Get the current item and move on to the next item.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the list.");
    DOC_FUNCTION_2("game.EntityNodeList", "Join", "Join two lists together into a new list.",
                   "game.EntityNodeList", "first", "game.EntityNodeList", "second");
    DOC_METHOD_2("void", "ForEach", "Call a callback function one ach item in the list. Any optional argument is passed as-is to the callback.",
                 "function", "callback", "...", "...");
    DOC_METHOD_1("game.EntityNode", "Find", "Find an item in the list by invoking a predicate function on each item. <br>"
                                            "Your callback (predicate) should return true to indicate that the object has been found.<br>"
                                            "If there's no item in the list for which the predicate returns true 'Find' returns nil.",
                 "function", "predicate");

    DOC_TABLE("game.EntityEvent");
    DOC_OBJECT_PROPERTY("string", "message", "Free form message string.");
    DOC_OBJECT_PROPERTY("string", "sender", "Free form sender string.");
    DOC_OBJECT_PROPERTY("int|float|string|glm.vec2|glm.vec3|glm.vec4", "value", "Value associated with the event.");

    DOC_TABLE("game.EntityArgs");
    DOC_OBJECT_PROPERTY("game.EntityClass", "class", "The class object (type) of the entity.");
    DOC_OBJECT_PROPERTY("string", "id", "The instance ID of the entity.<br>"
                                        "The ID should be unique in the current scene across the entities and entity nodes.<br>"
                                        "If no ID is set (id is an empty string) one will be generated when the entity is spawned.");
    DOC_OBJECT_PROPERTY("string", "name", "The instance name of the entity.<br>"
                                          "Default is an empty string (no name).");
    DOC_OBJECT_PROPERTY("glm.vec2", "scale", "The scaling factor that will apply to all of the entity nodes.<br>"
                                      "Default is (1.0, 1.0).");
    DOC_OBJECT_PROPERTY("glm.vec2", "position", "The initial position of the entity in the scene.<br>"
                                         "Default is (0.0, 0.0)");
    DOC_OBJECT_PROPERTY("float", "rotation", "The initial rotation that will apply to the entity in the scene.<br>"
                                      "Default is 0.0 (i.e no rotation).");
    DOC_OBJECT_PROPERTY("bool", "logging", "Whether to enable life time related engine logs for this entity.<br>"
                                   "Default is true.");
    DOC_OBJECT_PROPERTY("int", "render_layer", "The scene render layer index for the entity.<br>"
                                               "Default is 0.");

    DOC_TABLE("game.SpatialQueryResultSet");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the result set is an empty set or not.");
    DOC_METHOD_0("bool", "HasNext", "Check whether the result set has a next item or not.");
    DOC_METHOD_0("bool", "Next", "Move to the next item (if any) in the result set. <br>"
                                 "Returns true if there is a next item or false when there are no more items.");
    DOC_METHOD_0("void", "Begin", "(Re)start the iteration over the result set. <br>"
                                  "The iteration is already started automatically when the query is created, "
                                  "so this only needs to be called if restarting.");
    DOC_METHOD_0("game.EntityNode", "Get", "Get the current item at this point of iteration over the result set.");
    DOC_METHOD_0("game.EntityNode", "GetNext", "Get the current item and move onto next item in the result set.");
    DOC_METHOD_1("game.EntityNode", "Find", "Find an entity node in the result set by invoking the specified Lua callback on each entity node in the set.<br>"
                                            "Your callback Lua function should return true to indicate the object having been found or false to indicate no match.<br>"
                                            "The found object is then returned from the Find function for convenience. In case nothing matched nil is returned.<br>"
                                            "The iteration of the of the result set is done from whatever is the current position and it stops when a match is found or"
                                            "when the iteration has reached the end.<br>",
                                            "function", "predicate");
    DOC_METHOD_1("void", "Filter", "Filter the result set by invoking the specified Lua callback on each entity node in the set.<br>"
                                   "The callback function should return true to keep the node in the set or false to have it removed.<br>"
                                   "This function always begins and ends the iteration at the beginning. I.e. the iteration is restarted both when "
                                   "starting and finishing the filtering.",
                 "function", "predicate");

    DOC_TABLE("game.ScriptVar");
    DOC_METHOD_0("bool|float|string|int|vec2", "GetValue", "Get the value of the script variable.");
    DOC_METHOD_0("string", "GetName", "Get the script variable name.");
    DOC_METHOD_0("string", "GetId", "Get the script variable ID.");
    DOC_METHOD_0("bool", "IsReadOnly", "Check whether this variable is read only or not.");
    DOC_METHOD_0("bool", "IsArray", "Check whether this variable is an array or not.");
    DOC_METHOD_0("bool", "IsPrivate", "Check whether this variable is private or not.");

    DOC_TABLE("game.SceneClass");
    DOC_METHOD_0("bool|float|string|int|vec2", "index", "Lua index meta method.<br>"
                                                        "The scene class's script variables are accessible as properties of the scene class object.<br>"
                                                        "For example a script variable named 'score' would be accessible as object.score.<br>");
    DOC_METHOD_0("string", "GetName", "Get the name of the class.");
    DOC_METHOD_0("string", "GetId", "Get the ID of the class.");
    DOC_METHOD_0("size_t", "GetNumScriptVars", "Get the number of script variables.");
    DOC_METHOD_1("game.ScriptVar", "GetScriptVar", "Get the script variable at the given index. The index must be valid.", "size_t", "index");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVarById", "Find a script variable by id. <br>"
                                                        "Returns nil if no such script variable could be found.",
                 "string", "id");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVarByName", "Find a script variable by name.<br>"
                                                          "Returns nil if no such script variable could be found.",
                 "string", "name");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVar", "Shorthand for FindScriptVarByName", "string", "name");
    DOC_METHOD_0("float|nil", "GetLeftBoundary", "Get the left boundary of the scene if any. If not set then nil is returned.");
    DOC_METHOD_0("float|nil", "GetRightBoundary", "Get the right boundary of the scene if any. If not set then nil is returned.");
    DOC_METHOD_0("float|nil", "GetTopBoundary", "Get the top boundary of the scene if any. If not set then nil is returned.");
    DOC_METHOD_0("float|nil", "GetBottomBoundary", "Get the bottom boundary of the scene if any. If not set then nil is returned.");

    DOC_TABLE("game.EntityList");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the list is an empty list or not.");
    DOC_METHOD_0("bool", "HasNext", "Check whether the list has a next item or not.");
    DOC_METHOD_0("bool", "Next", "Move to the next item (if any) in the list. <br>"
                                 "Returns true if there is a next item or false when there are no more items.");
    DOC_METHOD_0("void", "Begin", "(Re)start the iteration over the list. <br>"
                                  "The iteration is already started automatically when the list is created,<br>"
                                  "so this only needs to be called if restarting.");
    DOC_METHOD_0("game.Entity", "Get", "Get the current item at this point of iteration over the list.");
    DOC_METHOD_1("game.Entity", "GetAt", "Get an item at a given index. The indexing is zero based and the index must be a valid index.", "unsigned", "index");
    DOC_METHOD_0("game.Entity", "GetNext", "Get the current item and move on to the next item.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the list.");
    DOC_FUNCTION_2("game.EntityList", "Join", "Join two lists together into a new list.",
                   "game.EntityList", "first", "game.EntityList", "second");
    DOC_METHOD_2("void", "ForEach", "Call a callback function one ach item in the list. Any optional argument is passed as-is to the callback.",
                 "function", "callback", "...", "...");
    DOC_METHOD_1("game.Entity", "Find", "Find an item in the list by invoking a predicate function on each item. <br>"
                                        "Your callback (predicate) should return true to indicate that the object has been found.<br>"
                                        "If there's no item in the list for which the predicate returns true 'Find' returns nil.",
                 "function", "predicate");

    DOC_TABLE("game.MapLayer");
    DOC_METHOD_0("string", "GetClassName", "Get the map layer's class name.");
    DOC_METHOD_0("string", "GetClassId", "Get the map layer's class ID.");
    DOC_METHOD_0("unsigned", "GetWidth" ,"Get the width  of this layer in tiles. If the layer has a scaling factor the layer width may be different from the map width.");
    DOC_METHOD_0("unsigned", "GetHeight" ,"Get the width  of this layer in tiles. If the layer has a scaling factor the layer height may be different from the map height.");
    DOC_METHOD_0("float", "GetTileSizeScale", "Get the scaling factor for scaling the layer tiles to world units. I.e. the layer's tile width/height is the map tile width/height * scale.");

    DOC_TABLE("game.Map");
    DOC_METHOD_0("string", "GetClassName", "Get the map's class name.");
    DOC_METHOD_0("string", "GetClassId", "Get map's class ID.");
    DOC_METHOD_0("unsigned", "GetNumLayers", "Get the number of layers in the map.");
    DOC_METHOD_0("unsigned", "GetMapWidth", "Get the width of the map in tiles.");
    DOC_METHOD_0("unsigned", "GetMapHeight", "Get the height of the map in tiles.");
    DOC_METHOD_0("float", "GetTileWidth", "Get the width of the tile in units.");
    DOC_METHOD_0("float", "GetTileHeight", "Get the height of the tile in units.");
    DOC_METHOD_1("game.MapLayer", "GetLayer", "Get a map layer at the given index. The index must be valid.", "unsigned", "index");
    DOC_METHOD_1("game.MapLayer", "FindLayerByClassName", "Find a map layer by its class name.<br>"
                                                          "Returns nil if no such layer could be found.", "string", "name");
    DOC_METHOD_1("game.MapLayer", "FindLayer", "Shorthand for FindLayerByClassName", "string", "name");
    DOC_METHOD_1("game.MapLayer", "FindLayerByClassId", "Find a map layer by its class ID.<br>"
                                                        "Returns nil if no such layer could be found.", "string", "id");
    DOC_METHOD_2("number, number", "MapToTile", "Map a point on the tile layer plane to a tile (row, col) coordinate.<br>"
                                                "The result is *not* clamped, thus it's possible to produce negative values or row/col that would be out of bounds on tile grid.<br>"
                                                "Use ClampRowCol to clamp the coordinates to a valid range.",
                                                "game.MapLayer", "layer", "glm.vec2|base.FPoint", "point");
    DOC_METHOD_3("number, number", "MapToTile", "Map a point on the tile layer plane to a tile (row, col) coordinate.<br>"
                                                "The result is *not* clamped, thus it's possible to produce negative values or row/col that would be out of bounds on tile grid.<br>"
                                                "Use ClampRowCol to clamp the coordinates to a valid range.",
                 "game.MapLayer", "layer", "float", "x", "float", "y");
    DOC_METHOD_3("unsigned,unsigned", "ClampRowCol", "Clamp a row and a column to a valid range on the map layer.",
                                                     "game.MapLayer", "layer", "int", "row", "int", "col");
    DOC_METHOD_1("glm.vec2|base.FPoint", "MapPointFromView", "Map a point from the view plane to the map plane.",
                 "glm.vec2|base.FPoint", "point");
    DOC_METHOD_1("glm.vec2|base.FPoint", "MapPointToView", "Map a point from the map plane to view plane.",
                 "glm.vec2|base.FPoint", "point");
    DOC_METHOD_1("glm.vec2", "MapVectorFromView", "Map a direction vector from the view plane to the map plane.",
                 "glm.vec2", "vector");
    DOC_METHOD_1("glm.vec2", "MapVectorToView", "Map a direction vector from the map plane plane to view plane.",
                 "glm.vec2", "vector");


    DOC_TABLE("game.Scene");
    DOC_METHOD_0("bool|float|string|int|vec2", "index", "Lua index meta method.<br>"
                                                        "The scene's script variables are accessible as properties of the scene object.<br>"
                                                        "For example a script variable named 'score' would be accessible as object.score.");
    DOC_METHOD_0("bool|float|string|int|vec2", "newindex", "Lua new index meta method.<br>"
                                                           "The scene's script variables are accessible as properties of the scene object.<br>"
                                                           "For example a script variable named 'score' would be accessible as object.score.");
    DOC_METHOD_1("game.EntityList", "ListEntitiesByClassName", "List all entities of the given class identified by its class name", "string", "class");
    DOC_METHOD_1("game.EntityList", "ListEntitiesByTag", "List all entities that match the given tag string.", "string", "tag");
    DOC_METHOD_0("unsigned", "GetNumEntities", "Get the number of entities currently in the scene.");
    DOC_METHOD_1("game.Entity", "FindEntityByInstanceId", "Find an entity with the given instance ID.<br>"
                                                          "Returns nil if no such entity could be found.",
                 "string", "id");
    DOC_METHOD_1("game.Entity", "FindEntityByInstanceName", "Find an entity with the given instance name.<br>"
                                                            "Returns nil if no such entity could be found.<br>"
                                                            "In case of multiple entities with the same name the first one with a matching name is returned.",
                 "string", "name");
    DOC_METHOD_1("game.Entity", "FindEntity", "Find an entity with the given instance name.<br>"
                                              "Returns nil if no such entity could be found.<br>"
                                              "In case of multiple entities with the same name the first one with a matching name is returned.",
                 "string", "name");
    DOC_METHOD_1("game.Entity", "GetEntity", "Get an entity at the given index. The indexing is zero based and the index must be a valid index.", "unsigned", "index");
    DOC_METHOD_1("void", "KillEntity", "Flag an entity for removal from the scene. <br>"
                                       "Killing an entity doesn't not immediately remove it from the scene but will only "
                                       "set a flag that will indicate the new state of the entity. The entity will then continue to exist "
                                       "for one more iteration of the game loop until it's deleted at the end of this *next* iteration.<br>"
                                       "This two step design allows any engine subsystems (or game) to realize and react to entities being killed by looking at the kill flag state.",
                                       "game.Entity", "carcass");
    DOC_METHOD_2("game.Entity", "SpawnEntity", "Spawn a new entity in the scene.<br>"
                                               "Spawning a new entity doesn't immediately place the entity in the scene but will only add it to the list of "
                                               "entities to be spawned at the start of the next iteration of the game loop.<br>"
                                               "Then each entity that was just spawned will have their HasBeenSpawned flag on.<br>"
                                               "If link_to_root is true the entity is linked to the current scene's entity hierarchy.<br>"
                                               "If link_to_root is false the entity is not linked to the current scene's entity hierarchy and you should manually call LinkChild later.<br>"
                                               "This is a low level method of spawning and you're likely better off using another SpawnEntity instead which is more convenient to use.",
                 "game.EntityArgs", "args", "bool", "link_to_root = true");
    DOC_METHOD_1("game.Entity", "SpawnEntity", "Spawn a new entity in the scene with default arguments for everything.<br>",
                 "string", "klass_name");
    DOC_METHOD_2("game.Entity", "SpawnEntity", "Spawn a new entity into the scene.<br>"
                                               "Spawning a new entity doesn't immediately place the entity in the scene but will only add it to the list of "
                                               "entities to be spawned at the start of the next iteration of the game loop. "
                                               "After entities have been spawned they ill have their HasBeenSpawned flag on for a single iteration of the game loop.<br>"
                                               "Additionally 'BeginPlay' will be called on each spawned entity.<br><br>"
                                               "For performance reasons it's recommended to use 'async' spawning as much as possible.<br><br>"
                                               "If link is true the entity is linked to the current scene's entity hierarchy.<br>"
                                               "If link is false the entity is not linked to the current scene's entity hierarchy and you should manually call LinkChild later.<br>"
                                               "If async is true the entity is spawned in the background and there's no guarantee when it will be placed into the scene.<br>"
                                               "If async is true the return value will be nil instead of the new entity object.<br><br>"
                                               "See below for the contents of the 'args' table.<br><br>"
                                               "<table style=\"width=100%\">"
                                               "<tr><th>Name</th><th>Type</th><th>Comment</th><th>Default val</th></tr>"
                                               "<TR><TD>id</TD><TD>string</TD><TD>Entity instance ID. All instance IDs MUST BE UNIQUE.<br>"
                                               "It's recommended to leave this one empty and a unique ID will be generated on spawn.</TD><TD>''</TD></TR>"
                                               "<TR><TD>name</TD><TD>string</TD><TD>Entity instance name.</TD><TD>''</TD></TR>"
                                               "<TR><TD>sx</TD><TD>float</TD><TD>Entity root node scale factor for X axis.</TD><TD>1.0</TD></TR>"
                                               "<TR><TD>sy</TD><TD>float</TD><TD>Entity root node scale factor for y axis.</TD><TD>1.0</TD></TR>"
                                               "<TR><TD>x</TD><TD>float</TD><TD>Entity root node translation for X axis.</TD><TD>0.0</TD></TR>"
                                               "<TR><TD>y</TD><TD>float</TD><TD>Entity root node translation for y axis.</TD><TD>0.0</TD></TR>"
                                               "<TR><TD>r</TD><TD>float</TD><TD>Entity root node rotation in radians around the Z axis.</TD><TD>0.0</TD></TR>"
                                               "<TR><TD>pos</TD><TD>glm.vec2</TD><TD>Entity root node translation vector (Alternative for x, y).</TD><TD>[0.0, 0.0]</TD></TR>"
                                               "<TR><TD>scale</TD><TD>glm.vec2</TD><TD>Entity root node scaling vector (Alternative for sx, sy).</TD><TD>[0.0, 0.0]</TD></TR>"
                                               "<TR><TD>logging</TD><TD>bool</TD><TD>Flag to enable/disable entity lifetime debug logging.</TD><TD>false</TD></TR>"
                                               "<TR><TD>link</TD><TD>bool</TD><TD>Flag to control linking entity to scene root in scene graph. </TD><TD>true</TD></TR>"
                                               "<TR><TD>link</TD><TD>async</TD><TD>Flag to control async spawning.</TD><TD>false</TD></TR>"
                                               "<TR><TD>layer</TD><TD>int</TD><TD>Entity render layer index in scene.</TD><TD>0</TD></TR>"
                                               "<TR><TD>delay</TD><TD>float</TD><TD>Time delay in seconds before placing entity into the scene and before it beings play.</TD><TD>0.0</TD></TR>"
                                               "<TR><TD>vars</TD><TD>table</TD><TD>Lua table for entity script variable values to set. Supports int, float, bool, string and vector types.<br>"
                                               "E.g. { my_var = 123 } where 'my_var' is the name of the entity variable. </TD><TD>nil</TD></TR>"
                                               "</table><br>",
                 "string", "klass_name", "table", "args");

    DOC_METHOD_1("glm.mat4", "FindEntityTransform", "Find the transform for transforming the entity into the world/scene coordinate space.",
                 "game.Entity", "entity");
    DOC_METHOD_2("glm.mat4", "FindEntityNodeTransform", "Find the transform for transforming the entity node into the the world/scene coordinate space.",
                 "game.Entity", "entity", "game.EntityNode", "node");
    DOC_METHOD_1("base.FRect", "FindEntityBoundingRect", "Find the axis aligned bounding box (AABB) for the entity in the scene.", "game.Entity", "entity");
    DOC_METHOD_2("base.FRect", "FindEntityNodeBoundingRect", "Find the axis aligned bounding box (AABB) for the entity node in the scene",
                 "game.Entity", "entity", "game.EntityNode", "node");
    DOC_METHOD_2("base.FBox", "FindEntityNodeBoundingBox", "Find the object oriented bounding box (OOB) for the entity node in the scene.",
                 "game.Entity", "entity", "game.EntityNode", "node");
    DOC_METHOD_3("glm.vec2|glm.vec3", "MapVectorFromEntityNode", "Map a vector (such as a direction vector) relative to entity node coordinate basis to game world space.<br>"
                                                    "The resulting vector is not translated, unit length direction vector in game world space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "glm.vec2|glm.vec3", "vector");
    DOC_METHOD_4("float, float", "MapVectorFromEntityNode", "Map a vector (such as a direction vector) relative to entity node coordinate basis to game world space.<br>"
                                                        "The resulting vector is not translated, unit length direction vector in game world space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "float", "x", "float", "y");

    DOC_METHOD_3("glm.vec", "MapVectorToEntityNode", "Map a vector (such as a direction a vector) from game world coordinate space to entity node coordinate space. <br>"
                                                     "The resulting vector is not translated, unit length direction vector in game world space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "glm.vec2", "vector");
    DOC_METHOD_4("glm.vec", "MapVectorToEntityNode", "Map a vector (such as a direction a vector) from game world coordinate space to entity node coordinate space. <br>"
                                                     "The resulting vector is not translated, unit length direction vector in game world space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "float", "x", "float", "y");

    DOC_METHOD_3("base.FPoint", "MapPointFromEntityNode", "Map a point relative to entity node coordinate space into world/scene space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "base.FPoint", "point");
    DOC_METHOD_3("glm.vec2", "MapPointFromEntityNode", "Map a point relative to entity node coordinate space into world/scene space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "glm.vec2", "point");
    DOC_METHOD_4("float, float", "MapPointFromEntityNode", "Map a point relative to entity node coordinate space into world/scene space.",
                 "game.Entity", "entity", "game.EntityNode", "node", "float", "x", "float", "y");

    DOC_METHOD_3("base.FPoint", "MapPointToEntityNode", "Map a point from game world coordinate space to entity node coordinate space.<br>",
                                                        "game.Entity", "entity", "game.EntityNode", "node", "base.FPoint", "point");
    DOC_METHOD_3("glm.vec2", "MapPointToEntityNode", "Map a point from game world coordinate space to entity node coordinate space.<br>",
                 "game.Entity", "entity", "game.EntityNode", "node", "glm.vec2", "point");
    DOC_METHOD_4("float, float", "MapPointToEntityNode", "Map a point from game world coordinate space to entity node coordinate space.<br>",
                 "game.Entity", "entity", "game.EntityNode", "node", "float", "x", "float", "y");


    DOC_METHOD_0("game.Map", "GetMap", "Get the associated tilemap if any. If there's no current map nil is returned.");
    DOC_METHOD_0("float", "GetTime", "Get the scene's current time.");
    DOC_METHOD_0("string", "GetClassName", "Get the name of the scene's class.");
    DOC_METHOD_0("string", "GetClassId", "Get the ID of the scene's class.");
    DOC_METHOD_0("game.SceneClass", "GetClass", "Get the scene's class object.");
    DOC_METHOD_3("game.SpatialQueryResultSet", "QuerySpatialNodes", "Query the scene for entity nodes that have a spatial node attachment and "
                                                                    "whose spatial nodes intersect with the given line between point A and point B.",
                 "base.FPoint|glm.vec2", "a", "base.FPoint|glm.vec2", "b", "string", "mode");
    DOC_METHOD_1("game.SpatialQueryResultSet", "QuerySpatialNodes", "Query the scene for entity nodes that have a spatial node attachment and "
                                                                    "whose spatial nodes intersect with the given search rectangle.",
                 "base.FRect", "area_of_interest");
    DOC_METHOD_2("game.SpatialQueryResultSet", "QuerySpatialNodes", "Query the scene for entity nodes that have a spatial node attachment and "
                                                                    "whose spatial nodes intersect with the given point.<br>"
                                                                    "Mode defines distance based filtering for the found objects.<br>"
                                                                    " - 'All' to find all objects.<br>"
                                                                    " - 'Closest' to find  the closest only.<br>"
                                                                    " - 'First' to find the first object",
                 "base.FPoint|glm.vec2", "point", "string", "mode");
    DOC_METHOD_3("game.SpatialQueryResultSet", "QuerySpatialNodes", "Query the scene for entity nodes that have a spatial node attachment and "
                                                                    "whose spatial nodes intersect with the given point within the given radius from the point.<br>"
                                                                    " - 'All' to find all objects.<br>"
                                                                    " - 'Closest' to find  the closest only.<br>"
                                                                    " - 'First' to find the first object",
                 "base.FPoint|glm.vec2", "point", "float", "radius", "string", "mode");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVarById", "Find a script variable by its ID. Returns nil if no such variable was found.", "string", "id");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVarByName", "Find a script variable byt its name. Returns nil if no such variable was found.", "string", "name");
    DOC_METHOD_1("game.ScriptVar", "FindScriptVar", "Shorthand for FindScriptVarByName", "string", "name");

    DOC_TABLE("game.RayCastResult");
    DOC_OBJECT_PROPERTY("game.EntityNode", "node", "The entity node (with rigid body) that intersected with the ray.");
    DOC_OBJECT_PROPERTY("glm.vec2", "point", "The point of intersection in physics world space.");
    DOC_OBJECT_PROPERTY("glm.vec2", "normal", "The normal of the rigid body surface at the point of the ray/body intersection.");
    DOC_OBJECT_PROPERTY("float", "fraction", "The normalized fraction distance along the ray from the start of the ray until the hit point.");

    DOC_TABLE("game.RayCastResultVector");
    DOC_METHOD_0("bool", "IsEmpty", "Check whether the result vector is an empty vector or not.");
    DOC_METHOD_0("bool", "HasNext", "Check whether the result vector has a next item or not.");
    DOC_METHOD_0("bool", "Next", "Move to the next item (if any) in the result vector. <br>"
                                 "Returns true if there is a next item or false when there are no more items.");
    DOC_METHOD_0("void", "Begin", "(Re)start the iteration over the result vector. <br>"
                                  "The iteration is already started automatically when the result vector is created,<br>"
                                  "so this only needs to be called if restarting.");
    DOC_METHOD_0("game.RayCastResult", "Get", "Get the current item at this point of iteration over the result vector.");
    DOC_METHOD_1("game.RayCastResult", "GetAt", "Get a result at a given index. The index is zero based and the index must be a valid index." , "unsigned", "index");
    DOC_METHOD_0("game.RayCastResult", "GetNext", "Get the current item and move onto next.");
    DOC_METHOD_0("unsigned", "Size", "Get the number of items in the ray cast result vector.");

    DOC_TABLE("game.Physics");
    DOC_METHOD_3("game.RayCastResultVector", "RayCast", "Perform ray cast to find entity nodes with rigid bodies that intersect with the bounded ray between start and end points.<br"
                                                        "The casting is performed in the physics world coordinate space. <br>"
                                                        "You can use MapVectorFromGame to transform points from game world space to physics world space.<br>"
                                                        "Possible modes, 'Closest', 'First', 'All'<br>"
                                                        "Closest = finds the entity node closest to the starting point of the ray.<br>"
                                                        "First   = finds the node that happened to intersect when tested first.<br>"
                                                        "All     = find all nodes that intersect with the ray.",
                 "glm.vec2", "start", "glm.vec2", "end", "string", "mode = 'All'");

    DOC_METHOD_2("bool", "ApplyImpulseToCenter", "Apply an impulse in Newtons per second to the center of the given physics node.<br>"
                                                "Returns true if impulse was applied otherwise false.",
                "game.EntityNode|string", "node|id", "glm.vec2", "impulse");
    DOC_METHOD_2("bool", "ApplyForceToCenter", "Apply force in Newtons to the center of the given physics node. <br>"
                                               "Returns true if force was applied otherwise false",
                 "game.EntityNode|string", "node|id", "glm.vec2", "force");
    DOC_METHOD_2("bool", "SetLinearVelocity", "Immediately adjust the linear velocity (m/s) of the rigid body to the given velocity value."
                                              "Returns true if the velocity was adjusted otherwise false.",
                 "game.EntityNode|string", "node|id", "glm.vec2", "velocity");

    DOC_METHOD_1("bool, glm.vec2", "FindCurrentLinearVelocity", "Find the current linear velocity of a physics body in meters/s in world space.<br>"
                                                                "Returns true and the current velocity if the body was found otherwise false and zero vector.<br>",
                 "game.EntityNode", "node");
    DOC_METHOD_1("bool, float", "FindCurrentAngularVelocity", "Find the current angular velocity of a physics body in radians/s in world space.<br>"
                                                              "Returns true and the current velocity if the body was found, otherwise false and 0 velocity.<br>",
                 "game.EntityNode", "node");
    DOC_METHOD_1("bool, float", "FindMass", "Find the mass (Kg) of a physics body based on size and density.<br>"
                                            "Returns true and mass if the body was found, otherwise false and 0 mass.",
                 "game.EntityNode", "node");
    DOC_METHOD_2("bool, glm.vec2", "FindJointConnectionPoint", "Find joint connection point on the given node in world coordinates.<br>"
                                                      "Returns true and world coordinate if the joint was found, otherwise false and 0.0, 0.0.<br>",
                                                      "game.EntityNode", "node", "game.RigidBodyJoint", "joint");
    DOC_METHOD_2("bool|float|glm.vec2", "FindJointValue",
                 "Find a joint measure such as as joint rotation velocity or joint angle.<br>"
                 "Returns a valid measure if such measure was available on the joint otherwise nil.<br>"
                 "Not all joints provide all measures of data.<br><br>"

                 "<b>Distance Joint:</b><br>"
                 "MinimumLength, float, minimum length of the joint, i.e. minimum distance between the anchor points. m<br>"
                 "MaximumLength, float, maximum length of the joint, i.e. maximum distance between the anchor points. m<br>"
                 "CurrentLength, float, current length of the joint, i.e. the distance between the anchor points.     m<br>"
                 "Stiffness,     float, stiffness of the joint. N/m<br>"
                 "Damping,       float, damping of the joint. N*s / m<br>"
                 "<br>"

                 "<b>Prismatic Joint:</b><br>"
                 "JointTranslation, float, movement (translation of the moving body) on the joint axis. m<br>"
                 "JointSpeed,       float, current speed at which the body is moving on the joint axis. m/s<br>"
                 "MotorSpeed,       float, current motor speed. m/s<br>"
                 "IsMotorEnabled,   bool, flag to indicate whether motor is on/off.<br>"
                 "IsLimitEnabled,   bool, flag to indicate whether limits are on/off.<br>"
                 "<br>"

                 "<b>Revolute Joint:</b><br>"
                 "JointSpeed,     float, current rotational speed of the joint. rad/s<br>"
                 "JointAngle,     float, current angle of the joint. rad<br>"
                 "MotorSpeed,     float, current motor speed. rad/s<br>"
                 "MotorTorque,    float, current motor torque. Nm<br>"
                 "IsMotorEnabled, bool,  flag to indicate whether motor is on/off. bool<br>"
                 "IsLimitEnabled, bool,  flag to indicate whether limits are on/off. bool<br>"
                 "<br>"

                 "<b>Weld Joint:</b><br>"
                 "Stiffness, float, stiffness of the joint. Nm<br>"
                 "Damping,   float, damping of the joint. N*m/s<br>"
                 "<br>"

                 "<b>Pulley Joint:</b><br>"
                 "SegmentLengthA, float, length of the segment connected to body A. m<br>"
                 "SegmentLengthB, float, length of the segment connected to body B. m<br>"
                 "<br>"

                 "<b>Motor Joint:</b><br>"
                 "LinearOffset,  glm.vec2, expected (target) linear offset from Body A to body B. m<br>"
                 "AngularOffset, float,    expected (target) angular offset to body B from body A. rad</br>"
                 "IsMotorEnabled, bool,    flag to indicate whether motor is on/off.<br>"
                 "IsLimitEnabled, bool,    flag to indicate whether limits are on/off.<br>"

    ,"game.RigidBodyJoint", "joint", "string", "name");

    DOC_METHOD_0("glm.vec2", "GetScale", "Get the current scaling coefficient for scaling game units to physics world.");
    DOC_METHOD_0("glm.vec2", "GetGravity", "Get the current physics world gravity vector.");
    DOC_METHOD_0("float", "GetTimeStep", "Get the current time step (in seconds) taken on every simulation step.<br>"
                                         "This value is the 1.0/updates where updates is the number of engine updates taken per second.<br>");
    DOC_METHOD_0("unsigned", "GetNumPositionIterations", "Get the number of position iterations taken on every physics update.<br>"
                                                    "This value can be changed in the project|engine settings.");
    DOC_METHOD_0("unsigned", "GetNumVelocityIterations", "Get the number of velocity iterations taken on every physics update.<br>"
                                                    "This value can be changed in the project|engine settings.");
    DOC_METHOD_1("glm.vec2", "MapVectorFromGame", "Map a vector from the game world space into physics world.",
                 "glm.vec2", "vector");
    DOC_METHOD_1("glm.vec2", "MapVectorToGame", "Map a vector from physics world into game world",
                 "glm.vec2", "vector");
    DOC_METHOD_1("float", "MapAngleFromGame", "Map an angle (radians) from game world into physics world.",
                 "float", "angle");
    DOC_METHOD_1("float", "MapAngleToGame", "Map an angle (radians) from physics world into game world.",
                 "float", "angle");
    DOC_METHOD_1("void", "SetGravity", "Set the physics engine gravity vector.<br>"
                                       "Normally the gravity setting is applied through project settings but "
                                       "this function allows explicit control to override that value.<br>"
                                       "The new gravity setting should be called before any physics world is created, i.e. before any scene is loaded",
                 "glm.vec2", "gravity");
    DOC_METHOD_1("void", "SetScale", "Set the physics engine scaling vector for scaling units from game to physics world and vice versa.<br>"
                                     "Normally the scale setting is applied through project settings but "
                                     "this function allows explicit control to override that value.<br>"
                                     "The new scale setting should be called before any physics world is created., i.e. before any scene is loaded",
                 "glm.vec2", "scale");


    DOC_TABLE("game.Audio");
    DOC_METHOD_1("bool", "PrepareMusicGraph", "Prepare a new named music graph for playback. The name of the music graph resource can be used "
                                              "to later identify the audio track when calling functions such as ResumeMusic or PauseMusic.<br>"
                                              "The audio graph is initially only prepared and sent to the audio mixer in paused state.<br>"
                                              "In order to start the actual audio playback ResumeMusic must be called separately.<br>"
                                              "Returns true if the audio graph was prepared successfully or false on error.",
                 "audio.GraphClass|string", "graph|name");
    DOC_METHOD_1("bool", "PlayMusic", "Similar to PrepareMusicGraph except the audio playback is also started immediately."
                                      "Returns true on successful play or false on error.",
                 "audio.GraphClass|string", "graph|name");
    DOC_METHOD_2("bool", "PlayMusic", "Similar to PrepareMusicGraph except the audio playback is started after some delay (in milliseconds) elapses."
                                      "Returns true on successful play or false on error.",
                 "audio.GraphClass|string", "graph|name", "unsigned", "delay");
    DOC_METHOD_1("void", "ResumeMusic", "Resume the playback of the named music graph immediately.",
                 "string", "name");
    DOC_METHOD_2("void", "ResumeMusic", "Resume the playback of the named music graph after some delay (in milliseconds) elapses.",
                 "string", "name", "unsigned", "delay");
    DOC_METHOD_1("void", "PauseMusic", "Pause the playback of the named music graph immediately.", "string", "name");
    DOC_METHOD_2("void", "PauseMusic", "Pause the playback of the named music graph after some delay (in milliseconds) elapses.",
                 "string", "name", "unsigned", "delay");
    DOC_METHOD_1("void", "KillMusic", "Kill the named music graph immediately.", "string", "name");
    DOC_METHOD_2("void", "KillMusic", "Kill the named music graph after some delay (in milliseconds) elapses.",
                 "string", "name", "unsigned", "delay");
    DOC_METHOD_0("void", "KillAllMusic", "Kill all currently playing music graphs immediately.");
    DOC_METHOD_1("void", "KillAllMusic", "Kill all currently playing music after some delay (in milliseconds) elapses.",
                 "unsigned", "delay");

    DOC_METHOD_1("void", "CancelMusicCmds", "Cancel all pending named music graph commands.<br>"
                                            "The music graph should be previously created with PrepareMusicGraph or PlayMusic.",
                 "string", "name");
    DOC_METHOD_3("void", "SetMusicEffect", "Set an audio effect on the named music graph.<br>"
                                           "Effect can be one of the following: 'FadeIn', 'FadeOut'",
                 "string", "graph_name", "string", "effect_name", "unsigned", "duration");
    DOC_METHOD_1("void", "SetMusicGain", "Set the overall music gain (volume adjustment) in the audio mixer.", "float", "gain");
    DOC_METHOD_1("bool", "PlaySoundEffect", "Play a sound effect audio graph immediately. Returns true on successful playback or false on error.<br>"
                                            "The effect is identified by the name of the audio graph so playing it again while it's still playing "
                                            "replaces the previous playback. Use PlayOneShot to let the effect overlap with itself.",
                 "audio.GraphClass|string", "graph|name");
    DOC_METHOD_2("bool", "PlaySoundEffect", "Play a sound effect audio graph after some delay (in milliseconds) elapses. Returns true on successful playback or false on error.",
                 "audio.GraphClass|string", "graph|name", "unsigned", "delay");
    DOC_METHOD_1("string", "PlayOneShot", "Fire and forget a sound effect audio graph immediately.<br>"
                                          "Unlike PlaySoundEffect every call starts a new independent instance of the effect "
                                          "which is given a unique name so any number of instances of the same effect can play "
                                          "at the same time and none of them will replace (cut off) another one. "
                                          "Use this for sounds that can be repeated quickly, such as a card being dealt or a gun being fired.<br>"
                                          "Returns the unique name of the new instance or nil on error. "
                                          "The name can be given to KillSoundEffect in order to stop that particular instance "
                                          "and it's also the track name in the audio event when the instance is done. "
                                          "The return value can be ignored.",
                 "audio.GraphClass|string", "graph|name");
    DOC_METHOD_2("string", "PlayOneShot", "Fire and forget a sound effect audio graph after some delay (in milliseconds) elapses.<br>"
                                          "See the description of PlayOneShot above. "
                                          "Returns the unique name of the new instance or nil on error.",
                 "audio.GraphClass|string", "graph|name", "unsigned", "delay");
    DOC_METHOD_1("void", "SetSoundEffectGain", "Set the overall sound effect gain (volume adjustment) in the audio mixer.", "float", "gain");
    DOC_METHOD_1("void", "EnableEffects", "Enable or disable actual sound effect playing. "
                                          "Toggling the flag does not affect currently playing effects.<br>"
                                          "The initial value is enabled.", "bool", "on_off");
    DOC_METHOD_0("void", "KillAllSoundEffects", "Kill all current sounds effects immediately.");
    DOC_METHOD_1("void", "KillAllSoundEffects", "Kill all current sound effects after some delay (in milliseconds) elapses.",
                 "unsigned", "delay");
    DOC_METHOD_1("void", "KillSoundEffect", "Kill the named sound effect audio graph immediately.", "string", "name");
    DOC_METHOD_2("void", "KillSoundEffect", "Kill the named sound effect audio graph after some delay (in milliseconds) elapses.",
                 "string", "name", "unsigned", "delay");

    DOC_TABLE("game.AudioEvent");
    DOC_OBJECT_PROPERTY("string", "type", "The type of the audio event.<br>"
                                          "One of the following: 'TrackDone'<br>"
                                          "This property is read only.");
    DOC_OBJECT_PROPERTY("string", "track", "Name of the audio graph to which the event pertains to.<br>This property is read only.");
    DOC_OBJECT_PROPERTY("string", "source", "Source of the audio event. Either 'music' or 'effect'.<br>This property is read only.");

    DOC_TABLE("game.MouseEvent");
    DOC_OBJECT_PROPERTY("glm.vec2", "map_coord", "Mouse cursor position on the map plane.<br>"
                                                 "Only valid when over_scene is true and there is a map.<br>"
                                                 "This property is read only.");
    DOC_OBJECT_PROPERTY("glm.vec2", "window_coord", "Mouse cursor position in native window coordinates.<br>"
                                                    "This property is read only.");
    DOC_OBJECT_PROPERTY("glm.vec2", "scene_coord", "Mouse cursor position in scene coordinates.<br>"
                                                   "Only valid when over_scene is true.<br>"
                                                   "This property is read only.");
    DOC_OBJECT_PROPERTY("wdk.Buttons", "button", "The mouse button value that was pressed.<br>This property is read only.");
    DOC_OBJECT_PROPERTY("unsigned", "modifiers", "A bit string of keyboard modifier keys that were pressed.<br>"
                                                 "For a list of available modifiers see wdk.Mods.<br>"
                                                 "For testing a modifier use wdk.TestMod(bits, key).<br>"
                                                 "This property is read only.");
    DOC_OBJECT_PROPERTY("bool", "over_scene", "True when the mouse is within the game viewport in the window.<br>"
                                              "Indicates whether screen_coords are valid or not.<br>"
                                              "This property is read only.");

    DOC_TABLE("game.GameEvent");
    DOC_META_METHOD_0("...", "index", "Lua index meta method.");
    DOC_META_METHOD_0("...", "newindex", "Lua new index meta method.");
    DOC_OBJECT_PROPERTY("string|game.Entity|game.Scene", "from", "Free form name or identifier of the event sender or Scene or Entity object.");
    DOC_OBJECT_PROPERTY("string|game.Entity|game.Scene", "to", "Free form name or identifier of the event receiver or Scene or Entity object.");
    DOC_OBJECT_PROPERTY("string", "message", "Message string.");
    DOC_OBJECT_PROPERTY("...", "value", "The value associated with the event.<br>"
                                        "Possible types: <br>"
                                        "bool, int, float, string<br>"
                                        "glm.vec2, glm.vec3, glm.vec4<br>"
                                        "base.Color4f, base.FPoint, base.FSize, base.FRect<br>"
                                        "game.Entity, game.Scene");

    DOC_TABLE("game.KeyValueStore");
    DOC_META_METHOD_0("...", "index", "Lua index meta method.");
    DOC_META_METHOD_0("...", "newindex", "Lua new index meta method.");
    DOC_METHOD_2("void", "SetValue", "Set a value by the given key in the key-value store.",
                 "string", "key", "bool|int|float|string|glm.vec2|glm.vec3|glm.vec4|base.Color4f|base.FSize|base.FRect|base.FPoint", "value");
    DOC_METHOD_1("...", "GetValue", "Get a value by the given key in the key-value store. <br>"
                                    "Returns nil if the given key doesn't exist.",
                 "string", "key");
    DOC_METHOD_2("...", "GetValue", "Get a value by the given key if it exists or return default.",
                 "string", "key", "bool|int|float|string|glm.vec2|glm.vec3|glm.vec4|base.Color4f|base.FSize|base.FRect|base.FPoint", "default");
    DOC_METHOD_1("bool", "HasValue", "Check whether the given key exists in the key-value store.", "string", "key");
    DOC_METHOD_0("void", "Clear", "Remove all keys and values from the store.");
    DOC_METHOD_1("void", "Persist", "Serialize the contents of the key-value store into a data object.",
                 "data.JsonObject|data.Writer", "data");
    DOC_METHOD_1("bool", "Restore", "Deserialize the contents of the key-value store from a data object.",
                 "data.JsonObject|data.Reader", "data");
    DOC_METHOD_2("void", "InitValue", "Initialize a key with a value if it doesn't yet exist.",
                 "string", "key", "bool|int|float|string|glm.vec2|glm.vec3|glm.vec4|base.Color4f|base.FSize|base.FRect|base.FPoint", "value");
    DOC_METHOD_1("void", "DelValue", "Delete a value by the given key from the store.", "string", "key");

    // Lua standard libraries
    DOC_TABLE("math");
    DOC_FUNCTION_1("number", "abs", "Returns the absolute value of x.", "number", "x");
    DOC_FUNCTION_1("float", "acos", "Returns the arc cosine of x (in radians).", "float", "x");
    DOC_FUNCTION_1("float", "asin", "Returns the arc sine of x (in radians).", "float", "x");
    DOC_FUNCTION_2("float", "atan2", "Returns the arc tangent of y/x (in radians), but uses the signs of both parameters to find the quadrant of the result. "
                                      "(It also handles correctly the case of x being zero.)",
                   "float", "y", "float", "x = 1.0");
    DOC_FUNCTION_1("int", "ceil", "Returns the smallest integer larger than or equal to x.", "float", "x");
    DOC_FUNCTION_1("float", "cos", "Returns the cosine of x (assumed to be in radians).", "number", "x");
    DOC_FUNCTION_1("float", "cosh", "Returns the hyperbolic cosine of x.", "number", "x");
    DOC_FUNCTION_1("float", "deg", "Returns the angle x (given in radians) in degrees.", "number", "x");
    DOC_FUNCTION_1("float", "exp", "Returns the value e power x.", "float", "x");
    DOC_FUNCTION_1("int", "floor", "Returns the largest integer smaller than or equal to x.", "number", "x");
    DOC_FUNCTION_2("number", "fmod", "Returns the remainder of the division of x by y that rounds the quotient towards zero.", "number", "x", "number", "y");
    DOC_FUNCTION_1("number, number", "frexp", "Returns m and e such that x = m2e, e is an integer and the absolute value of m is in the range [0.5, 1) (or zero when x is zero).", "number", "x");
    DOC_FUNCTION_2("number", "ldexp", "Returns m2e (e should be an integer).", "number", "m", "integer", "e");
    DOC_FUNCTION_2("float", "log", "Returns the natural logarithm of x.", "float", "x", "float", "base=e");
    DOC_FUNCTION_1("number", "log10", "Returns the base-10 logarithm of x.", "number", "x");
    DOC_FUNCTION_1("number", "max", "Returns the maximum value among its arguments.", "number", "...");
    DOC_FUNCTION_1("number", "min", "Returns the minimum value among its arguments.", "number", "...");
    DOC_FUNCTION_1("int, float", "modf", "Returns two numbers, the integral part of x and the fractional part of x.", "float", "x");
    DOC_FUNCTION_1("float", "rad", "Returns the angle x (given in degrees) in radians.", "float", "x");
    DOC_FUNCTION_1("float", "sin", "Returns the sine of x (assumed to be in radians).", "float", "x");
    DOC_FUNCTION_1("float", "sinh", "Returns the hyperbolic sine of x.", "float", "x");
    DOC_FUNCTION_1("float", "sqrt", "Returns the square root of x. (Note you can also use the expression x^0.5 to compute this value.", "float", "x");
    DOC_FUNCTION_1("float", "tan", "Returns the tangent of x (assumed to be in radians).", "float", "x");
    DOC_FUNCTION_1("float", "tanh", "Returns the hyperbolic tangent of x.", "float", "x");
    DOC_FUNCTION_0("float", "random", "Returns a pseudo-random real number in the range [0, 1].");
    DOC_FUNCTION_1("int", "random", "Returns a pseudo random integer number in the range [1, m].", "int", "m");
    DOC_FUNCTION_2("int", "random", "Returns a pseudo random integer number in the range [m, n].", "int", "m", "int", "n");
    DOC_FUNCTION_1("void", "randomseed", "Seed the pseudo random generator. ", "number", "x");
    DOC_FUNCTION_1("int", "tointeger", "If the value is convertible to integer returns that integer. Otherwise, returns nil.", "number", "x");
    DOC_FUNCTION_1("string", "type", "Returns \"integer\" if x is an integer, \"float\" if it is a float, or \"fail\" if x is not a number.", "number", "x");
    DOC_FUNCTION_2("bool", "ult", "Returns a boolean, true if and only if integer m is below integer n when they are compared as unsigned integers.", "int", "m", "int", "n");
    DOC_TABLE_PROPERTY("number", "pi", "The value of pi.");
    DOC_TABLE_PROPERTY("number", "huge", "The value HUGE_VAL, a value larger than or equal to any other numerical value.");

    DOC_TABLE("string");
    DOC_FUNCTION_2("string", "format", "This function returns a formatted version of its variable number of arguments following the description "
                                       "given in its first argument (which must be a string). The format string follows the same rules as the printf "
                                       "family of standard C functions. The only differences are that the options/modifiers * , l , L , n , p , and h are not supported, "
                                       "and there is an extra option, q . This option formats a string in a form suitable to be safely read back by the Lua interpreter. "
                                       "The string is written between double quotes, and all double quotes, returns and backslashes in the string are correctly escaped when written.",
                   "string", "format", "...", "args...");
    DOC_FUNCTION_4("number", "strfind", "Receives two string arguments, and returns a number. This number indicates the first position where the second argument appears in the first argument. "
                                        "If the second argument is not a substring of the first one, then strfind returns nil . A third optional numerical argument specifies where to start "
                                        "the search. Another optional numerical argument specifies where to stop it. ",
                                        "string", "str", "string", "substring", "number", "start", "number", "end");
    DOC_FUNCTION_1("number", "string", "Return the string length.", "string", "str");
    DOC_FUNCTION_3("string", "strsub", "Returns another string, which is a substring of s , starting at i and runing until j . "
                                       "If j is absent, it is assumed to be equal to the length of s . Particularly, the call strsub(s,1,j) returns a prefix of s with length j , "
                                       "while the call strsub(s,i) returns a suffix of s , starting at i.",
                   "string", "str", "number", "i", "number", "j");
    DOC_FUNCTION_1("string", "strlower", "Receives a string and returns a copy of that string with all upper case letters changed to lower case. All other characters are left unchanged.",
                   "string", "str");
    DOC_FUNCTION_1("string", "strupper", "Receives a string and returns a copy of that string with all lower case letters changed to upper case. All other characters are left unchanged.",
                   "string", "str");
    DOC_FUNCTION_2("number", "ascii", "Returns the ascii code of the character s[i] . If i is absent, it is assumed to be 1.", "string", "string", "number", "i");

            // Lua scripts that are packaged with the editor.

    // Keyboard script
    DOC_TABLE2("KB", "Keyboard utilities for common keyboard handling functionality such as mapping wdk.Keys to logical action keys.<br>"
                     "require('app://scripts/utility/keyboard.lua')");
    DOC_FUNCTION_1("bool", "TestKeyDown", "Test whether the logical game action key is currently active or not, i.e. down or not.",
                   "unsigned", "key");
    DOC_FUNCTION_1("bool", "TestKeyUp", "Test whether the logical game action key is currently inactive or not, i.e. up or not.",
                   "unsigned", "key");
    DOC_FUNCTION_3("void", "KeyDown", "Receive native keyboard key down event and convert it to a logical action key based on the key map.",
                   "wdk.Keys", "key", "unsigned", "modifier_bits", "table", "mapping");
    DOC_FUNCTION_3("void", "KeyUp", "Receive native keyboard key up event nad convert it to a logical action key.",
                   "wdk.Keys", "key", "unsigned", "modifier_bits", "table", "mapping");
    DOC_FUNCTION_1("void", "ClearKey", "Clear a key from the currently set set of keys.",
                   "unsigned", "key");
    DOC_FUNCTION_0("void", "ClearAll", "Clear all keys from the set of set keys.");
    DOC_FUNCTION_0("void", "AnyKeyDown", "Check whether any key is currently down or not.");

    DOC_TABLE2("KB.Keys", "This table defines logical game action keys such as Up, Down etc. "
                          "You can use these for logical actions in your game instead of relying on "
                          "key press events directly. This allows the use of an intermediate mapping table "
                          "to establish a key binding for performing actions in the game.");
    DOC_TABLE_PROPERTY("unsigned", "Left", "Logical game action key for 'Left'.");
    DOC_TABLE_PROPERTY("unsigned", "Right", "Logical game action key for 'Right'.");
    DOC_TABLE_PROPERTY("unsigned", "Up", "Logical game action key for 'Up'.");
    DOC_TABLE_PROPERTY("unsigned", "Down", "Logical game action key for 'Down'.");
    DOC_TABLE_PROPERTY("unsigned", "Fire", "Logical game action key for 'Fire'.");

    DOC_TABLE2("KB.WASD", "A logical key binding for binding WASD keys to logical game action keys.<br>"
                          "W = Up, A = Left, S = Down, D = Right, Space = Fire");
    DOC_TABLE2("KB.ARROW", "A logical key binding for binding  arrow keys to logical game action keys.<br>"
                           "Up arrow = Up, Left Arrow = Left, Right Arrow = Right, Down Arrow = Down and Space = Fire");

    DOC_TABLE("util");
    DOC_FUNCTION_2("glm.vec2", "RandomVec2", "Generate a random glm.vec2 with x and y inside min, max (inclusive).<br>"
                                             "require('app://scripts/utility/utility.lua')",
                                             "float", "min", "float", "max");
    DOC_FUNCTION_3("...", "lerp", "Linearly interpolate between two values y0 and y1.",
                   "...", "y0", "...", "y1", "float", "t");
    DOC_FUNCTION_4("...", "ease", "Interpolate/ease between two values y0 and y1 with an easing curve to adjust t.",
                   "...", "y0", "...", "y1", "float", "t", "easing.Curves", "curve");

    DOC_TABLE2("Camera", "Camera (and viewport) handling routines. The camera can be used to manipulate and change the viewport (FRect) over time "
                         "in order to create effects such as a camera shake.<br>"
                         "require('app://scripts/utility/camera.lua')");
    DOC_FUNCTION_1("void", "SetViewport", "Set the viewport rectangle to be manipulated.", "base.FRect", "viewport");
    DOC_FUNCTION_4("void", "Shake", "Start shaking the camera.<br>"
                                    "The shake effect is defined by its strength in game units (glm.vec2), its duration in seconds and "
                                    "number of 'shake' iterations.<br>"
                                    "By default the shake is a sine wave that dies down by a fixed factor on every update. A new shake is ignored while one is going on.<br>"
                                    "With the optional mode 'jitter' the viewport instead jumps around randomly by whole game units on every update, "
                                    "in a range that dies down linearly to zero over the duration (iterations are not used). "
                                    "A new jitter shake replaces the one that is going on and a jitter shake with zero duration stops it.<br>"
                                    "In order to perform the shake you should then call the Update method and take the resulting viewport with the shake effect applied "
                                    "and use that as your game's viewport setting (or apply the offset in some other way, for example to the camera position).",
                   "glm.vec2", "strength", "float", "duration", "unsigned", "iterations", "string", "mode");
    DOC_FUNCTION_1("base.FRect", "Update", "Update the camera with the given time step.<br>"
                                           "Returns the updated viewport with any effects/movement applied.",
                   "float", "dt");

    std::sort(g_method_docs.begin(), g_method_docs.end(),
        [](const auto& left, const auto& right) {
            if (left.table < right.table)
                return true;
            else if (left.table == right.table && left.name < right.name)
                return true;
            else return false;
        });
    done = true;
    DEBUG("Initialized Lua documentation. %1 methods and %2 tables.", g_method_docs.size(), g_table_docs.size());
}

QString FindLuaDocTableMatch(const QString& word)
{
    // check for a known table name suffix.
    for (const auto& item : g_method_docs)
    {
        const auto& table = item.table;
        if (table.endsWith(word))
            return table;
    }
    return "";
}

QString FindLuaDocFieldMatch(const QString& word)
{
    for (const auto& item : g_method_docs)
    {
        if (item.name.contains(word))
            return item.name;
    }
    return "";
}

QString FormatArgHelp(const LuaMemberDoc& doc, LuaHelpStyle style, LuaHelpFormat format)
{
    if (doc.type == LuaMemberType::ObjectProperty ||
        doc.type == LuaMemberType::TableProperty)
        return doc.ret;

    if (doc.type == LuaMemberType::Function || doc.type == LuaMemberType::Method)
    {
        if (style == LuaHelpStyle::DescriptionFormat)
        {
            QString str;
            for (const auto& arg: doc.args)
            {
                str += arg.type;
                str += " ";
                str += arg.name;
                str += ", ";
            }
            if (!str.isEmpty())
                str.chop(2);
            return str;
        }
        else if (style == LuaHelpStyle::FunctionCallFormat)
        {
            QString str;
            for (const auto& arg : doc.args)
            {
                str += arg.name;
                str += ", ";
            }
            if (!str.isEmpty())
                str.chop(2);
            return "(" + str + ")";
        }
    }
    return "";
}

QString FormatHelp(const LuaMemberDoc& doc, LuaHelpFormat forat)
{
    QString str = doc.desc;
    return str.replace("<br>", "\n");
}

QString FormatArgCompletion(const LuaMemberDoc& doc)
{
    if (doc.type == LuaMemberType::ObjectProperty ||
        doc.type == LuaMemberType::TableProperty ||
        doc.type == LuaMemberType::Table)
        return "";

    QString str;
    for (const auto& arg : doc.args)
    {
        str += arg.name;
        str += ", ";
    }
    if (!str.isEmpty())
        str.chop(2);

    return "(" + str + ")";
}

std::size_t GetNumLuaMethodDocs()
{ return g_method_docs.size(); }
const LuaMemberDoc& GetLuaMethodDoc(size_t index)
{ return g_method_docs[index]; }

QString ParseType(const QString& str)
{
    QStringList list = str.split(".");
    if (list.size() == 2)
    {
        // assume table_name.type_name
        // for example glm.vec2
        return QString("<a href=\"#%1\">%1</a>").arg(str);
    }
    return str;
}

QString ParseLuaDocTypeString(const QString& str)
{
    QString ret;

    // multiple objects are separated by ,
    // for example string,bool means string and bool.
    // this is used to return multiple values from functions.
    QStringList objects = str.split(",", Qt::SkipEmptyParts);
    for (int i=0; i<objects.size(); ++i)
    {
        QString object = objects[i].trimmed();
        // conditional objects are indicated by |
        // for example string|glm.vec2 would indicate either a string or glm.vec2
        QStringList types = object.split("|", Qt::SkipEmptyParts);
        if (types.isEmpty())
        {
            ret.append(ParseType(object));
        }
        else
        {
            for (int i=0; i<types.size(); ++i)
            {
                ret.append(ParseType(types[i]));
                if (i+1<types.size())
                    ret.append("|");
            }
        }
        if (i+1 < objects.size())
            ret.append(", ");
    }
    return ret;
}

QString GenerateLuaDocHtmlAnchor(const LuaMemberDoc& doc)
{
    return app::toString("%1_%2", doc.table, doc.name);
}

QString GenerateLuaDocHtml()
{
    static QString html;
    if (!html.isEmpty())
        return html;

    std::map<QString, std::set<QString>> table_methods;
    for (size_t i=0; i<app::GetNumLuaMethodDocs(); ++i)
    {
        const auto& method = app::GetLuaMethodDoc(i);
        table_methods[method.table].insert(method.name);
    }

    const auto palette = QApplication::palette();
    const auto accent  = palette.color(QPalette::Highlight).name();
    const auto link    = palette.color(QPalette::Highlight).name();//darker(140).name();

    QTextStream stream(&html);
    stream << QString(R"(
<!DOCTYPE html>
<html>
  <head>
    <meta name="qrichtext"/>
    <title>Lua API</title>
    <style type="text/css">
    body {
    }
    div {
      margin:0px;
    }
    div.method {
      margin-bottom: 20px;
    }
    div.description {
        margin-bottom: 10px;
        margin-left: 0px;
        word-wrap: break-word;
    }
    div.signature {
        font-family: monospace;
    }
    span.return {
       font-weight: bold;
       color: %1;
    }
    span.method {
       font-style: italic;
       font-weight: bold;
    }
    span.arg {
       font-weight: bold;
       color: %1;
    }
    span.table_name {
       font-weight: bold;
    }
    span.table_desc {
    }

    a {
       color: %2;
       font-style: italic;
    }

  </style>
  </head>
  <body>
)").arg(accent, link);

    // build TOC with unordered lists.
    stream << "<ul>\n";
    for (const auto& [table, methods] : table_methods)
    {
        stream << toString("<li id=\"%1\">%1</li>\n", table);
        stream << QString("<ul>\n");
        for (const auto& method_name : methods)
        {
            const auto& method_anchor = toString("%1_%2", table, method_name);
            stream << toString(R"(<li><a href="#%1">%2</a></li>)", method_anchor, method_name);
            stream << "\n";
        }
        stream << QString("</ul>\n");
    }
    stream << "</ul>\n";

    QString current_table;

    // build method documentation bodies.
    for (size_t i=0; i<app::GetNumLuaMethodDocs(); ++i)
    {
        const auto& member = app::GetLuaMethodDoc(i);
        if (member.table != current_table)
        {
            QString table_desc;
            QString table_name = member.table;
            if (const auto* str = base::SafeFind(g_table_docs, member.table))
                table_desc = *str;
            stream << toString("<br><span class=\"table_name\">%1</span>", table_name);
            stream << toString("<br><span class=\"table_desc\">%1</span>", table_desc);
            stream << "<hr>";
            current_table = table_name;
        }

        if (member.type == app::LuaMemberType::Function ||
            member.type == app::LuaMemberType::Method ||
            member.type == app::LuaMemberType::MetaMethod)
        {
            QString method_args;
            for (const auto& a : member.args)
            {
                method_args.append("<span class=\"arg\">");
                method_args.append(app::ParseLuaDocTypeString(a.type));
                method_args.append("</span> ");
                method_args.append(a.name);
                method_args.append(", ");
            }
            if (!method_args.isEmpty())
                method_args.chop(2);

            QString name;
            if (member.type == app::LuaMemberType::Function)
                name = member.table + "." + member.name;
            else if (member.type == app::LuaMemberType::Method)
            {
                if (member.name == "new")
                    name = member.table + ":new";
                else  name = "obj:" + member.name;
            }
            else name = member.name;

            const auto& method_html_name = app::toString("%1_%2", member.table, member.name);
            const auto& method_html_anchor = app::toString("%1_%2", member.table, member.name);
            const auto& method_return = app::ParseLuaDocTypeString(member.ret);
            const auto& method_desc = member.desc;
            const auto& method_name = name;

            stream << QString(
R"(<div class="method" name="%1" id="%2">
  <div class="signature">
     <span class="return">%3 </span>
     <span class="method">%4</span>(%5)
  </div>
  <div class="description">%6</div>
</div>
)").arg(method_html_name)
   .arg(method_html_anchor)
   .arg(method_return)
   .arg(name)
   .arg(method_args)
   .arg(method_desc);
        }
        else
        {
            QString name;
            if (member.type == app::LuaMemberType::TableProperty)
                name = member.table + "." + member.name;
            else if (member.type == app::LuaMemberType::Table)
                name = member.table + "." + member.name;
            else name = "obj." + member.name;

            const auto& prop_html_name = app::toString("%1_%2", member.table, member.name);
            const auto& prop_html_anchor = app::toString("%1_%2", member.table, member.name);
            const auto& prop_return = app::ParseLuaDocTypeString(member.ret);
            const auto& prop_desc = member.desc;
            const auto& prop_name = name;

            stream << QString(
R"(<div class="member" name="%1" id="%2">
   <div class="signature">
      <span class="return">%3 </span>
      <span class="method">%4 </span>
   </div>
   <div class="description">%5</div>
</div>
)").arg(prop_html_name)
   .arg(prop_html_anchor)
   .arg(prop_return)
   .arg(prop_name)
   .arg(prop_desc);
        }
    } // for

    stream << R"(
</body>
</html>
)";

    stream.flush();
    return html;
}

QVariant LuaDocTableModel::data(const QModelIndex& index, int role) const
{
    const auto& doc = GetDocItem(index);
    if (mMode == Mode::HelpView)
    {
        if (role == Qt::DisplayRole)
        {
            if (index.column() == 0) return doc.table;
            else if (index.column() == 1) return app::toString(doc.type);
            else if (index.column() == 2) return doc.name;
            else if (index.column() == 3) return doc.desc;
        }
        else if (role == Qt::DecorationRole && index.column() == 1)
        {
            if (doc.type == app::LuaMemberType::Function ||
                doc.type == app::LuaMemberType::Method ||
                doc.type == app::LuaMemberType::MetaMethod)
                return QIcon("icons:function.png");
            else return QIcon("icons:bullet_red.png");
        }
    }
    else if (mMode == Mode::CodeCompletion)
    {
        if (role == Qt::DisplayRole)
        {
            if (index.column() == 0) return app::toString(doc.type);
            else if (index.column() == 1) return doc.name;
            else if (index.column() == 2) return app::FormatArgHelp(doc, LuaHelpStyle::FunctionCallFormat, LuaHelpFormat::PlainText);
        }
        else if (role == Qt::DecorationRole && index.column() == 0)
        {
            if (doc.type == app::LuaMemberType::Function ||
                doc.type == app::LuaMemberType::Method ||
                doc.type == app::LuaMemberType::MetaMethod)
                return QIcon("icons:function.png");
            else return QIcon("icons:bullet_red.png");
        }
    }
    return {};
}

QVariant LuaDocTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role == Qt::DisplayRole && orientation == Qt::Horizontal)
    {
        if (mMode == Mode::HelpView)
        {
            if (section == 0) return "Table";
            else if (section == 1) return "Type";
            else if (section == 2) return "Member";
            else if (section == 3) return "Desc";
        }
        else if (mMode == Mode::CodeCompletion)
        {
            if (section == 0) return "Type";
            else if (section == 1) return "Member";
            else if (section == 2) return "Args";
        }
    }
    return {};
}
int LuaDocTableModel::rowCount(const QModelIndex&) const
{
    return static_cast<int>(app::GetNumLuaMethodDocs() + mDynamicCompletions.size());
}

int LuaDocTableModel::columnCount(const QModelIndex&) const
{
    if (mMode == Mode::HelpView)
        return 4;
    else if (mMode ==Mode::CodeCompletion)
        return 3;
    else BUG("Unknown table mode");
}

const LuaMemberDoc& LuaDocTableModel::GetDocItem(size_t index) const
{
    const auto num_static_docs = app::GetNumLuaMethodDocs();
    const auto num_dynamic_docs = mDynamicCompletions.size();
    if (index >= num_static_docs)
    {
        const auto dynamic_index = index - num_static_docs;
        ASSERT(dynamic_index < mDynamicCompletions.size());
        return mDynamicCompletions[dynamic_index];
    }
    return GetLuaMethodDoc(index);
}

const LuaMemberDoc& LuaDocTableModel::GetDocItem(const QModelIndex& index) const
{
    ASSERT(index.row() >= 0);
    return GetDocItem(index.row());
}

void LuaDocModelProxy::SetFindFilter(const QString& filter)
{
    mFindString = filter.toUpper();
}
void LuaDocModelProxy::SetTableNameFilter(const QString& name)
{
    mTableName = name;
}

void LuaDocModelProxy::SetFieldNameFilter(const QString& name)
{
    mFieldName = name;
}

bool LuaDocModelProxy::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    // do the fastest test up front before doing any string
    // based filter testing.
    const auto& doc = mModel->GetDocItem(row);
    if (!mBits.test(doc.type))
        return false;

    bool find_string_match = true;
    bool table_name_string_match = true;
    bool field_name_string_match = true;
    if (!mFindString.isEmpty())
    {
        find_string_match = doc.name.contains(mFindString, Qt::CaseInsensitive) ||
                            doc.desc.contains(mFindString, Qt::CaseInsensitive) ||
                            doc.table.contains(mFindString, Qt::CaseInsensitive);
    }
    if (!mTableName.isEmpty())
    {
        table_name_string_match = doc.table.endsWith(mTableName, Qt::CaseSensitive);
    }
    if (!mFieldName.isEmpty())
    {
        // if we're trying to complete something like 'vector.x' then we want the
        // completion to find the x property exactly. otherwise hope that that the
        // longer field name helps to make it non-ambiguous to the user.
        const auto casing = mFieldName.size() == 1 ? Qt::CaseSensitive
                                                   : Qt::CaseInsensitive;
        field_name_string_match = doc.name.startsWith(mFieldName, casing);
    }
    return find_string_match && table_name_string_match && field_name_string_match;
}


} // namespace
