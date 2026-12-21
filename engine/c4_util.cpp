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
#  include <boost/random/mersenne_twister.hpp>
#  include <boost/random/uniform_int_distribution.hpp>
#  include <boost/random/uniform_real_distribution.hpp>
#  include <glm/glm.hpp>
#include "warnpop.h"

#include <chrono>
#include <cstdint>
#include <limits>
#include <string>

#include "base/math.h"
#include "base/types.h"
#include "base/utility.h"
#include "engine/c4_glue.h"
#include "script/native.h"

// The util library of the engine for the C4 scripts, the counterpart of lua_util.cpp. What is here is the
// freestanding functions of the Lua's util table and the RandomEngine. (lerp, rand and signum are in the base library
// (c4_base.cpp) and so is FBox.)
//
// Not here: FormatString (a function that takes any number of arguments of any type: tostring and the concatenation
// do that in C4) and the array interfaces and Join (the lists are the built-in vector<T> of the language).
namespace engine {
namespace {

// The RandomEngine is the one of lua_util.cpp, with the unsigned numbers and the doubles added (NextUnsigned, NextDouble)
// and the types of C4 (int32_t and uint32_t).
//
// the problem with using a std random number generation is that
// the results may not be portable across implementations and it seems
// that the standard Lua math random stuff has this problem.
// http://lua-users.org/wiki/MathLibraryTutorial
// "... math.randomseed will call the underlying C function srand ..."
class RandomEngine {
public:
    void Seed(int32_t seed)
    { mTwister = boost::random::mt19937(seed); }
    int32_t NextInt()
    { return NextInt(std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()); }
    int32_t NextInt(int32_t min, int32_t max)
    {
        if (min >= max)
            return min;

        boost::random::uniform_int_distribution<int32_t> dist(min, max);
        return dist(mTwister);
    }
    float NextFloat(float min, float max)
    {
        if (min >= max)
            return min;

        boost::random::uniform_real_distribution<float> dist(min, max);
        return dist(mTwister);
    }
    // (not in the Lua's engine: the unsigned numbers and the doubles)
    uint32_t NextUnsigned(uint32_t min, uint32_t max)
    {
        if (min >= max)
            return min;

        boost::random::uniform_int_distribution<uint32_t> dist(min, max);
        return dist(mTwister);
    }
    double NextDouble(double min, double max)
    {
        if (min >= max)
            return min;

        boost::random::uniform_real_distribution<double> dist(min, max);
        return dist(mTwister);
    }
    static RandomEngine& Get()
    {
        static RandomEngine instance;
        return instance;
    }
    static void SeedGlobal(int32_t seed)
    {
        Get().Seed(seed);
    }
    static int32_t NextIntGlobal()
    {
        return Get().NextInt();
    }
    static int32_t NextIntGlobal(int32_t min, int32_t max)
    {
        return Get().NextInt(min, max);
    }
    static float NextFloatGlobal(float min, float max)
    {
        return Get().NextFloat(min, max);
    }
    static uint32_t NextUnsignedGlobal(uint32_t min, uint32_t max)
    {
        return Get().NextUnsigned(min, max);
    }
    static double NextDoubleGlobal(double min, double max)
    {
        return Get().NextDouble(min, max);
    }
private:
    boost::random::mt19937 mTwister;
};

// --- the RandomEngine of a script and the global one (a value: a copy has the same state, they give the same numbers) ---
int32_t EngineRandom(RandomEngine& engine)
{ return engine.NextInt(); }
int32_t EngineRandomInt(RandomEngine& engine, int32_t min, int32_t max)
{ return engine.NextInt(min, max); }
float EngineRandomFloat(RandomEngine& engine, float min, float max)
{ return engine.NextFloat(min, max); }
double EngineRandomDouble(RandomEngine& engine, double min, double max)
{ return engine.NextDouble(min, max); }
uint32_t EngineRandomUnsigned(RandomEngine& engine, uint32_t min, uint32_t max)
{ return engine.NextUnsigned(min, max); }

void UtilRandomSeed(int32_t seed)
{ RandomEngine::SeedGlobal(seed); }
int32_t UtilRandom()
{ return RandomEngine::NextIntGlobal(); }
int32_t UtilRandomInt(int32_t min, int32_t max)
{ return RandomEngine::NextIntGlobal(min, max); }
float UtilRandomFloat(float min, float max)
{ return RandomEngine::NextFloatGlobal(min, max); }
double UtilRandomDouble(double min, double max)
{ return RandomEngine::NextDoubleGlobal(min, max); }
uint32_t UtilRandomUnsigned(uint32_t min, uint32_t max)
{ return RandomEngine::NextUnsignedGlobal(min, max); }

// --- time ---
// The epoch of the clock is not specified (it depends on the platform: the Unix epoch with GCC, a counter from some
// point at boot with MSVC), so neither of these is a time of the day. They are for measuring the time that has gone
// between two calls: take both and subtract.
//
// The seconds are a double. The milliseconds are an unsigned, as the language has no 64 bit integer: the milliseconds
// since the epoch do not fit in 32 bits, so the value is the count modulo 2^32. It starts again from zero every 49.7 days
// (4294967296 ms) and the unsigned subtraction wraps around with it, so later - earlier is right as long as the two are
// less than 49.7 days apart.
double UtilGetSeconds()
{
    using clock = std::chrono::high_resolution_clock;
    const auto gone = clock::now().time_since_epoch();
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(gone);
    return us.count() / (1000.0 * 1000.0);
}
uint32_t UtilGetMilliseconds()
{
    using clock = std::chrono::high_resolution_clock;
    const auto gone = clock::now().time_since_epoch();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(gone);
    return static_cast<uint32_t>(static_cast<uint64_t>(ms.count()));
}

// --- vectors and matrices ---
glm::vec2 UtilToVec2(const base::FPoint& point)  { return glm::vec2(point.GetX(), point.GetY()); }
base::FPoint UtilToPoint(const glm::vec2& vec)   { return base::FPoint(vec.x, vec.y); }

bool DistanceIsLessVec2(const glm::vec2& target, const glm::vec2& current, float maximum)
{ return math::DistanceIsLess(target, current, maximum); }
bool DistanceIsLessPoint(const base::FPoint& target, const base::FPoint& current, float maximum)
{ return base::DistanceIsLess(target, current, maximum); }
bool DistanceIsLessOrEqualVec2(const glm::vec2& target, const glm::vec2& current, float maximum)
{ return math::DistanceIsLessOrEqual(target, current, maximum); }
bool DistanceIsLessOrEqualPoint(const base::FPoint& target, const base::FPoint& current, float maximum)
{ return base::DistanceIsLessOrEqual(target, current, maximum); }
bool DistanceIsMoreVec2(const glm::vec2& target, const glm::vec2& current, float minimum)
{ return math::DistanceIsMore(target, current, minimum); }
bool DistanceIsMorePoint(const base::FPoint& target, const base::FPoint& current, float minimum)
{ return base::DistanceIsMore(target, current, minimum); }
bool DistanceIsMoreOrEqualVec2(const glm::vec2& target, const glm::vec2& current, float minimum)
{ return math::DistanceIsMoreOrEqual(target, current, minimum); }
bool DistanceIsMoreOrEqualPoint(const base::FPoint& target, const base::FPoint& current, float minimum)
{ return base::DistanceIsMoreOrEqual(target, current, minimum); }

glm::vec2 UtilFindImpulse(const glm::vec2& current_velocity, const glm::vec2& target_velocity, float mass)
{
    // find the impulse I required in order to change current
    // velocity to target velocity.
    //
    // I = dM * = m * dV
    //
    // Impulse is the change in momentum which equals change in velocity * mass.
    //
    const auto& dV = target_velocity - current_velocity;
    return dV * mass;
}

glm::vec2 UtilScaleVector(const glm::vec2& vector, float magnitude)
{
    const auto length = glm::length(vector);
    const auto scaler = magnitude / length;
    return vector * scaler;
}

// --- the functions of base/math.h ---
// (they are overloaded, the wrappers say which one is bound. A function that is given a vec2 and gives a position, as
// TransformPosition does, gives a vec4 like the C++.)
float UtilDistance(const glm::vec2& a, const glm::vec2& b)         { return math::Distance(a, b); }
float UtilSquareDistance(const glm::vec2& a, const glm::vec2& b)   { return math::SquareDistance(a, b); }

glm::vec2 UtilComputePerpendicularVector(const glm::vec2& vector)   { return math::ComputePerpendicularVector(vector); }
glm::vec2 UtilComputePerpendicularVectorCW(const glm::vec2& vector) { return math::ComputePerpendicularVectorCW(vector); }

glm::vec3 UtilComputeNormal3(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) { return math::ComputeNormal(a, b, c); }
glm::vec2 UtilComputeNormal2(const glm::vec2& a, const glm::vec2& b)                       { return math::ComputeNormal(a, b); }
glm::vec3 UtilComputeNormalFast3(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) { return math::ComputeNormalFast(a, b, c); }
glm::vec2 UtilComputeNormalFast2(const glm::vec2& a, const glm::vec2& b)                       { return math::ComputeNormalFast(a, b); }

glm::vec4 UtilTransformPosition4(const glm::mat4& matrix, const glm::vec4& point) { return math::TransformPosition(matrix, point); }
glm::vec3 UtilTransformPosition3(const glm::mat4& matrix, const glm::vec3& point) { return math::TransformPosition(matrix, point); }
glm::vec4 UtilTransformPosition2(const glm::mat4& matrix, const glm::vec2& point) { return math::TransformPosition(matrix, point); }
glm::vec4 UtilTransformDirection4(const glm::mat4& matrix, const glm::vec4& direction) { return math::TransformDirection(matrix, direction); }
glm::vec3 UtilTransformDirection3(const glm::mat4& matrix, const glm::vec3& direction) { return math::TransformDirection(matrix, direction); }
glm::vec2 UtilTransformDirection2(const glm::mat4& matrix, const glm::vec2& direction) { return math::TransformDirection(matrix, direction); }
glm::vec4 UtilTransformNormal4(const glm::mat4& matrix, const glm::vec4& normal) { return math::TransformNormal(matrix, normal); }
glm::vec3 UtilTransformNormal3(const glm::mat4& matrix, const glm::vec3& normal) { return math::TransformNormal(matrix, normal); }
glm::vec2 UtilTransformNormal2(const glm::mat4& matrix, const glm::vec2& normal) { return math::TransformNormal(matrix, normal); }

// --- files and strings ---
std::string UtilRandomString(uint32_t length)    { return base::RandomString(length); }

} // namespace

void BindC4Util(script::Registry& registry)
{
    using script::Usage;

    // --- random numbers ---
    registry.BindClass<RandomEngine>("RandomEngine", Usage::Value);
    registry.BindConstructor<RandomEngine>();
    registry.BindMethod<&RandomEngine::Seed>("RandomEngine.Seed");
    registry.BindMethod<&EngineRandom>("RandomEngine.Random");
    registry.BindMethod<&EngineRandomInt>("RandomEngine.Random");
    registry.BindMethod<&EngineRandomFloat>("RandomEngine.Random");
    registry.BindMethod<&EngineRandomDouble>("RandomEngine.Random");
    registry.BindMethod<&EngineRandomUnsigned>("RandomEngine.Random");

    registry.BindFunction<&UtilRandomSeed>("util", "RandomSeed");
    registry.BindFunction<&UtilRandom>("util", "Random");
    registry.BindFunction<&UtilRandomInt>("util", "Random");
    registry.BindFunction<&UtilRandomFloat>("util", "Random");
    registry.BindFunction<&UtilRandomDouble>("util", "Random");
    registry.BindFunction<&UtilRandomUnsigned>("util", "Random");

    registry.BindFunction<&UtilGetSeconds>("util", "GetSeconds");
    registry.BindFunction<&UtilGetMilliseconds>("util", "GetMilliseconds");

    // --- vectors and matrices ---
    registry.BindFunction<&math::GetRotationFromMatrix>("util", "GetRotationFromMatrix");
    registry.BindFunction<&math::GetScaleFromMatrix>("util", "GetScaleFromMatrix");
    registry.BindFunction<&math::GetTranslationFromMatrix>("util", "GetTranslationFromMatrix");
    registry.BindFunction<&math::RotateVectorAroundZ>("util", "RotateVectorAroundZ");
    registry.BindFunction<&math::FindVectorRotationAroundZ>("util", "FindVectorRotationAroundZ");
    registry.BindFunction<&UtilToVec2>("util", "ToVec2");
    registry.BindFunction<&UtilToPoint>("util", "ToPoint");
    registry.BindFunction<&DistanceIsLessVec2>("util", "DistanceIsLess");
    registry.BindFunction<&DistanceIsLessPoint>("util", "DistanceIsLess");
    registry.BindFunction<&DistanceIsLessOrEqualVec2>("util", "DistanceIsLessOrEqual");
    registry.BindFunction<&DistanceIsLessOrEqualPoint>("util", "DistanceIsLessOrEqual");
    registry.BindFunction<&DistanceIsMoreVec2>("util", "DistanceIsMore");
    registry.BindFunction<&DistanceIsMorePoint>("util", "DistanceIsMore");
    registry.BindFunction<&DistanceIsMoreOrEqualVec2>("util", "DistanceIsMoreOrEqual");
    registry.BindFunction<&DistanceIsMoreOrEqualPoint>("util", "DistanceIsMoreOrEqual");
    registry.BindFunction<&UtilFindImpulse>("util", "FindImpulse");
    registry.BindFunction<&UtilScaleVector>("util", "ScaleVector");

    // --- the functions of base/math.h ---
    registry.BindFunction<&UtilDistance>("util", "Distance");
    registry.BindFunction<&UtilSquareDistance>("util", "SquareDistance");
    registry.BindFunction<&UtilComputePerpendicularVector>("util", "ComputePerpendicularVector");
    registry.BindFunction<&UtilComputePerpendicularVectorCW>("util", "ComputePerpendicularVectorCW");
    registry.BindFunction<&UtilComputeNormal3>("util", "ComputeNormal");
    registry.BindFunction<&UtilComputeNormal2>("util", "ComputeNormal");
    registry.BindFunction<&UtilComputeNormalFast3>("util", "ComputeNormalFast");
    registry.BindFunction<&UtilComputeNormalFast2>("util", "ComputeNormalFast");
    registry.BindFunction<&UtilTransformPosition4>("util", "TransformPosition");
    registry.BindFunction<&UtilTransformPosition3>("util", "TransformPosition");
    registry.BindFunction<&UtilTransformPosition2>("util", "TransformPosition");
    registry.BindFunction<&UtilTransformDirection4>("util", "TransformDirection");
    registry.BindFunction<&UtilTransformDirection3>("util", "TransformDirection");
    registry.BindFunction<&UtilTransformDirection2>("util", "TransformDirection");
    registry.BindFunction<&UtilTransformNormal4>("util", "TransformNormal");
    registry.BindFunction<&UtilTransformNormal3>("util", "TransformNormal");
    registry.BindFunction<&UtilTransformNormal2>("util", "TransformNormal");

    // --- files and strings ---
    registry.BindFunction<&base::JoinPath>("util", "JoinPath");
    registry.BindFunction<&base::FileExists>("util", "FileExists");
    registry.BindFunction<&UtilRandomString>("util", "RandomString");
}

} // namespace engine
