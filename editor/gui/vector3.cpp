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
#  include "ui_vector3.h"
#  include "ui_vector3i.h"
#include "warnpop.h"

#include "editor/gui/utility.h"
#include "editor/gui/vector3.h"

namespace gui
{

Vector3::Vector3(QWidget* parent) : QWidget(parent)
{
    mUI = new Ui::Vector3();
    mUI->setupUi(this);
}

Vector3::~Vector3() = default;

void Vector3::SetX(float x)
{
    gui::SetValue(mUI->X, x);
}
void Vector3::SetY(float y)
{
    gui::SetValue(mUI->Y, y);
}
void Vector3::SetZ(float z)
{
    gui::SetValue(mUI->Z, z);
}

float Vector3::GetX() const
{
    return gui::GetValue(mUI->X);
}
float Vector3::GetY() const
{
    return gui::GetValue(mUI->Y);
}
float Vector3::GetZ() const
{
    return gui::GetValue(mUI->Z);
}

glm::vec3 Vector3::GetVec3() const
{
    const float x = GetX();
    const float y = GetY();
    const float z = GetZ();
    return glm::vec3 { x, y, z };
}

glm::vec3 Vector3::GetValue() const
{
    return GetVec3();
}

void Vector3::SetVec3(const glm::vec3& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
}
void Vector3::SetValue(const glm::vec3& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
}

qreal Vector3::minimum() const
{
    return mUI->X->minimum();
}
qreal Vector3::maximum() const
{
    return mUI->X->maximum();
}

void Vector3::setMinimum(qreal min)
{
    mUI->X->setMinimum(min);
    mUI->Y->setMinimum(min);
    mUI->Z->setMinimum(min);
}
void Vector3::setMaximum(qreal max)
{
    mUI->X->setMaximum(max);
    mUI->Y->setMaximum(max);
    mUI->Z->setMaximum(max);
}

QSize Vector3::sizeHint() const
{
    return mUI->horizontalLayout->sizeHint();
}

QSize Vector3::minimumSizeHint() const
{
    return mUI->horizontalLayout->minimumSize();
}

bool Vector3::getShowLabels() const
{
    return mLabelsVisible;
}
void Vector3::setShowLabels(bool val)
{
    mLabelsVisible = val;
    mUI->label->setVisible(mLabelsVisible);
    mUI->label_2->setVisible(mLabelsVisible);
    mUI->label_3->setVisible(mLabelsVisible);
}

QString Vector3::getSuffix() const
{
    return mUI->X->suffix();
}
void Vector3::setSuffix(QString suffix)
{
    mUI->X->setSuffix(suffix);
    mUI->Y->setSuffix(suffix);
    mUI->Z->setSuffix(suffix);
}

bool Vector3::getWrapping() const
{
    return mUI->X->wrapping();
}
void Vector3::setWrapping(bool wrapping)
{
    mUI->X->setWrapping(wrapping);
    mUI->Y->setWrapping(wrapping);
    mUI->Z->setWrapping(wrapping);
}

void Vector3::on_X_valueChanged(double)
{
    emit ValueChanged(this);
}
void Vector3::on_Y_valueChanged(double)
{
    emit ValueChanged(this);
}
void Vector3::on_Z_valueChanged(double)
{
    emit ValueChanged(this);
}


Vector3i::Vector3i(QWidget* parent) : QWidget(parent)
{
    mUI = new Ui::Vector3i();
    mUI->setupUi(this);
}

Vector3i::~Vector3i() = default;

void Vector3i::SetX(int x)
{
    gui::SetValue(mUI->X, x);
}
void Vector3i::SetY(int y)
{
    gui::SetValue(mUI->Y, y);
}
void Vector3i::SetZ(int z)
{
    gui::SetValue(mUI->Z, z);
}

int Vector3i::GetX() const
{
    return gui::GetValue(mUI->X);
}
int Vector3i::GetY() const
{
    return gui::GetValue(mUI->Y);
}
int Vector3i::GetZ() const
{
    return gui::GetValue(mUI->Z);
}

glm::ivec3 Vector3i::GetVec3() const
{
    const int x = GetX();
    const int y = GetY();
    const int z = GetZ();
    return glm::ivec3 { x, y, z };
}

glm::ivec3 Vector3i::GetValue() const
{
    return GetVec3();
}

void Vector3i::SetVec3(const glm::ivec3& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
}
void Vector3i::SetValue(const glm::ivec3& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
    gui::SetValue(mUI->Z, value.z);
}

int Vector3i::minimum() const
{
    return mUI->X->minimum();
}
int Vector3i::maximum() const
{
    return mUI->X->maximum();
}

void Vector3i::setMinimum(int min)
{
    mUI->X->setMinimum(min);
    mUI->Y->setMinimum(min);
    mUI->Z->setMinimum(min);
}
void Vector3i::setMaximum(int max)
{
    mUI->X->setMaximum(max);
    mUI->Y->setMaximum(max);
    mUI->Z->setMaximum(max);
}

QSize Vector3i::sizeHint() const
{
    return mUI->horizontalLayout->sizeHint();
}

QSize Vector3i::minimumSizeHint() const
{
    return mUI->horizontalLayout->minimumSize();
}

bool Vector3i::getShowLabels() const
{
    return mLabelsVisible;
}
void Vector3i::setShowLabels(bool val)
{
    mLabelsVisible = val;
    mUI->label->setVisible(mLabelsVisible);
    mUI->label_2->setVisible(mLabelsVisible);
    mUI->label_3->setVisible(mLabelsVisible);
}

QString Vector3i::getSuffix() const
{
    return mUI->X->suffix();
}
void Vector3i::setSuffix(QString suffix)
{
    mUI->X->setSuffix(suffix);
    mUI->Y->setSuffix(suffix);
    mUI->Z->setSuffix(suffix);
}

bool Vector3i::getWrapping() const
{
    return mUI->X->wrapping();
}
void Vector3i::setWrapping(bool wrapping)
{
    mUI->X->setWrapping(wrapping);
    mUI->Y->setWrapping(wrapping);
    mUI->Z->setWrapping(wrapping);
}

void Vector3i::on_X_valueChanged(int)
{
    emit ValueChanged(this);
}
void Vector3i::on_Y_valueChanged(int)
{
    emit ValueChanged(this);
}
void Vector3i::on_Z_valueChanged(int)
{
    emit ValueChanged(this);
}

} // namespace