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

#include <QtGlobal>
#include <algorithm>

#include "base/assert.h"

#include "ui_collapsible_widget.h"
#include "collapsible_widget.h"

namespace gui
{

CollapsibleWidget::CollapsibleWidget(QWidget* parent)
  : QWidget(parent)
{
    mUI = std::make_unique<Ui::CollapsibleWidget>();
    mUI->setupUi(this);
    mUI->collapsible_widget_label->installEventFilter(this);
    mUI->icon->installEventFilter(this);
    mUI->icon->setVisible(false);
    setFocusPolicy(Qt::FocusPolicy::TabFocus);

    mAnimation = new QVariantAnimation(this);
    mAnimation->setDuration(160);
    mAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(mAnimation, &QVariantAnimation::valueChanged, this, &CollapsibleWidget::AnimationValueChanged);
    connect(mAnimation, &QVariantAnimation::finished, this, &CollapsibleWidget::AnimationFinished);
}

CollapsibleWidget::~CollapsibleWidget() = default;

QIcon CollapsibleWidget::GetIcon() const
{
    if (const auto* px = mUI->icon->pixmap())
        return QIcon(*px);

    return QIcon();
}
void CollapsibleWidget::SetIcon(QIcon icon)
{
    if (icon.isNull())
        mUI->icon->setPixmap(QPixmap());
    else mUI->icon->setPixmap(icon.pixmap(16, 16));
}

bool CollapsibleWidget::IsIconVisible() const
{
    return mUI->icon->isVisible();
}
void CollapsibleWidget::SetIconVisible(bool visible)
{
    mUI->icon->setVisible(visible);
}

void CollapsibleWidget::UpdateArrow()
{
    mUI->collapsible_widget_button->setArrowType(mCollapsed ? Qt::ArrowType::RightArrow
                                                            : Qt::ArrowType::DownArrow);
}

void CollapsibleWidget::EndAnimation()
{
    // stop any running animation without triggering the finished handler
    // and restore the size limits.
    if (mAnimation->state() == QAbstractAnimation::Running)
    {
        QSignalBlocker blocker(mAnimation);
        mAnimation->stop();
        setMaximumHeight(mMaxHeight);
    }
    mUI->collapsible_widget_stacked_widget->setMaximumHeight(QWIDGETSIZE_MAX);
}

void CollapsibleWidget::SetAnimationHeight(int height)
{
    // Limit both the content area and this widget. If only the content area
    // is limited then a widget (such as a list widget) in the content that has
    // an expanding size policy makes this widget expanding and the layout
    // would give it all the space up to the maximum height immediately,
    // leaving an empty area into which the content then slides.
    const auto header = mUI->horizontalLayout->sizeHint().height() + mUI->verticalLayout->spacing();
    mUI->collapsible_widget_stacked_widget->setMaximumHeight(height);
    setMaximumHeight(std::min(mMaxHeight, header + height));
}

void CollapsibleWidget::Collapse(bool value)
{
    auto* page = mUI->collapsible_widget_stacked_widget;

    EndAnimation();
    page->setVisible(!value);
    mCollapsed = value;
    UpdateArrow();
}

void CollapsibleWidget::CollapseAnimated(bool value)
{
    // no point animating something that isn't on screen yet, and
    // the geometry isn't valid then either.
    if (!mAnimated || !isVisible())
    {
        Collapse(value);
        return;
    }
    if (value == mCollapsed)
        return;

    auto* page = mUI->collapsible_widget_stacked_widget;

    // when reversing a running animation continue from the current height.
    int start = 0;
    if (mAnimation->state() == QAbstractAnimation::Running || !mCollapsed)
        start = page->height();

    // restore the limits to get the original ones, the trial layout below
    // and the animation need them.
    EndAnimation();
    mMaxHeight = maximumHeight();

    mCollapsed = value;
    UpdateArrow();

    int end = 0;
    if (!value)
    {
        // The size hint is not necessarily the height that the layout is going
        // to give to the page. If the page has widgets with an expanding size
        // policy and this widget has a larger maximum height then the page
        // would grow once the animation ends and the height limit is lifted,
        // which shows up as a jump. So let the layouts run synchronously with
        // no limit on the page to see what the final height is going to be.
        // There's no repaint in between so this is not visible.
        page->setMaximumHeight(QWIDGETSIZE_MAX);
        page->show();
        if (auto* parent = parentWidget())
        {
            if (auto* parent_layout = parent->layout())
                parent_layout->activate();
        }
        layout()->activate();
        end = page->height();
        if (end <= 0)
            end = page->sizeHint().height();

        // and reveal the contents from the top starting from the current height.
        SetAnimationHeight(start);
    }
    mAnimation->setStartValue(start);
    mAnimation->setEndValue(end);
    if (!value || start == end)
        SetAnimationHeight(start);
    if (start == end)
        AnimationFinished();
    else mAnimation->start();
}

void CollapsibleWidget::AnimationValueChanged(const QVariant& value)
{
    SetAnimationHeight(value.toInt());
}

void CollapsibleWidget::AnimationFinished()
{
    auto* page = mUI->collapsible_widget_stacked_widget;
    page->setMaximumHeight(QWIDGETSIZE_MAX);
    setMaximumHeight(mMaxHeight);
    if (mCollapsed)
        page->hide();
}

QString CollapsibleWidget::GetText() const
{
    return mUI->collapsible_widget_label->text();
}

void CollapsibleWidget::SetText(const QString& text)
{
    mUI->collapsible_widget_label->setText(text);
}

void CollapsibleWidget::AddPage(QWidget* page)
{
    page->setParent(mUI->collapsible_widget_stacked_widget);
    mUI->collapsible_widget_stacked_widget->insertWidget(mUI->collapsible_widget_stacked_widget->count(), page);
}

int CollapsibleWidget::GetCount() const
{
    return mUI->collapsible_widget_stacked_widget->count();
}

QWidget* CollapsibleWidget::GetWidget(int index)
{
    return mUI->collapsible_widget_stacked_widget->widget(index);
}

QFrame::Shape CollapsibleWidget::GetFrameShape() const
{
    return mUI->collapsible_widget_stacked_widget->frameShape();
}

void CollapsibleWidget::SetFrameShape(QFrame::Shape shape)
{
    mUI->collapsible_widget_stacked_widget->setFrameShape(shape);
}

QFrame::Shadow CollapsibleWidget::GetFrameShadow() const
{
    return mUI->collapsible_widget_stacked_widget->frameShadow();
}
void CollapsibleWidget::SetFrameShadow(QFrame::Shadow shadow)
{
    mUI->collapsible_widget_stacked_widget->setFrameShadow(shadow);
}

void CollapsibleWidget::on_collapsible_widget_button_clicked()
{
    CollapseAnimated(!mCollapsed);

    emit StateChanged(mCollapsed);
}

bool CollapsibleWidget::eventFilter(QObject* destination, QEvent* event)
{
    if (destination == mUI->collapsible_widget_label ||
        destination == mUI->icon)
    {
        if (event->type() == QEvent::MouseButtonPress)
        {
            CollapseAnimated(!mCollapsed);

            emit StateChanged(mCollapsed);
            return true;
        }
        return false;
    }
    return QWidget::eventFilter(destination, event);
}

void CollapsibleWidget::focusInEvent(QFocusEvent* ford)
{
    //qDebug("CollapsibleWidget::focusInEvent. widget=%s", qUtf8Printable(objectName()));

    mUI->collapsible_widget_button->setFocus();
    //QWidget::focusInEvent(ford); // probably not??
}

void CollapsibleWidget::focusOutEvent(QFocusEvent* ford)
{
    //qDebug("CollapsibleWidget::focusOutEvent. widget=%s", qUtf8Printable(objectName()));

    //QWidget::focusOutEvent(ford); // probably not??
}

bool CollapsibleWidget::focusNextPrevChild(bool next)
{
    //qDebug("CollapsibleWidget::focusNextPrevChild. widget=%s, go=%s", qUtf8Printable(objectName()), next ? "next" : "prev");

    const bool go_next = next;
    const bool go_prev = !next;

    auto* page_widget = mUI->collapsible_widget_stacked_widget->widget(0);
    std::vector<QWidget*> focus_list;
    auto* iterator = page_widget;
    while ((iterator = iterator->nextInFocusChain()) && iterator != page_widget)
    {
        auto* widget = iterator;
        if (widget->parent() != page_widget)
            continue;
        else if (!widget->isVisibleTo(page_widget))
            continue;
        else if (widget->focusPolicy() == Qt::NoFocus)
            continue;
        else if (!widget->isEnabled())
            continue;

        focus_list.push_back(widget);
        //qDebug("Found new focus list widget %s", qUtf8Printable(widget->objectName()));
    }
    if (focus_list.empty())
        return false;

    if (mUI->collapsible_widget_button->hasFocus())
    {
        //qDebug("button has focus");
        if (mCollapsed)
            return false;
        if (go_prev) {
            //mUI.collapsible_widget_button->clearFocus();
            return false;
        } else {
            auto* first = focus_list[0];
            //mUI.collapsible_widget_button->clearFocus();
            first->setFocus();
            return true;
        }
    }

    auto* focus_widget = page_widget->focusWidget();
    size_t focus_widget_index = 0;
    for (; focus_widget_index < focus_list.size(); ++focus_widget_index) {
        if (focus_list[focus_widget_index] == focus_widget)
            break;
    }
    //ASSERT(focus_widget_index < focus_list.size());
    if (focus_widget_index == focus_list.size())
        return false;

    const auto first_index = focus_widget_index == 0;
    const auto last_index  = focus_widget_index == focus_list.size() -1;
    if (first_index && go_prev) {
        mUI->collapsible_widget_button->setFocus();
        return true;
    } else if (last_index && go_next) {
        //return QWidget::focusNextPrevChild(next);
        return false;
    }

    //qDebug("Currently focused widget %s", qUtf8Printable(focus_widget->objectName()));

    if (next) {
        auto* next_widget = focus_list[focus_widget_index+1];
        next_widget->setFocus();
        //qDebug("focus on next widget %s", qUtf8Printable(next_widget->objectName()));
    } else {
        auto* prev_widget = focus_list[focus_widget_index-1];
        prev_widget->setFocus();
        //qDebug("focus on prev widget %s", qUtf8Printable(prev_widget->objectName()));
    }
    return true;
}

} // namespace

