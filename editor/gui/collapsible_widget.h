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

#pragma once

#include "config.h"

#include "warnpush.h"
#  include <QIcon>
#  include <QWidget>
#  include <QFrame>
#  include <QVariantAnimation>
#  include <QtUiPlugin/QDesignerExportWidget>
#include "warnpop.h"

#include <memory>

namespace Ui {
    class CollapsibleWidget;
}

namespace gui
{
    class DESIGNER_PLUGIN_EXPORT CollapsibleWidget : public QWidget
    {
        Q_OBJECT
        Q_PROPERTY(QIcon icon READ GetIcon WRITE SetIcon DESIGNABLE true)
        Q_PROPERTY(bool iconVisible READ IsIconVisible WRITE SetIconVisible DESIGNABLE true)
        Q_PROPERTY(bool collapsed READ IsCollapsed WRITE Collapse DESIGNABLE true)
        Q_PROPERTY(bool animated READ IsAnimated WRITE SetAnimated DESIGNABLE true)
        Q_PROPERTY(QString text READ GetText WRITE SetText DESIGNABLE true)
        Q_PROPERTY(QFrame::Shape frameShape READ GetFrameShape WRITE SetFrameShape DESIGNABLE true)
        Q_PROPERTY(QFrame::Shadow frameShadow READ GetFrameShadow WRITE SetFrameShadow DESIGNABLE true);
    public:
        explicit CollapsibleWidget(QWidget* parent = nullptr);
        ~CollapsibleWidget() override;

        QIcon GetIcon() const;
        void SetIcon(QIcon icon);

        bool IsIconVisible() const;
        void SetIconVisible(bool visible);

        bool IsCollapsed() const
        { return mCollapsed; }
        // Collapse or expand the widget immediately without animation.
        void Collapse(bool value);
        // Collapse or expand the widget. If the widget is animated (and visible)
        // the content area is slid open/closed, otherwise this is the same
        // as Collapse.
        void CollapseAnimated(bool value);

        bool IsAnimated() const
        { return mAnimated; }
        void SetAnimated(bool animated)
        { mAnimated = animated; }
        QString GetText() const;
        void SetText(const QString& text);

        void AddPage(QWidget* page);
        void addPage(QWidget* page)
        { AddPage(page); }
        int GetCount() const;
        QWidget* GetWidget(int index);

        QFrame::Shape GetFrameShape() const;
        void SetFrameShape(QFrame::Shape shape);

        QFrame::Shadow GetFrameShadow() const;
        void SetFrameShadow(QFrame::Shadow shadow);

    signals:
        void StateChanged(bool collapsed);

    protected:
        bool eventFilter(QObject* destination, QEvent* event) override;
        void focusInEvent(QFocusEvent* ford) override;
        void focusOutEvent(QFocusEvent* ford) override;
        bool focusNextPrevChild(bool next) override;

    private slots:
        void on_collapsible_widget_button_clicked();
        void AnimationValueChanged(const QVariant& value);
        void AnimationFinished();

    private:
        std::unique_ptr<Ui::CollapsibleWidget> mUI;
    private:
        void UpdateArrow();
        void SetAnimationHeight(int height);
        void EndAnimation();
    private:
        QVariantAnimation* mAnimation = nullptr;
        // the maximum height of this widget when the animation was started.
        int mMaxHeight = QWIDGETSIZE_MAX;
        bool mAnimated = true;
        bool mCollapsed = false;
        bool mButtonFocus = false;
    };
} // namespace
