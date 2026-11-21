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
#  include "ui_vector4i.h"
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


Vector4i::Vector4i(QWidget* parent) : QWidget(parent)
{
    mUI = new Ui::Vector4i();
    mUI->setupUi(this);
}

Vector4i::~Vector4i() = default;

void Vector4i::SetX(int x)
{
    gui::SetValue(mUI->X, x);
}
void Vector4i::SetY(int y)
{
    gui::SetValue(mUI->Y, y);
}
void Vector4i::SetZ(int z)
{
    gui::SetValue(mUI->Z, z);
}
void Vector4i::SetW(int w)
{
    gui::SetValue(mUI->W, w);
}

int Vector4i::GetX() const
{
    return gui::GetValue(mUI->X);
}
int Vector4i::GetY() const
{
    return gui::GetValue(mUI->Y);
}
int Vector4i::GetZ() const
{
    return gui::GetValue(mUI->Z);
}
int Vector4i::GetW() const
{
    return gui::GetValue(mUI->W);
}

glm::ivec4 Vector4i::GetVec4() const
{
    const int x = GetX();
    const int y = GetY();
    const int z = GetZ();
    const int w = GetW();
    return glm::ivec4 { x, y, z, w };
}

glm::ivec4 Vector4i::GetValue() const
{
    return GetVec4();
}

void Vector4i::SetVec4(const glm::ivec4& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
    gui::SetValue(mUI->W, value.w);
}
void Vector4i::SetValue(const glm::ivec4& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
    gui::SetValue(mUI->W, value.w);
}

int Vector4i::minimum() const
{
    return mUI->X->minimum();
}
int Vector4i::maximum() const
{
    return mUI->X->maximum();
}

void Vector4i::setMinimum(int min)
{
    mUI->X->setMinimum(min);
    mUI->Y->setMinimum(min);
    mUI->Z->setMinimum(min);
    mUI->W->setMinimum(min);
}
void Vector4i::setMaximum(int max)
{
    mUI->X->setMaximum(max);
    mUI->Y->setMaximum(max);
    mUI->Z->setMaximum(max);
    mUI->W->setMaximum(max);
}

QSize Vector4i::sizeHint() const
{
    return mUI->horizontalLayout->sizeHint();
}

QSize Vector4i::minimumSizeHint() const
{
    return mUI->horizontalLayout->minimumSize();
}

bool Vector4i::getShowLabels() const
{
    return mLabelsVisible;
}
void Vector4i::setShowLabels(bool val)
{
    mLabelsVisible = val;
    mUI->label->setVisible(mLabelsVisible);
    mUI->label_2->setVisible(mLabelsVisible);
    mUI->label_3->setVisible(mLabelsVisible);
    mUI->label_4->setVisible(mLabelsVisible);
}

QString Vector4i::getSuffix() const
{
    return mUI->X->suffix();
}
void Vector4i::setSuffix(QString suffix)
{
    mUI->X->setSuffix(suffix);
    mUI->Y->setSuffix(suffix);
    mUI->Z->setSuffix(suffix);
    mUI->W->setSuffix(suffix);
}

bool Vector4i::getWrapping() const
{
    return mUI->X->wrapping();
}
void Vector4i::setWrapping(bool wrapping)
{
    mUI->X->setWrapping(wrapping);
    mUI->Y->setWrapping(wrapping);
    mUI->Z->setWrapping(wrapping);
    mUI->W->setWrapping(wrapping);
}

void Vector4i::on_X_valueChanged(int)
{
    emit ValueChanged(this);
}
void Vector4i::on_Y_valueChanged(int)
{
    emit ValueChanged(this);
}
void Vector4i::on_Z_valueChanged(int)
{
    emit ValueChanged(this);
}
void Vector4i::on_W_valueChanged(int)
{
    emit ValueChanged(this);
}

} // namespace
