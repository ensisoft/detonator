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
#  include <neargye/magic_enum.hpp>
#include "warnpop.h"

#include <bitset>
#include <string>

#include "engine/c4_glue.h"
#include "script/native.h"
#include "wdk/bitflag.h"
#include "wdk/keys.h"
#include "wdk/system.h"

// The window system's keys, modifiers and mouse buttons for the C4 scripts, the counterpart of lua_wdk.cpp.
//
// Where Lua has the tables of numbers (wdk.Keys, wdk.Mods, wdk.Buttons) and the functions take integers, C4 has the
// enums of C++ (KeySymbol, KeyModifier, MouseButton) and the functions take them: a typo is a compile error and there is
// no number that is not a key. The modifiers of an event are a set of bits, an unsigned that
// the functions that take it (ModBitStr, TestMod) read with the modifiers as the bits.
namespace engine {
namespace {

using KeyBitSet = std::bitset<96>;

// --- the functions of the library ---
std::string WdkKeyStr(wdk::Keysym key)        { return std::string(magic_enum::enum_name(key)); }
std::string WdkBtnStr(wdk::MouseButton button) { return std::string(magic_enum::enum_name(button)); }
std::string WdkModStr(wdk::Keymod mod)        { return std::string(magic_enum::enum_name(mod)); }

wdk::bitflag<wdk::Keymod> ModsFromBits(unsigned bits)
{
    wdk::bitflag<wdk::Keymod> mods;
    mods.set_from_value(static_cast<decltype(mods.value())>(bits));
    return mods;
}

std::string WdkModBitStr(unsigned bits)
{
    const auto mods = ModsFromBits(bits);
    std::string ret;
    if (mods.test(wdk::Keymod::Control))
        ret += "Ctrl+";
    if (mods.test(wdk::Keymod::Shift))
        ret += "Shift+";
    if (mods.test(wdk::Keymod::Alt))
        ret += "Alt+";
    if (!ret.empty())
        ret.pop_back();
    return ret;
}

bool WdkTestKeyDown(wdk::Keysym key)
{
#if defined(WEBASSEMBLY)
    script::RaiseError("wdk.TestKeyDown is not available in WASM.");
    return false;
#else
    return wdk::TestKeyDown(key);
#endif
}

bool WdkTestMod(unsigned bits, wdk::Keymod mod)
{ return ModsFromBits(bits).test(mod); }

// --- KeyBitSet ---
void KeysSet(KeyBitSet& bits, wdk::Keysym key, bool on)   { bits[static_cast<unsigned>(key)] = on; }
bool KeysTest(const KeyBitSet& bits, wdk::Keysym key)      { return bits[static_cast<unsigned>(key)]; }
bool KeysAnyBit(const KeyBitSet& bits)                     { return bits.any(); }
void KeysClear(KeyBitSet& bits)                            { bits.reset(); }
KeyBitSet KeysAnd(const KeyBitSet& lhs, const KeyBitSet& rhs) { return lhs & rhs; }
KeyBitSet KeysOr(const KeyBitSet& lhs, const KeyBitSet& rhs)  { return lhs | rhs; }
// (a key is the set that has only that key)
KeyBitSet KeysAndKey(const KeyBitSet& bits, wdk::Keysym key)
{
    KeyBitSet tmp;
    tmp[static_cast<unsigned>(key)] = true;
    return bits & tmp;
}
KeyBitSet KeysOrKey(const KeyBitSet& bits, wdk::Keysym key)
{
    KeyBitSet tmp;
    tmp[static_cast<unsigned>(key)] = true;
    return bits | tmp;
}

} // namespace

void BindC4Wdk(script::Registry& registry)
{
    using script::Operator;
    using script::Usage;

    // The enums: KeySymbol.KeyA, KeyModifier.Control, MouseButton.Left
    registry.BindEnum<wdk::Keysym>("KeySymbol");
    registry.BindEnum<wdk::Keymod>("KeyModifier");
    registry.BindEnum<wdk::MouseButton>("MouseButton");

    registry.BindFunction<&WdkKeyStr>("wdk", "KeyStr");
    registry.BindFunction<&WdkBtnStr>("wdk", "BtnStr");
    registry.BindFunction<&WdkModStr>("wdk", "ModStr");
    registry.BindFunction<&WdkModBitStr>("wdk", "ModBitStr");
    registry.BindFunction<&WdkTestKeyDown>("wdk", "TestKeyDown");
    registry.BindFunction<&WdkTestMod>("wdk", "TestMod");

    // A set of keys: a value, assigning or passing it copies.
    registry.BindClass<KeyBitSet>("KeyBitSet", Usage::Value);
    registry.BindConstructor<KeyBitSet>();
    registry.BindMethod<&KeysSet>("KeyBitSet.Set");
    registry.BindMethod<&KeysTest>("KeyBitSet.Test");
    registry.BindMethod<&KeysAnyBit>("KeyBitSet.AnyBit");
    registry.BindMethod<&KeysClear>("KeyBitSet.Clear");
    registry.BindOperator<&KeysAnd>(Operator::BitAnd);
    registry.BindOperator<&KeysAndKey>(Operator::BitAnd);
    registry.BindOperator<&KeysOr>(Operator::BitOr);
    registry.BindOperator<&KeysOrKey>(Operator::BitOr);
}

} // namespace engine
