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

#pragma once

#include "config.h"

#include "warnpush.h"
#  include <QPalette>
#  include <QPoint>
#  include <QList>
#  include <QAction>
#  include <QObject>
#include "warnpop.h"

class QKeyEvent;
class QMouseEvent;
class QWheelEvent;
class QAction;

#include <algorithm>
#include <variant>
#include <vector>
#include <functional>
#include <deque>

#include "graphics/bitmap.h"
#include "graphics/device.h"
#include "graphics/painter.h"
#include "graphics/color4f.h"
#include "graphics/material_instance.h"

namespace gui
{
    // This is a custom context menu class that uses our gfx lib to render.
    // Why you ask? Well.. it's a story of incompetence at Qt which requires
    // us to use a QWindow for OpenGL rendering (for performance) and that
    // does not work with other QWidget based stuff such as te normal QMenu.
    // So this class is a custom replacement for that.
    class GfxMenu
    {
    public:
        bool IsEnabled() const
        {
            return mEnabled;
        }
        auto GetText() const
        {
            return mMenuText;
        }
        auto GetIcon() const
        {
            return mMenuIcon;
        }
        void SetIcon(QIcon icon)
        {
            mMenuIcon = icon;
        }
        void CloseMenu()
        {
            mCurrentItem = 0xff;
            mCurrentMenu = 0xff;
        }

        void SetText(QString text)
        {
            mMenuText = std::move(text);
        }
        void SetEnabled(bool enabled)
        {
            mEnabled = enabled;
        }

        void AddSubMenu(GfxMenu menu);

        void AddAction(QAction* action)
        {
            Action a;
            a.action = action;
            mMenuItems.push_back(a);
        }
        void AddActions(const QList<QAction*>& list)
        {
            for (auto* action : list)
            {
                AddAction(action);
            }
        }

        QAction* AddAction(QString text, std::function<void()> callback)
        {
            auto action = std::make_shared<QAction>();
            action->setText(text);
            QObject::connect(action.get(), &QAction::triggered, callback);

            Action a;
            a.action = action.get();
            a.owning = action;
            mMenuItems.push_back(std::move(a));
            return action.get();
        }
        QAction* AddAction(QString text, QIcon icon, std::function<void()> callback)
        {
            auto action = std::make_shared<QAction>();
            action->setText(text);
            action->setIcon(icon);
            QObject::connect(action.get(), &QAction::triggered, callback);

            Action a;
            a.action = action.get();
            a.owning = action;
            mMenuItems.push_back(std::move(a));
            return action.get();
        }

        // Add a list of actions that is displayed as a scrollable block that
        // shows at most max_visible actions at a time. Moving the mouse to
        // the top/bottom edge of the block scrolls the list slowly. The
        // mouse wheel also scrolls the list.
        void AddScrollableActionList(const QList<QAction*>& actions, std::size_t max_visible = 10)
        {
            ScrollableActionList list;
            list.max_visible = max_visible;
            for (auto* action : actions)
            {
                Action a;
                a.action = action;
                list.actions.push_back(std::move(a));
            }
            mMenuItems.push_back(std::move(list));
        }

        void AddSeparator()
        {
            mMenuItems.push_back(Separator{});
        }

        void MouseMove(const QMouseEvent* mickey);
        void MousePress(const QMouseEvent* mickey);
        void MouseRelease(const QMouseEvent* mickey);
        void MouseWheel(const QWheelEvent* wheel);
        void KeyPress(const QKeyEvent* key);

        void Initialize(const QRect& rect);

        void SetMenuPosition(const QPoint& position)
        {
            mMenuPosition = position;
        }

        QAction* GetResult() const;

        bool ShouldExitMenu() const;

        void Update(float dt);

        // called by the gfx widget. Position is in the top left
        // menu position expressed in painter's render target's size units
        // (normally window surface pixels)
        void Render(gfx::Painter& painter) const;

    private:
        enum class MenuEvent {
            CloseMenu, OpenMenu
        };
        void QueueSubmenuUpdate(size_t index, MenuEvent event);

    private:
        struct Submenu {
            // lazy to make a move ctor etc..
            std::shared_ptr<GfxMenu> menu;
            std::shared_ptr<const gfx::IBitmap> icon;
            std::string bitmap_gpu_id;
            std::string bitmap_gpu_name;
        };
        struct Separator{};
        struct Action {
            QAction* action = nullptr;
            std::shared_ptr<const gfx::IBitmap> icon;
            std::string bitmap_gpu_id;
            std::string bitmap_gpu_name;
            std::shared_ptr<QAction> owning;
        };
        struct ScrollableActionList {
            std::vector<Action> actions;
            // max number of actions visible at a time.
            std::size_t max_visible = 10;
            // index of the first visible action.
            std::size_t first = 0;
            // visible row under the mouse or -1
            int hover_row = -1;
            // current scroll direction, -1 up, +1 down, 0 none.
            int scroll_dir = 0;
            float scroll_accum = 0.0f;

            std::size_t GetVisibleCount() const
            { return std::min(max_visible, actions.size()); }
            const Action* GetHoveredAction() const
            {
                if (hover_row < 0)
                    return nullptr;
                const auto index = first + static_cast<std::size_t>(hover_row);
                return index < actions.size() ? &actions[index] : nullptr;
            }
        };
        using MenuItem = std::variant<Action, Separator, Submenu, ScrollableActionList>;

        unsigned mFontSize = 0;
        unsigned mIconAreaWidth = 0;
        unsigned mMenuItemHeight = 0;
        unsigned mSeparatorHeight = 0;
        unsigned mMenuHeight = 0;
        unsigned mMenuWidth  = 0;
        std::vector<MenuItem> mMenuItems;
        std::size_t mCurrentItem = 0xff;
        QPoint mMenuPosition;
        QString mMenuText;
        QIcon mMenuIcon;
        bool mEnabled = true;

        struct SubmenuEvent {
            MenuEvent event;
            float time = 0.0f;
            size_t index = 0;
        };
        std::deque<SubmenuEvent> mMenuEventQueue;
        std::size_t mCurrentMenu = 0xff;
    private:
        gfx::MaterialInstance CreateMaterial(QPalette::ColorRole role,
            QPalette::ColorGroup group = QPalette::ColorGroup::Active) const;
        gfx::Color4f CreateColor(QPalette::ColorRole role,
            QPalette::ColorGroup group = QPalette::ColorGroup::Active) const;
        void RenderAction(gfx::Painter& painter, const Action& action, const gfx::FPoint& point) const;
        QPalette mPalette;
    };

} // namespace