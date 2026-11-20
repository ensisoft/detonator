// Copyright (C) 2020-2025 Sami Väisänen
// Copyright (C) 2020-2025 Ensisoft http://www.ensisoft.com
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
#  include "ui_vector4.h"
#include "warnpop.h"

#include "editor/gui/utility.h"
#include "editor/gui/vector4.h"

namespace gui
{

Vector4::Vector4(QWidget* parent) : QWidget(parent)
{
    mUI = new Ui::Vector4();
    mUI->setupUi(this);
}

Vector4::~Vector4() = default;

void Vector4::SetX(float x)
{
    gui::SetValue(mUI->X, x);
}
void Vector4::SetY(float y)
{
    gui::SetValue(mUI->Y, y);
}
void Vector4::SetZ(float z)
{
    gui::SetValue(mUI->Z, z);
}
void Vector4::SetW(float w)
{
    gui::SetValue(mUI->W, w);
}

float Vector4::GetX() const
{
    return gui::GetValue(mUI->X);
}
float Vector4::GetY() const
{
    return gui::GetValue(mUI->Y);
}
float Vector4::GetZ() const
{
    return gui::GetValue(mUI->Z);
}
float Vector4::GetW() const
{
    return gui::GetValue(mUI->W);
}

glm::vec4 Vector4::GetVec4() const
{
    const float x = GetX();
    const float y = GetY();
    const float z = GetZ();
    const float w = GetW();
    return glm::vec4 { x, y, z, w };
}

glm::vec4 Vector4::GetValue() const
{
    return GetVec4();
}

void Vector4::SetVec4(const glm::vec4& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
    gui::SetValue(mUI->W, value.w);
}
void Vector4::SetValue(const glm::vec4& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
    gui::SetValue(mUI->W, value.w);
}

qreal Vector4::minimum() const
{
    return mUI->X->minimum();
}
qreal Vector4::maximum() const
{
    return mUI->X->maximum();
}

void Vector4::setMinimum(qreal min)
{
    mUI->X->setMinimum(min);
    mUI->Y->setMinimum(min);
    mUI->Z->setMinimum(min);
    mUI->W->setMinimum(min);
}
void Vector4::setMaximum(qreal max)
{
    mUI->X->setMaximum(max);
    mUI->Y->setMaximum(max);
    mUI->Z->setMaximum(max);
    mUI->W->setMaximum(max);
}

QSize Vector4::sizeHint() const
{
    return mUI->horizontalLayout->sizeHint();
}

QSize Vector4::minimumSizeHint() const
{
    return mUI->horizontalLayout->minimumSize();
}

bool Vector4::getShowLabels() const
{
    return mLabelsVisible;
}
void Vector4::setShowLabels(bool val)
{
    mLabelsVisible = val;
    mUI->label->setVisible(mLabelsVisible);
    mUI->label_2->setVisible(mLabelsVisible);
    mUI->label_3->setVisible(mLabelsVisible);
    mUI->label_4->setVisible(mLabelsVisible);
}

QString Vector4::getSuffix() const
{
    return mUI->X->suffix();
}
void Vector4::setSuffix(QString suffix)
{
    mUI->X->setSuffix(suffix);
    mUI->Y->setSuffix(suffix);
    mUI->Z->setSuffix(suffix);
    mUI->W->setSuffix(suffix);
}

bool Vector4::getWrapping() const
{
    return mUI->X->wrapping();
}
void Vector4::setWrapping(bool wrapping)
{
    mUI->X->setWrapping(wrapping);
    mUI->Y->setWrapping(wrapping);
    mUI->Z->setWrapping(wrapping);
    mUI->W->setWrapping(wrapping);
}

void Vector4::on_X_valueChanged(double)
{
    emit ValueChanged(this);
}
void Vector4::on_Y_valueChanged(double)
{
    emit ValueChanged(this);
}
void Vector4::on_Z_valueChanged(double)
{
    emit ValueChanged(this);
}
void Vector4::on_W_valueChanged(double)
{
    emit ValueChanged(this);
}

} // namespace
