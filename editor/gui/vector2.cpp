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
#  include "ui_vector2.h"
#include "warnpop.h"

#include "editor/gui/utility.h"
#include "editor/gui/vector2.h"

namespace gui
{

Vector2::Vector2(QWidget* parent) : QWidget(parent)
{
    mUI = new Ui::Vector2();
    mUI->setupUi(this);
}

Vector2::~Vector2() = default;

void Vector2::SetX(float x)
{
    gui::SetValue(mUI->X, x);
}
void Vector2::SetY(float y)
{
    gui::SetValue(mUI->Y, y);
}

float Vector2::GetX() const
{
    return gui::GetValue(mUI->X);
}
float Vector2::GetY() const
{
    return gui::GetValue(mUI->Y);
}

glm::vec2 Vector2::GetVec2() const
{
    const float x = GetX();
    const float y = GetY();
    return glm::vec2 { x, y };
}

glm::vec2 Vector2::GetValue() const
{
    return GetVec2();
}

void Vector2::SetVec2(const glm::vec2& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
}
void Vector2::SetValue(const glm::vec2& value)
{
    gui::SetValue(mUI->X, value.x);
    gui::SetValue(mUI->Y, value.y);
}

qreal Vector2::minimum() const
{
    return mUI->X->minimum();
}
qreal Vector2::maximum() const
{
    return mUI->X->maximum();
}

void Vector2::setMinimum(qreal min)
{
    mUI->X->setMinimum(min);
    mUI->Y->setMinimum(min);
}
void Vector2::setMaximum(qreal max)
{
    mUI->X->setMaximum(max);
    mUI->Y->setMaximum(max);
}

QSize Vector2::sizeHint() const
{
    return mUI->horizontalLayout->sizeHint();
}

QSize Vector2::minimumSizeHint() const
{
    return mUI->horizontalLayout->minimumSize();
}

bool Vector2::getShowLabels() const
{
    return mLabelsVisible;
}
void Vector2::setShowLabels(bool val)
{
    mLabelsVisible = val;
    mUI->label->setVisible(mLabelsVisible);
    mUI->label_2->setVisible(mLabelsVisible);
}

QString Vector2::getSuffix() const
{
    return mUI->X->suffix();
}
void Vector2::setSuffix(QString suffix)
{
    mUI->X->setSuffix(suffix);
    mUI->Y->setSuffix(suffix);
}

bool Vector2::getWrapping() const
{
    return mUI->X->wrapping();
}
void Vector2::setWrapping(bool wrapping)
{
    mUI->X->setWrapping(wrapping);
    mUI->Y->setWrapping(wrapping);
}

void Vector2::on_X_valueChanged(double)
{
    emit ValueChanged(this);
}
void Vector2::on_Y_valueChanged(double)
{
    emit ValueChanged(this);
}

} // namespace
