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
#  include <neargye/magic_enum.hpp>
#include "warnpop.h"

#include <cstdint>
#include <string>
#include <tuple>

#include "base/box.h"
#include "base/color4f.h"
#include "base/easing.h"
#include "base/logging.h"
#include "base/math.h"
#include "base/random.h"
#include "base/trace.h"
#include "base/types.h"
#include "engine/c4_glue.h"
#include "script/native.h"

// The base library of the engine for the C4 scripts, the counterpart of lua_base.cpp: logging, tracing, easing, the
// math functions that are not in the script's own math library and the small types of the geometry and the color. The
// types are values: a script makes them (FPoint(1.0, 2.0)) and the natives take and give copies.
//
// A value is copied when it is assigned to another variable or passed to a function of the script.
namespace engine {
namespace {

// --- logging ---
// (the functions have the name of the Lua's base table, the message is a string of the script)
void LogDebug(const std::string& message) { DEBUG(message); }
void LogWarn(const std::string& message)  { WARN(message); }
void LogError(const std::string& message) { ERROR(message); }
void LogInfo(const std::string& message)  { INFO(message); }

// --- math ---
// (the types of the script's numbers: int is int32_t and unsigned is uint32_t)
float MathWrapFloat(float min, float max, float value)             { return math::wrap(min, max, value); }
double MathWrapDouble(double min, double max, double value)         { return math::wrap(min, max, value); }
int32_t MathWrapInt(int32_t min, int32_t max, int32_t value)        { return math::wrap(min, max, value); }
uint32_t MathWrapUnsigned(uint32_t min, uint32_t max, uint32_t value) { return math::wrap(min, max, value); }
float MathClampFloat(float min, float max, float value)            { return math::clamp(min, max, value); }
double MathClampDouble(double min, double max, double value)        { return math::clamp(min, max, value); }
int32_t MathClampInt(int32_t min, int32_t max, int32_t value)       { return math::clamp(min, max, value); }
uint32_t MathClampUnsigned(uint32_t min, uint32_t max, uint32_t value) { return math::clamp(min, max, value); }

// --- from the Lua's util table: lerp, rand and signum are in the base library of C4 ---
// (the vectors have math.lerp too, that is the function of glm. The functions here are the ones of Lua, with the color)
float UtilLerpFloat(float y0, float y1, float t)                          { return math::lerp(y0, y1, t); }
// (the time and the values that need the precision are doubles in C4. The interpolant is a float, as everywhere)
double UtilLerpDouble(double y0, double y1, float t)                      { return math::lerp(y0, y1, t); }
glm::vec2 UtilLerpVec2(const glm::vec2& y0, const glm::vec2& y1, float t)  { return math::lerp(y0, y1, t); }
glm::vec3 UtilLerpVec3(const glm::vec3& y0, const glm::vec3& y1, float t)  { return math::lerp(y0, y1, t); }
glm::vec4 UtilLerpVec4(const glm::vec4& y0, const glm::vec4& y1, float t)  { return math::lerp(y0, y1, t); }
base::Color4f UtilLerpColor(const base::Color4f& y0, const base::Color4f& y1, float t) { return math::lerp(y0, y1, t); }
// a number between min and max (both can be returned for the integers), min when max is not above it
float UtilRandFloat(float min, float max)                                  { return base::rand(min, max); }
double UtilRandDouble(double min, double max)                              { return base::rand(min, max); }
int32_t UtilRandInt(int32_t min, int32_t max)                              { return base::rand(min, max); }
uint32_t UtilRandUnsigned(uint32_t min, uint32_t max)                      { return base::rand(min, max); }
// -1, 0 or 1
int32_t UtilSignumFloat(float value)                                       { return math::signum(value); }
int32_t UtilSignumDouble(double value)                                     { return math::signum(value); }
int32_t UtilSignumInt(int32_t value)                                       { return math::signum(value); }

// --- easing ---
float EasingEase(float t, easing::Curve curve) { return easing::Ease(t, curve); }

// --- tracing ---
void TraceMarker(const std::string& text)                  { base::TraceMarker(text); }
void TraceMarkerAt(const std::string& text, uint32_t index) { base::TraceMarker(text, index); }
void TraceComment(const std::string& text)                  { base::TraceComment(text); }
void TraceCommentAt(const std::string& text, uint32_t index) { base::TraceComment(text, index); }
void TraceLeave(uint32_t index)                            { base::TraceEndScope(index); }
void TraceEvent(const std::string& name)                   { base::TraceEvent(name); }
// Start a scope and give its index to the script so that it can leave it. Zero when nothing is traced.
uint32_t TraceEnter(const std::string& scope)
{
    if (!base::IsTracingEnabled())
        return 0u;
    auto* tracer = base::GetThreadTrace();
    if (!tracer)
        return 0u;
    const char* name = tracer->StoreString(scope);
    return tracer->BeginScope(name);
}
uint32_t TraceEnterWithComment(const std::string& scope, const std::string& comment)
{
    if (!base::IsTracingEnabled())
        return 0u;
    auto* tracer = base::GetThreadTrace();
    if (!tracer)
        return 0u;
    const char* name = tracer->StoreString(scope);
    const auto index = tracer->BeginScope(name);
    tracer->Comment(comment, index);
    return index;
}

// --- FPoint ---
float PointDistance(const base::FPoint& lhs, const base::FPoint& rhs)       { return base::Distance(lhs, rhs); }
float PointSquareDistance(const base::FPoint& lhs, const base::FPoint& rhs) { return base::SquareDistance(lhs, rhs); }
std::string PointToString(const base::FPoint& point)                       { return base::ToString(point); }
base::FPoint PointAdd(const base::FPoint& lhs, const base::FPoint& rhs)     { return lhs + rhs; }
base::FPoint PointSub(const base::FPoint& lhs, const base::FPoint& rhs)     { return lhs - rhs; }
base::FPoint PointScale(const base::FPoint& point, float scale)             { return point * scale; }
base::FPoint PointScaleLeft(float scale, const base::FPoint& point)         { return scale * point; }
glm::vec2 PointToVector(const base::FPoint& point)                         { return glm::vec2(point.GetX(), point.GetY()); }

// --- FSize ---
std::string SizeToString(const base::FSize& size)                       { return base::ToString(size); }
base::FSize SizeAdd(const base::FSize& lhs, const base::FSize& rhs)      { return lhs + rhs; }
base::FSize SizeSub(const base::FSize& lhs, const base::FSize& rhs)      { return lhs - rhs; }
base::FSize SizeScale(const base::FSize& size, float scale)              { return size * scale; }
base::FSize SizeScaleLeft(float scale, const base::FSize& size)          { return scale * size; }
glm::vec2 SizeToVector(const base::FSize& size)                         { return glm::vec2(size.GetWidth(), size.GetHeight()); }

// --- FRect ---
// (the C++ has the arguments as a point, a size or two numbers, the scripts also have a vector)
std::string RectToString(const base::FRect& rect)                   { return base::ToString(rect); }
void RectResizeVector(base::FRect& rect, const glm::vec2& size)     { rect.Resize(size.x, size.y); }
void RectGrowVector(base::FRect& rect, const glm::vec2& size)       { rect.Grow(size.x, size.y); }
void RectMoveVector(base::FRect& rect, const glm::vec2& pos)        { rect.Move(pos.x, pos.y); }
void RectTranslateVector(base::FRect& rect, const glm::vec2& pos)   { rect.Translate(pos.x, pos.y); }
bool RectTestPointVector(const base::FRect& rect, const glm::vec2& pos) { return rect.TestPoint(pos.x, pos.y); }
base::FPoint RectMapToGlobalVector(const base::FRect& rect, const glm::vec2& pos) { return rect.MapToGlobal(pos.x, pos.y); }
base::FPoint RectMapToLocalVector(const base::FRect& rect, const glm::vec2& pos)  { return rect.MapToLocal(pos.x, pos.y); }
base::FRect RectCombine(const base::FRect& lhs, const base::FRect& rhs)    { return base::Union<float>(lhs, rhs); }
base::FRect RectIntersect(const base::FRect& lhs, const base::FRect& rhs)  { return base::Intersect<float>(lhs, rhs); }
bool RectTestIntersect(const base::FRect& lhs, const base::FRect& rhs)     { return base::DoesIntersect(lhs, rhs); }

// --- FBox ---
// (Reset has default arguments in C++, the script has the two forms)
void BoxResetDefault(base::FBox& box)                      { box.Reset(); }
void BoxReset(base::FBox& box, float width, float height)  { box.Reset(width, height); }

// --- Color4f ---
std::string ColorToString(const base::Color4f& color)           { return base::ToString(color); }
std::string ColorToHex(const base::Color4f& color)              { return base::ToHex(color); }
base::Color4f ColorMultiply(const base::Color4f& color, float value) { return color * value; }
base::Color4f ColorDivide(const base::Color4f& color, float value)   { return color / value; }
void ColorSetRed(base::Color4f& color, float value)             { color.SetRed(value); }
void ColorSetGreen(base::Color4f& color, float value)           { color.SetGreen(value); }
void ColorSetBlue(base::Color4f& color, float value)            { color.SetBlue(value); }
void ColorSetAlpha(base::Color4f& color, float value)           { color.SetAlpha(value); }
void ColorSetColor(base::Color4f& color, base::Color value)     { color = base::Color4f(value); }
// the color is changed when the text is a color, true then
bool ColorSetFromHex(base::Color4f& color, const std::string& text)
{
    base::Color4f value;
    if (!base::FromHex(text, &value))
        return false;
    color = value;
    return true;
}

// The color from the text, like the Lua's Color4f.FromHex that gives nil when the text isn't a color. A value can't be
// nil in C4 so the first value says if the text was a color (the color is then the default one).
std::tuple<bool, base::Color4f> ColorFromHex(const std::string& text)
{
    base::Color4f value;
    if (!base::FromHex(text, &value))
        return {false, base::Color4f()};
    return {true, value};
}

// The color by the name of the value of the Color enum ('Red'). The first value says if the name is one of
// the colors (the color is then the default one).
std::tuple<bool, base::Color4f> ColorFromString(const std::string& name)
{
    const auto color = magic_enum::enum_cast<base::Color>(name);
    if (!color.has_value())
        return {false, base::Color4f()};
    return {true, base::Color4f(color.value())};
}

void BindLogging(script::Registry& registry)
{
    registry.BindFunction<&LogDebug>("base", "debug");
    registry.BindFunction<&LogWarn>("base", "warn");
    registry.BindFunction<&LogError>("base", "error");
    registry.BindFunction<&LogInfo>("base", "info");
}

void BindMath(script::Registry& registry)
{
    // (they are in the library "base" like in Lua, not in "math")
    registry.BindFunction<&MathWrapFloat>("base", "wrap");
    registry.BindFunction<&MathWrapDouble>("base", "wrap");
    registry.BindFunction<&MathWrapInt>("base", "wrap");
    registry.BindFunction<&MathWrapUnsigned>("base", "wrap");
    registry.BindFunction<&MathClampFloat>("base", "clamp");
    registry.BindFunction<&MathClampDouble>("base", "clamp");
    registry.BindFunction<&MathClampInt>("base", "clamp");
    registry.BindFunction<&MathClampUnsigned>("base", "clamp");
}

void BindUtil(script::Registry& registry)
{
    // The functions of the util table of Lua that are in the base library in C4.
    registry.BindFunction<&UtilLerpFloat>("base", "lerp");
    registry.BindFunction<&UtilLerpDouble>("base", "lerp");
    registry.BindFunction<&UtilLerpVec2>("base", "lerp");
    registry.BindFunction<&UtilLerpVec3>("base", "lerp");
    registry.BindFunction<&UtilLerpVec4>("base", "lerp");
    registry.BindFunction<&UtilLerpColor>("base", "lerp");
    registry.BindFunction<&UtilRandFloat>("base", "rand");
    registry.BindFunction<&UtilRandDouble>("base", "rand");
    registry.BindFunction<&UtilRandInt>("base", "rand");
    registry.BindFunction<&UtilRandUnsigned>("base", "rand");
    registry.BindFunction<&UtilSignumFloat>("base", "signum");
    registry.BindFunction<&UtilSignumDouble>("base", "signum");
    registry.BindFunction<&UtilSignumInt>("base", "signum");
}

void BindEasingAndTrace(script::Registry& registry)
{
    // The curves are the enum Easing.Curve (BindEngineEnums). There is no lerp for the same reason as in the Lua: the
    // combinations of the types of the values and the curves would be too many, the script does the math with ease().
    registry.BindFunction<&EasingEase>("easing", "ease");

    registry.BindFunction<&TraceMarker>("trace", "marker");
    registry.BindFunction<&TraceMarkerAt>("trace", "marker");
    registry.BindFunction<&TraceComment>("trace", "comment");
    registry.BindFunction<&TraceCommentAt>("trace", "comment");
    registry.BindFunction<&TraceEnter>("trace", "enter");
    registry.BindFunction<&TraceEnterWithComment>("trace", "enter");
    registry.BindFunction<&TraceLeave>("trace", "leave");
    registry.BindFunction<&TraceEvent>("trace", "event");
}

void BindGeometry(script::Registry& registry)
{
    using script::Overload;
    using script::Usage;
    using script::Operator;

    // --- FPoint ---
    registry.BindClass<base::FPoint>("FPoint", Usage::Value);
    registry.BindConstructor<base::FPoint>();
    registry.BindConstructor<base::FPoint, float, float>();
    registry.BindMethod<&base::FPoint::GetX>("FPoint.GetX");
    registry.BindMethod<&base::FPoint::GetY>("FPoint.GetY");
    registry.BindMethod<&base::FPoint::SetX>("FPoint.SetX");
    registry.BindMethod<&base::FPoint::SetY>("FPoint.SetY");
    registry.BindMethod<&PointDistance>("FPoint.Distance");
    registry.BindMethod<&PointSquareDistance>("FPoint.SquareDistance");
    registry.BindMethod<&PointToString>("FPoint.ToString");
    registry.BindMethod<&PointToVector>("FPoint.ToVector");
    registry.BindOperator<&PointToString>(Operator::ToString);
    registry.BindOperator<&PointAdd>(Operator::Add);
    registry.BindOperator<&PointSub>(Operator::Sub);
    registry.BindOperator<&PointScale>(Operator::Mul);
    registry.BindOperator<&PointScaleLeft>(Operator::Mul);

    // --- FSize ---
    registry.BindClass<base::FSize>("FSize", Usage::Value);
    registry.BindConstructor<base::FSize>();
    registry.BindConstructor<base::FSize, float, float>();
    registry.BindMethod<&base::FSize::GetWidth>("FSize.GetWidth");
    registry.BindMethod<&base::FSize::GetHeight>("FSize.GetHeight");
    registry.BindMethod<&base::FSize::IsZero>("FSize.IsZero");
    registry.BindMethod<&SizeToString>("FSize.ToString");
    registry.BindMethod<&SizeToVector>("FSize.ToVector");
    registry.BindOperator<&SizeToString>(Operator::ToString);
    registry.BindOperator<&SizeAdd>(Operator::Add);
    registry.BindOperator<&SizeSub>(Operator::Sub);
    registry.BindOperator<&SizeScale>(Operator::Mul);
    registry.BindOperator<&SizeScaleLeft>(Operator::Mul);

    // --- FRect ---
    registry.BindClass<base::FRect>("FRect", Usage::Value);
    registry.BindConstructor<base::FRect>();
    registry.BindConstructor<base::FRect, float, float, float, float>();
    registry.BindMethod<&base::FRect::GetX>("FRect.GetX");
    registry.BindMethod<&base::FRect::GetY>("FRect.GetY");
    registry.BindMethod<&base::FRect::GetWidth>("FRect.GetWidth");
    registry.BindMethod<&base::FRect::GetHeight>("FRect.GetHeight");
    registry.BindMethod<&base::FRect::SetX>("FRect.SetX");
    registry.BindMethod<&base::FRect::SetY>("FRect.SetY");
    registry.BindMethod<&base::FRect::SetWidth>("FRect.SetWidth");
    registry.BindMethod<&base::FRect::SetHeight>("FRect.SetHeight");
    registry.BindMethod<&base::FRect::IsEmpty>("FRect.IsEmpty");
    registry.BindMethod<&RectToString>("FRect.ToString");
    registry.BindOperator<&RectToString>(Operator::ToString);

    registry.BindMethod<Overload<void(float, float) noexcept>(&base::FRect::Resize)>("FRect.Resize");
    registry.BindMethod<Overload<void(const base::FSize&) noexcept>(&base::FRect::Resize)>("FRect.Resize");
    registry.BindMethod<&RectResizeVector>("FRect.Resize");
    registry.BindMethod<Overload<void(float, float) noexcept>(&base::FRect::Grow)>("FRect.Grow");
    registry.BindMethod<Overload<void(const base::FSize&) noexcept>(&base::FRect::Grow)>("FRect.Grow");
    registry.BindMethod<&RectGrowVector>("FRect.Grow");
    registry.BindMethod<Overload<void(float, float) noexcept>(&base::FRect::Move)>("FRect.Move");
    registry.BindMethod<Overload<void(const base::FPoint&) noexcept>(&base::FRect::Move)>("FRect.Move");
    registry.BindMethod<&RectMoveVector>("FRect.Move");
    registry.BindMethod<Overload<void(float, float) noexcept>(&base::FRect::Translate)>("FRect.Translate");
    registry.BindMethod<Overload<void(const base::FPoint&) noexcept>(&base::FRect::Translate)>("FRect.Translate");
    registry.BindMethod<&RectTranslateVector>("FRect.Translate");

    registry.BindMethod<Overload<bool(float, float) const noexcept>(&base::FRect::TestPoint)>("FRect.TestPoint");
    registry.BindMethod<Overload<bool(const base::FPoint&) const noexcept>(&base::FRect::TestPoint)>("FRect.TestPoint");
    registry.BindMethod<&RectTestPointVector>("FRect.TestPoint");
    registry.BindMethod<Overload<base::FPoint(float, float) const noexcept>(&base::FRect::MapToGlobal)>("FRect.MapToGlobal");
    registry.BindMethod<Overload<base::FPoint(const base::FPoint&) const noexcept>(&base::FRect::MapToGlobal)>("FRect.MapToGlobal");
    registry.BindMethod<&RectMapToGlobalVector>("FRect.MapToGlobal");
    registry.BindMethod<Overload<base::FPoint(float, float) const noexcept>(&base::FRect::MapToLocal)>("FRect.MapToLocal");
    registry.BindMethod<Overload<base::FPoint(const base::FPoint&) const noexcept>(&base::FRect::MapToLocal)>("FRect.MapToLocal");
    registry.BindMethod<&RectMapToLocalVector>("FRect.MapToLocal");

    // (the quadrants and the corners are four values: FRect a, FRect b, FRect c, FRect d = rect:GetQuadrants())
    registry.BindMethod<&base::FRect::GetQuadrants>("FRect.GetQuadrants");
    registry.BindMethod<&base::FRect::GetCorners>("FRect.GetCorners");
    registry.BindMethod<&base::FRect::GetCenter>("FRect.GetCenter");
    registry.BindMethod<&base::FRect::GetPosition>("FRect.GetPosition");
    registry.BindMethod<&base::FRect::GetSize>("FRect.GetSize");
    registry.BindMethod<&RectCombine>("FRect.Combine");
    registry.BindMethod<&RectIntersect>("FRect.Intersect");
    registry.BindMethod<&RectTestIntersect>("FRect.TestIntersect");
    // the same as the free functions of the base library: base.TestRectIntersection(a, b) ...
    registry.BindFunction<&RectTestIntersect>("base", "TestRectIntersection");
    registry.BindFunction<&RectIntersect>("base", "IntersectRect");
    registry.BindFunction<&RectCombine>("base", "CombineRect");
    registry.BindFunction<&PointDistance>("base", "PointDistance");
    registry.BindFunction<&PointSquareDistance>("base", "PointSquareDistance");
}

void BindBox(script::Registry& registry)
{
    using script::Usage;

    // FBox (from the util table of Lua): a rectangle that also has an orientation, the four corners. A value type.
    // FBox(), FBox(width, height), FBox(matrix, width, height) and FBox(matrix) (the matrix transforms the unit box)
    registry.BindClass<base::FBox>("FBox", Usage::Value);
    registry.BindConstructor<base::FBox>();
    registry.BindConstructor<base::FBox, float, float>();
    registry.BindConstructor<base::FBox, glm::mat4, float, float>();
    registry.BindConstructor<base::FBox, glm::mat4>();
    // (the ones that Lua doesn't have) FBox(x, y, width, height), FBox(matrix, x, y, width, height), FBox(matrix, rect)
    registry.BindConstructor<base::FBox, float, float, float, float>();
    registry.BindConstructor<base::FBox, glm::mat4, float, float, float, float>();
    registry.BindConstructor<base::FBox, glm::mat4, base::FRect>();
    registry.BindMethod<&base::FBox::GetWidth>("FBox.GetWidth");
    registry.BindMethod<&base::FBox::GetHeight>("FBox.GetHeight");
    registry.BindMethod<&base::FBox::GetTopLeft>("FBox.GetTopLeft");
    registry.BindMethod<&base::FBox::GetTopRight>("FBox.GetTopRight");
    // (the Lua binds this one to GetTopRight by mistake)
    registry.BindMethod<&base::FBox::GetBotRight>("FBox.GetBotRight");
    registry.BindMethod<&base::FBox::GetBotLeft>("FBox.GetBotLeft");
    registry.BindMethod<&base::FBox::GetCenter>("FBox.GetCenter");
    registry.BindMethod<&base::FBox::GetSize>("FBox.GetSize");
    registry.BindMethod<&base::FBox::GetRotation>("FBox.GetRotation");
    // (the ones that Lua doesn't have)
    registry.BindMethod<&base::FBox::GetArea>("FBox.GetArea");
    registry.BindMethod<&base::FBox::GetBoundingRect>("FBox.GetBoundingRect");
    registry.BindMethod<&base::FBox::Transform>("FBox.Transform");
    registry.BindMethod<&BoxResetDefault>("FBox.Reset");
    registry.BindMethod<&BoxReset>("FBox.Reset");
}

void BindColor(script::Registry& registry)
{
    using script::Usage;
    using script::Operator;

    // The names of the colors: Color.Red
    registry.BindEnum<base::Color>("Color");

    registry.BindClass<base::Color4f>("Color4f", Usage::Value);
    // Color4f(), Color4f(1.0, 0.5, 0.0, 1.0) (the channels are 0.0 ... 1.0),
    // Color4f(255, 128, 0, 255) (the channels are 0 ... 255) and Color4f(Color.Red)
    registry.BindConstructor<base::Color4f>();
    registry.BindConstructor<base::Color4f, float, float, float, float>();
    registry.BindConstructor<base::Color4f, int, int, int, int>();
    registry.BindConstructor<base::Color4f, base::Color>();
    registry.BindMethod<&ColorToHex>("Color4f.ToHexStr");
    registry.BindMethod<&base::Color4f::Red>("Color4f.GetRed");
    registry.BindMethod<&base::Color4f::Green>("Color4f.GetGreen");
    registry.BindMethod<&base::Color4f::Blue>("Color4f.GetBlue");
    registry.BindMethod<&base::Color4f::Alpha>("Color4f.GetAlpha");
    registry.BindMethod<&ColorSetRed>("Color4f.SetRed");
    registry.BindMethod<&ColorSetGreen>("Color4f.SetGreen");
    registry.BindMethod<&ColorSetBlue>("Color4f.SetBlue");
    registry.BindMethod<&ColorSetAlpha>("Color4f.SetAlpha");
    registry.BindMethod<&ColorSetColor>("Color4f.SetColor");
    registry.BindMethod<&ColorSetFromHex>("Color4f.SetFromHex");
    // bool ok, Color4f color = base.ColorFromHex('#ff8800')
    registry.BindFunction<&ColorFromHex>("base", "ColorFromHex");
    // bool ok, Color4f color = base.ColorFromString('Red')
    registry.BindFunction<&ColorFromString>("base", "ColorFromString");
    registry.BindMethod<&ColorToString>("Color4f.ToString");
    registry.BindOperator<&ColorToString>(Operator::ToString);
    registry.BindOperator<&ColorMultiply>(Operator::Mul);
    registry.BindOperator<&ColorDivide>(Operator::Div);
}

} // namespace

void BindC4Base(script::Registry& registry)
{
    BindLogging(registry);
    BindMath(registry);
    BindEasingAndTrace(registry);
    BindGeometry(registry);
    BindBox(registry);
    BindColor(registry);
    // (after the color, one of its functions returns it)
    BindUtil(registry);
}

} // namespace engine
