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

#include <string>
#include <tuple>
#include <variant>

#include "base/color4f.h"
#include "engine/c4_glue.h"
#include "engine/c4_uik.h"
#include "script/native.h"

// The UI for the C4 scripts, the counterpart of lua_uik.cpp.
//
// * The widgets are a class hierarchy: Widget is the root and Label, PushButton ... derive from it
//   (Registry::BindDerived). The methods of Widget work on every widget and a widget is cast to its own type
//   with `LabelRef label = widget as Label`, which is nil when the widget is something else. Lua makes
//   the objects of the right type already when the widget is looked up, C4 has a type that is checked.
// * The widgets and the window are scoped (Usage::Scoped): the UI owns them and closes a window or deletes a
//   widget when it likes, so a script has them while the function runs and cannot keep them in a variable.
// * A value that is one of several types (the value of a widget action, a style property) is a class with the
//   methods that tell which type it is and the methods that get it: IsInt/GetInt, IsFloat/GetFloat ...
//   Getting a type that the value doesn't have is a script error.
// * The style that a widget has depends on its content, so asking for one that it doesn't have is not a mistake
//   of the script: GetStyleProperty and GetStyleMaterial give the pair (found, value).
namespace engine {
namespace {

using script::scoped_ptr;

// --- a value that is one of several types ---
template<typename T> const char* VariantTypeName();
template<> const char* VariantTypeName<int>()               { return "an int"; }
template<> const char* VariantTypeName<float>()             { return "a float"; }
template<> const char* VariantTypeName<bool>()              { return "a bool"; }
template<> const char* VariantTypeName<std::string>()       { return "a string"; }
template<> const char* VariantTypeName<base::Color4f>()     { return "a Color4f"; }
template<> const char* VariantTypeName<uik::ListItem>()     { return "a ListItem"; }

template<typename Variant>
std::string VariantDescribe(const Variant& variant)
{
    return std::visit([](const auto& value) { return std::string(VariantTypeName<std::decay_t<decltype(value)>>()); }, variant);
}

template<typename Variant, typename T>
bool VariantIs(const Variant& variant)
{ return std::holds_alternative<T>(variant); }

template<typename Variant, typename T>
T VariantGet(const Variant& variant)
{
    if (!std::holds_alternative<T>(variant))
        script::RaiseError(std::string("the value is ") + VariantDescribe(variant) + ", not " + VariantTypeName<T>());
    return std::get<T>(variant);
}

template<typename Variant>
void BindVariant(script::Registry& registry, const std::string& name)
{
    registry.BindClass<Variant>(name, script::Usage::Value);
    registry.BindCopy<Variant>();
    registry.template BindMethod<&VariantIs<Variant, int>>(name + ".IsInt");
    registry.template BindMethod<&VariantIs<Variant, float>>(name + ".IsFloat");
    registry.template BindMethod<&VariantIs<Variant, bool>>(name + ".IsBool");
    registry.template BindMethod<&VariantIs<Variant, std::string>>(name + ".IsString");
    registry.template BindMethod<&VariantGet<Variant, int>>(name + ".GetInt");
    registry.template BindMethod<&VariantGet<Variant, float>>(name + ".GetFloat");
    registry.template BindMethod<&VariantGet<Variant, bool>>(name + ".GetBool");
    registry.template BindMethod<&VariantGet<Variant, std::string>>(name + ".GetString");
}

// --- the actions ---
std::string ActionName(const uik::WidgetAction& action)
{ return action.name; }
std::string ActionId(const uik::WidgetAction& action)
{ return action.id; }
uik::WidgetActionType ActionType(const uik::WidgetAction& action)
{ return action.type; }
uik::WidgetActionValue ActionValue(const uik::WidgetAction& action)
{ return action.value; }

std::string ListItemText(const uik::ListItem& item)
{ return item.text; }
unsigned ListItemIndex(const uik::ListItem& item)
{ return item.index; }

// --- the widgets ---
template<uik::Widget::Type Type>
bool IsWidgetType(const uik::Widget* widget)
{ return widget->GetType() == Type; }

template<typename T>
void WidgetSetStyleProperty(uik::Widget* widget, const std::string& key, T value)
{ widget->SetStyleProperty(key, uik::StyleProperty(std::move(value))); }

bool WidgetHasStyleProperty(const uik::Widget* widget, const std::string& key)
{ return widget->GetStyleProperty(key) != nullptr; }

bool WidgetHasStyleMaterial(const uik::Widget* widget, const std::string& key)
{ return widget->GetStyleMaterial(key) != nullptr; }

// The style that the widget doesn't have is not a mistake of the script, it depends on the content (the style of
// the widget). A value can't be nil in C4 so the first value says if the widget has it (the second is then the default).
std::tuple<bool, uik::StyleProperty> WidgetGetStyleProperty(const uik::Widget* widget, const std::string& key)
{
    if (const auto* property = widget->GetStyleProperty(key))
        return {true, *property};
    return {false, uik::StyleProperty()};
}

std::tuple<bool, std::string> WidgetGetStyleMaterial(const uik::Widget* widget, const std::string& key)
{
    if (const auto* material = widget->GetStyleMaterial(key))
        return {true, *material};
    return {false, std::string()};
}

// The text of the widgets that have one.
template<typename W>
std::string WidgetGetText(const W* widget)
{ return widget->GetText(); }
template<typename W>
void WidgetSetText(W* widget, const std::string& text)
{ widget->SetText(text); }

bool CheckBoxIsChecked(const uik::CheckBox* widget)
{ return widget->IsChecked(); }
void CheckBoxSetChecked(uik::CheckBox* widget, bool on_off)
{ widget->SetChecked(on_off); }
bool ToggleBoxIsChecked(const uik::ToggleBox* widget)
{ return widget->IsChecked(); }
void ToggleBoxSetChecked(uik::ToggleBox* widget, bool on_off)
{ widget->SetChecked(on_off); }

void RadioButtonSelect(uik::RadioButton* widget)
{ widget->Select(); }
bool RadioButtonIsSelected(const uik::RadioButton* widget)
{ return widget->IsSelected(); }

void ProgressBarSetValue(uik::ProgressBar* widget, float value)
{ widget->SetValue(value); }
void ProgressBarClearValue(uik::ProgressBar* widget)
{ widget->ClearValue(); }
bool ProgressBarHasValue(const uik::ProgressBar* widget)
{ return widget->HasValue(); }
// (the value that the bar has, or the backup when it has none)
float ProgressBarGetValue(const uik::ProgressBar* widget, float backup)
{ return widget->GetValue(backup); }

void SpinBoxSetMin(uik::SpinBox* widget, float value)
{ widget->SetMin(value); }
void SpinBoxSetMax(uik::SpinBox* widget, float value)
{ widget->SetMax(value); }
void SpinBoxSetValue(uik::SpinBox* widget, float value)
{ widget->SetValue(value); }
float SpinBoxGetMin(const uik::SpinBox* widget)
{ return widget->GetMin(); }
float SpinBoxGetMax(const uik::SpinBox* widget)
{ return widget->GetMax(); }
float SpinBoxGetValue(const uik::SpinBox* widget)
{ return widget->GetValue(); }
float SpinBoxGetSingleStep(const uik::SpinBox* widget)
{ return widget->GetSingleStep(); }
unsigned SpinBoxGetPrecision(const uik::SpinBox* widget)
{ return widget->GetPrecision(); }

void SliderSetValue(uik::Slider* widget, float value)
{ widget->SetValue(value); }
float SliderGetValue(const uik::Slider* widget)
{ return widget->GetValue(); }

void ShapeSetMaterialId(uik::ShapeWidget* widget, const std::string& id)
{ widget->SetMaterialId(id); }
void ShapeSetDrawableId(uik::ShapeWidget* widget, const std::string& id)
{ widget->SetDrawableId(id); }
std::string ShapeGetMaterialId(const uik::ShapeWidget* widget)
{ return widget->GetMaterialId(); }
std::string ShapeGetDrawableId(const uik::ShapeWidget* widget)
{ return widget->GetDrawableId(); }
// (the angles are radians)
void ShapeSetContentRotation(uik::ShapeWidget* widget, float radians)
{ widget->SetContentRotation(uik::FRadians(radians)); }
void ShapeRotateContent(uik::ShapeWidget* widget, float radians)
{ widget->RotateContent(uik::FRadians(radians)); }
float ShapeGetContentRotation(const uik::ShapeWidget* widget)
{ return widget->GetContentRotation().ToRadians(); }
void ShapeSetContentRotationCenter(uik::ShapeWidget* widget, float x, float y)
{ widget->SetContentRotationCenter(uik::FPoint(x, y)); }
void ShapeSetContentRotationCenterPoint(uik::ShapeWidget* widget, const uik::FPoint& point)
{ widget->SetContentRotationCenter(point); }
void ShapeSetContentRotationCenterVec(uik::ShapeWidget* widget, const glm::vec2& point)
{ widget->SetContentRotationCenter(uik::FPoint(point.x, point.y)); }

// --- the window ---
scoped_ptr<uik::Widget> WindowFindWidgetById(uik::Window* window, const std::string& id)
{ return window->FindWidgetById(id); }
scoped_ptr<uik::Widget> WindowFindWidgetByName(uik::Window* window, const std::string& name)
{ return window->FindWidgetByName(name); }
// (nil for the root widget. The tree of the window asserts for a widget that isn't in it and the script
// can give any widget, Lua fails in both cases)
scoped_ptr<uik::Widget> WindowFindWidgetParent(uik::Window* window, uik::Widget* child)
{
    if (!window->GetRenderTree().HasNode(child))
        return nullptr;
    return window->FindParent(child);
}
scoped_ptr<uik::Widget> WindowGetWidget(uik::Window* window, unsigned index)
{
    if (index >= window->GetNumWidgets())
        script::RaiseError("the widget index " + std::to_string(index) + " is out of range, the window has " +
                           std::to_string(window->GetNumWidgets()) + " widgets");
    return &window->GetWidget(index);
}
std::string WindowGetId(const uik::Window* window)
{ return window->GetId(); }
std::string WindowGetName(const uik::Window* window)
{ return window->GetName(); }
size_t WindowGetNumWidgets(const uik::Window* window)
{ return window->GetNumWidgets(); }

} // namespace

void BindC4Uik(script::Registry& registry)
{
    using script::Usage;
    using Type = uik::Widget::Type;

    // The enums: WidgetType.PushButton, WidgetFlags.Enabled, WidgetActionType.ButtonPress
    registry.BindEnum<uik::Widget::Type>("WidgetType");
    registry.BindEnum<uik::Widget::Flags>("WidgetFlags");
    registry.BindEnum<uik::WidgetActionType>("WidgetActionType");

    // --- Widget ---
    registry.BindClass<uik::Widget>("Widget", Usage::Ref | Usage::Scoped);
    registry.BindMethod<&uik::Widget::GetId>("Widget.GetId");
    registry.BindMethod<&uik::Widget::GetName>("Widget.GetName");
    registry.BindMethod<&uik::Widget::GetHash>("Widget.GetHash");
    registry.BindMethod<&uik::Widget::GetSize>("Widget.GetSize");
    registry.BindMethod<&uik::Widget::GetPosition>("Widget.GetPosition");
    registry.BindMethod<&uik::Widget::GetType>("Widget.GetType");
    registry.BindMethod<&uik::Widget::SetName>("Widget.SetName");
    registry.BindMethod<&uik::Widget::TestFlag>("Widget.TestFlag");
    registry.BindMethod<&uik::Widget::SetFlag>("Widget.SetFlag");
    registry.BindMethod<&uik::Widget::IsEnabled>("Widget.IsEnabled");
    registry.BindMethod<&uik::Widget::IsVisible>("Widget.IsVisible");
    registry.BindMethod<&uik::Widget::SetVisible>("Widget.SetVisible");
    registry.BindMethod<&uik::Widget::SetEnabled>("Widget.Enable");
    registry.BindMethod<&uik::Widget::Grow>("Widget.Grow");
    registry.BindMethod<&uik::Widget::Translate>("Widget.Translate");
    registry.BindMethod<script::Overload<void(const uik::FSize&)>(&uik::Widget::SetSize)>("Widget.SetSize");
    registry.BindMethod<script::Overload<void(float, float) noexcept>(&uik::Widget::SetSize)>("Widget.SetSize");
    registry.BindMethod<script::Overload<void(const uik::FPoint&)>(&uik::Widget::SetPosition)>("Widget.SetPosition");
    registry.BindMethod<script::Overload<void(float, float) noexcept>(&uik::Widget::SetPosition)>("Widget.SetPosition");

    // the style: the value of a style property is one of several types (see StyleProperty below)
    registry.BindMethod<&WidgetSetStyleProperty<int>>("Widget.SetStyleProperty");
    registry.BindMethod<&WidgetSetStyleProperty<float>>("Widget.SetStyleProperty");
    registry.BindMethod<&WidgetSetStyleProperty<bool>>("Widget.SetStyleProperty");
    registry.BindMethod<&WidgetSetStyleProperty<std::string>>("Widget.SetStyleProperty");
    registry.BindMethod<&WidgetSetStyleProperty<base::Color4f>>("Widget.SetStyleProperty");
    registry.BindMethod<&WidgetHasStyleProperty>("Widget.HasStyleProperty");
    registry.BindMethod<&uik::Widget::DeleteStyleProperty>("Widget.DeleteStyleProperty");
    registry.BindMethod<&uik::Widget::SetStyleMaterial>("Widget.SetStyleMaterial");
    registry.BindMethod<&WidgetGetStyleMaterial>("Widget.GetStyleMaterial");
    registry.BindMethod<&WidgetHasStyleMaterial>("Widget.HasStyleMaterial");
    registry.BindMethod<&uik::Widget::DeleteStyleMaterial>("Widget.DeleteStyleMaterial");
    registry.BindMethod<&uik::Widget::SetColor>("Widget.SetColor");
    registry.BindMethod<&uik::Widget::SetMaterial>("Widget.SetMaterial");
    registry.BindMethod<&uik::Widget::SetGradient>("Widget.SetGradient");

    // --- the widgets of every type, the cast to them: LabelRef label = widget as Label ---
    registry.BindDerived<uik::Form, uik::Widget, &IsWidgetType<Type::Form>>("Form");
    registry.BindDerived<uik::Label, uik::Widget, &IsWidgetType<Type::Label>>("Label");
    registry.BindMethod<&WidgetGetText<uik::Label>>("Label.GetText");
    registry.BindMethod<&WidgetSetText<uik::Label>>("Label.SetText");

    registry.BindDerived<uik::PushButton, uik::Widget, &IsWidgetType<Type::PushButton>>("PushButton");
    registry.BindMethod<&WidgetGetText<uik::PushButton>>("PushButton.GetText");
    registry.BindMethod<&WidgetSetText<uik::PushButton>>("PushButton.SetText");

    registry.BindDerived<uik::CheckBox, uik::Widget, &IsWidgetType<Type::CheckBox>>("CheckBox");
    registry.BindMethod<&WidgetGetText<uik::CheckBox>>("CheckBox.GetText");
    registry.BindMethod<&WidgetSetText<uik::CheckBox>>("CheckBox.SetText");
    registry.BindMethod<&CheckBoxIsChecked>("CheckBox.IsChecked");
    registry.BindMethod<&CheckBoxSetChecked>("CheckBox.SetChecked");

    registry.BindDerived<uik::ToggleBox, uik::Widget, &IsWidgetType<Type::ToggleBox>>("ToggleBox");
    registry.BindMethod<&ToggleBoxIsChecked>("ToggleBox.IsChecked");
    registry.BindMethod<&ToggleBoxSetChecked>("ToggleBox.SetChecked");

    registry.BindDerived<uik::GroupBox, uik::Widget, &IsWidgetType<Type::GroupBox>>("GroupBox");
    registry.BindMethod<&WidgetGetText<uik::GroupBox>>("GroupBox.GetText");
    registry.BindMethod<&WidgetSetText<uik::GroupBox>>("GroupBox.SetText");

    registry.BindDerived<uik::RadioButton, uik::Widget, &IsWidgetType<Type::RadioButton>>("RadioButton");
    registry.BindMethod<&RadioButtonSelect>("RadioButton.Select");
    registry.BindMethod<&RadioButtonIsSelected>("RadioButton.IsSelected");
    registry.BindMethod<&WidgetGetText<uik::RadioButton>>("RadioButton.GetText");
    registry.BindMethod<&WidgetSetText<uik::RadioButton>>("RadioButton.SetText");

    registry.BindDerived<uik::ProgressBar, uik::Widget, &IsWidgetType<Type::ProgressBar>>("ProgressBar");
    registry.BindMethod<&WidgetGetText<uik::ProgressBar>>("ProgressBar.GetText");
    registry.BindMethod<&WidgetSetText<uik::ProgressBar>>("ProgressBar.SetText");
    registry.BindMethod<&ProgressBarSetValue>("ProgressBar.SetValue");
    registry.BindMethod<&ProgressBarClearValue>("ProgressBar.ClearValue");
    registry.BindMethod<&ProgressBarHasValue>("ProgressBar.HasValue");
    registry.BindMethod<&ProgressBarGetValue>("ProgressBar.GetValue");

    registry.BindDerived<uik::SpinBox, uik::Widget, &IsWidgetType<Type::SpinBox>>("SpinBox");
    registry.BindMethod<&SpinBoxSetMin>("SpinBox.SetMin");
    registry.BindMethod<&SpinBoxSetMax>("SpinBox.SetMax");
    registry.BindMethod<&SpinBoxSetValue>("SpinBox.SetValue");
    registry.BindMethod<&SpinBoxGetMin>("SpinBox.GetMin");
    registry.BindMethod<&SpinBoxGetMax>("SpinBox.GetMax");
    registry.BindMethod<&SpinBoxGetValue>("SpinBox.GetValue");
    registry.BindMethod<&SpinBoxGetSingleStep>("SpinBox.GetSingleStep");
    registry.BindMethod<&SpinBoxGetPrecision>("SpinBox.GetPrecision");

    registry.BindDerived<uik::Slider, uik::Widget, &IsWidgetType<Type::Slider>>("Slider");
    registry.BindMethod<&SliderSetValue>("Slider.SetValue");
    registry.BindMethod<&SliderGetValue>("Slider.GetValue");

    registry.BindDerived<uik::ScrollArea, uik::Widget, &IsWidgetType<Type::ScrollArea>>("ScrollArea");

    registry.BindDerived<uik::ShapeWidget, uik::Widget, &IsWidgetType<Type::ShapeWidget>>("ShapeWidget");
    registry.BindMethod<&ShapeSetMaterialId>("ShapeWidget.SetMaterialId");
    registry.BindMethod<&ShapeSetDrawableId>("ShapeWidget.SetDrawableId");
    registry.BindMethod<&ShapeGetMaterialId>("ShapeWidget.GetMaterialId");
    registry.BindMethod<&ShapeGetDrawableId>("ShapeWidget.GetDrawableId");
    registry.BindMethod<&ShapeSetContentRotation>("ShapeWidget.SetContentRotation");
    registry.BindMethod<&ShapeRotateContent>("ShapeWidget.RotateContent");
    registry.BindMethod<&ShapeGetContentRotation>("ShapeWidget.GetContentRotation");
    registry.BindMethod<&ShapeSetContentRotationCenter>("ShapeWidget.SetContentRotationCenter");
    registry.BindMethod<&ShapeSetContentRotationCenterPoint>("ShapeWidget.SetContentRotationCenter");
    registry.BindMethod<&ShapeSetContentRotationCenterVec>("ShapeWidget.SetContentRotationCenter");

    // --- Window ---
    registry.BindClass<uik::Window>("Window", Usage::Ref | Usage::Scoped);
    registry.BindMethod<&WindowGetId>("Window.GetId");
    registry.BindMethod<&WindowGetName>("Window.GetName");
    registry.BindMethod<&WindowGetNumWidgets>("Window.GetNumWidgets");
    registry.BindMethod<&WindowFindWidgetById>("Window.FindWidgetById");
    registry.BindMethod<&WindowFindWidgetByName>("Window.FindWidgetByName");
    registry.BindMethod<&WindowFindWidgetByName>("Window.FindWidget");
    registry.BindMethod<&WindowFindWidgetParent>("Window.FindWidgetParent");
    registry.BindMethod<&WindowGetWidget>("Window.GetWidget");

    // --- the values: the items of a list, the style properties and the actions ---
    registry.BindClass<uik::ListItem>("ListItem", Usage::Value);
    registry.BindCopy<uik::ListItem>();
    registry.BindField<&ListItemText>("ListItem.text");
    registry.BindField<&ListItemIndex>("ListItem.index");

    // The value of a style property is a Color4f too.
    BindVariant<uik::StyleProperty>(registry, "StyleProperty");
    registry.BindMethod<&VariantIs<uik::StyleProperty, base::Color4f>>("StyleProperty.IsColor");
    registry.BindMethod<&VariantGet<uik::StyleProperty, base::Color4f>>("StyleProperty.GetColor");
    registry.BindMethod<&WidgetGetStyleProperty>("Widget.GetStyleProperty");

    // The value of an action depends on the type of the action: the new value for ValueChange, the
    // text and the index of the item for SingleItemSelect...
    BindVariant<uik::WidgetActionValue>(registry, "WidgetActionValue");
    registry.BindMethod<&VariantIs<uik::WidgetActionValue, uik::ListItem>>("WidgetActionValue.IsListItem");
    registry.BindMethod<&VariantGet<uik::WidgetActionValue, uik::ListItem>>("WidgetActionValue.GetListItem");

    registry.BindClass<uik::WidgetAction>("WidgetAction", Usage::Value);
    registry.BindCopy<uik::WidgetAction>();
    registry.BindField<&ActionName>("WidgetAction.name");
    registry.BindField<&ActionId>("WidgetAction.id");
    registry.BindField<&ActionType>("WidgetAction.type");
    registry.BindField<&ActionValue>("WidgetAction.value");
}

} // namespace engine
