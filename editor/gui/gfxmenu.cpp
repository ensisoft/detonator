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

#define LOGTAG "gui"

#include "config.h"

#include "warnpush.h"
#  include <QApplication>
#  include <QPalette>
#  include <QAction>
#  include <QMouseEvent>
#  include <QWheelEvent>
#  include <QIcon>
#  include <QString>
#  include <QColor>
#  include <QPixmap>
#  include <QImage>
#include "warnpop.h"

#include "graphics/transform.h"
#include "graphics/material.h"
#include "graphics/drawing.h"
#include "graphics/material_instance.h"
#include "graphics/simple_shape.h"
#include "editor/app/utility.h"
#include "editor/app/resource-uri.h"
#include "editor/gui/utility.h"
#include "editor/gui/gfxmenu.h"

std::shared_ptr<const gfx::IBitmap> CreateIcon(const QIcon& icon, bool enabled)
{
    if (icon.isNull())
        return nullptr;

    const auto& pixmap = icon.pixmap(16, 16, enabled ? QIcon::Mode::Active : QIcon::Mode::Disabled);
    const auto& image = pixmap.toImage();
    const auto bmp_width  = image.width();
    const auto bmp_height = image.height();
    const auto bmp_depth  = image.depth();
    if (bmp_depth == 24)
    {
        const auto& converted = image.convertToFormat(QImage::Format_RGB888);
        return std::make_shared<gfx::RgbBitmap>(reinterpret_cast<const gfx::Pixel_RGB*>(converted.bits()),
                                                bmp_width, bmp_height);
    }

    if (bmp_depth == 32)
    {
        const auto& converted = image.convertToFormat(QImage::Format_RGBA8888);
        return std::make_shared<gfx::RgbaBitmap>(reinterpret_cast<const gfx::Pixel_RGBA*>(converted.bits()),
                                                 bmp_width, bmp_height);
    }
    return nullptr;
}

namespace gui
{

void GfxMenu::AddSubMenu(GfxMenu menu)
{
    Submenu sm;
    sm.menu = std::make_unique<GfxMenu>(std::move(menu));
    mMenuItems.push_back(std::move(sm));
}

void GfxMenu::MouseMove(const QMouseEvent* mickey)
{
    for (auto& item : mMenuItems)
    {
        if (auto* list = std::get_if<ScrollableActionList>(&item))
        {
            list->hover_row  = -1;
            list->scroll_dir = 0;
        }
    }

    if (mCurrentMenu < mMenuItems.size())
    {
        if (auto* ptr = std::get_if<Submenu>(&mMenuItems[mCurrentMenu]))
        {
            auto& menu = ptr->menu;
            QRect menu_rect;
            menu_rect.moveTopLeft(menu->mMenuPosition);
            menu_rect.setWidth(menu->mMenuWidth);
            menu_rect.setHeight(menu->mMenuHeight);
            if (menu->mEnabled && menu_rect.contains(mickey->pos()))
            {
                mCurrentItem = mCurrentMenu;
                mMenuEventQueue.clear();
                menu->MouseMove(mickey);
                return;
            }
            menu->mCurrentItem = 0xff;
        }
    }

    // clear this menu's current item (nothing under mouse)
    mCurrentItem = 0xff;

    // translate mickeys position relative to this menu.
    const auto& p = mickey->pos() - mMenuPosition;
    const auto x = p.x();
    const auto y = p.y();
    // discard quickly if out of bounds.
    if (x < 0 || x > mMenuWidth || y < 0 || y > mMenuHeight)
        return;

    // map to menu item index
    unsigned start = 0;
    for (size_t i=0; i<mMenuItems.size(); ++i)
    {
        const auto& item = mMenuItems[i];
        if (const auto* ptr = std::get_if<Action>(&item))
        {
            if (y >= start && y <= start + mMenuItemHeight)
            {
                mCurrentItem = i;
                QueueSubmenuUpdate(0xff, MenuEvent::CloseMenu);
            }
            start += mMenuItemHeight;
        }
        else if (const auto* ptr = std::get_if<Separator>(&item))
        {
            if (y >= start && y <= start + mSeparatorHeight)
            {
                mCurrentItem = 0xff;
                QueueSubmenuUpdate(0xff, MenuEvent::CloseMenu);
            }
            start += mSeparatorHeight;
        }
        else if (auto* list = std::get_if<ScrollableActionList>(&mMenuItems[i]))
        {
            const unsigned rows = list->GetVisibleCount();
            const unsigned height = rows * mMenuItemHeight;
            if (rows && y >= start && y <= start + height)
            {
                const unsigned row = std::min(rows - 1, (unsigned)(y - start) / mMenuItemHeight);
                const unsigned offset = (y - start) - row * mMenuItemHeight;
                list->hover_row = row;
                mCurrentItem = i;
                QueueSubmenuUpdate(0xff, MenuEvent::CloseMenu);
                // top half of the first row and bottom half of the last row
                // scroll the list when there's more to show.
                if (row == 0 && offset < mMenuItemHeight / 2 && list->first > 0)
                    list->scroll_dir = -1;
                else if (row == rows - 1 && offset >= mMenuItemHeight / 2 && list->first + rows < list->actions.size())
                    list->scroll_dir = 1;
            }
            start += height;
        }
        else if (const auto* ptr = std::get_if<Submenu>(&item))
        {
            if (y >= start && y <= start + mMenuItemHeight)
            {
                if (ptr->menu->mEnabled)
                    QueueSubmenuUpdate(i, MenuEvent::OpenMenu);
                else QueueSubmenuUpdate(0xff, MenuEvent::CloseMenu);

                mCurrentItem = i;
            }
            start += mMenuItemHeight;
        }
    }
}
void GfxMenu::MousePress(const QMouseEvent* mickey)
{
}
void GfxMenu::MouseRelease(const QMouseEvent* mickey)
{
}
void GfxMenu::MouseWheel(const QWheelEvent* wheel)
{
    // an open submenu gets the wheel when the mouse is over it.
    if (mCurrentMenu < mMenuItems.size())
    {
        if (auto* ptr = std::get_if<Submenu>(&mMenuItems[mCurrentMenu]))
        {
            auto& menu = ptr->menu;
            QRect menu_rect;
            menu_rect.moveTopLeft(menu->mMenuPosition);
            menu_rect.setWidth(menu->mMenuWidth);
            menu_rect.setHeight(menu->mMenuHeight);
            if (menu->mEnabled && menu_rect.contains(wheel->position().toPoint()))
            {
                menu->MouseWheel(wheel);
                return;
            }
        }
    }
    if (mCurrentItem >= mMenuItems.size())
        return;
    if (auto* list = std::get_if<ScrollableActionList>(&mMenuItems[mCurrentItem]))
    {
        const auto rows = list->GetVisibleCount();
        const auto max_first = list->actions.size() - rows;
        const auto delta = wheel->angleDelta().y();
        if (delta > 0 && list->first > 0)
            list->first--;
        else if (delta < 0 && list->first < max_first)
            list->first++;
    }
}

void GfxMenu::KeyPress(const QKeyEvent* key)
{
}

QAction* GfxMenu::GetResult() const
{
    if (mCurrentItem != 0xff)
    {
        if (const auto* action = std::get_if<Action>(&mMenuItems[mCurrentItem]))
            return action->action;
        else if (const auto* submenu = std::get_if<Submenu>(&mMenuItems[mCurrentItem]))
            return submenu->menu->GetResult();
        else if (const auto* list = std::get_if<ScrollableActionList>(&mMenuItems[mCurrentItem]))
        {
            if (const auto* action = list->GetHoveredAction())
                return action->action;
        }
    }
    return nullptr;
}

bool GfxMenu::ShouldExitMenu() const
{
    if (mCurrentItem == 0xff)
        return true;

    if (const auto* action_item = std::get_if<Action>(&mMenuItems[mCurrentItem]))
    {
        const auto* action = action_item->action;
        if (action && action->isEnabled() && !action->isCheckable())
            return true;
    }
    else if (const auto* submenu = std::get_if<Submenu>(&mMenuItems[mCurrentItem]))
    {
        const auto* action = submenu->menu->GetResult();
        if (action && action->isEnabled() && !action->isCheckable())
            return true;
    }
    else if (const auto* list = std::get_if<ScrollableActionList>(&mMenuItems[mCurrentItem]))
    {
        const auto* item = list->GetHoveredAction();
        const auto* action = item ? item->action : nullptr;
        if (action && action->isEnabled() && !action->isCheckable())
            return true;
    }
    return false;
}

void GfxMenu::Initialize(const QRect& rect)
{
    const QFont font_default;
    const QFontMetricsF font_metrics(font_default);

    mFontSize = std::min(14, (int)font_metrics.height());
    mPalette = QApplication::palette();
    mMenuWidth  = 0;
    mMenuHeight = 0;
    mMenuItemHeight = std::max(mFontSize + 5.0f, 30.0f);
    mSeparatorHeight = 10;
    mIconAreaWidth = 50;
    QString longest_text;

    for (const auto& item : mMenuItems)
    {
        if (const auto* ptr = std::get_if<Action>(&item))
        {
            const auto& text = ptr->action->text();
            if (text.length() > longest_text.length())
                longest_text = text;
        }
        else if (const auto* ptr = std::get_if<Submenu>(&item))
        {
            const auto& text = ptr->menu->GetText();
            if (text.length() > longest_text.length())
                longest_text = text;
        }
        else if (const auto* ptr = std::get_if<ScrollableActionList>(&item))
        {
            for (const auto& a : ptr->actions)
            {
                const auto& text = a.action->text();
                if (text.length() > longest_text.length())
                    longest_text = text;
            }
        }
    }

    // todo: actual font metrics
    mMenuWidth = std::max(20, longest_text.length()) * 10;
    mMenuWidth += mIconAreaWidth;

    for (auto& item : mMenuItems)
    {
        if (auto* ptr = std::get_if<Action>(&item))
        {
            const auto& icon = ptr->action->icon();
            const auto enabled = ptr->action->isEnabled();
            ptr->icon = CreateIcon(icon, enabled);
            ptr->bitmap_gpu_id = base::RandomString(10);
            ptr->bitmap_gpu_name = app::ToUtf8((ptr->action->objectName()));
            if (ptr->bitmap_gpu_name.empty())
                ptr->bitmap_gpu_name = "Menu Icon";

            mMenuHeight += mMenuItemHeight;
        }
        else if (auto* ptr = std::get_if<Separator>(&item))
        {
            mMenuHeight += mSeparatorHeight;
        }
        else if (auto* ptr = std::get_if<ScrollableActionList>(&item))
        {
            for (auto& a : ptr->actions)
            {
                const auto& icon = a.action->icon();
                const auto enabled = a.action->isEnabled();
                a.icon = CreateIcon(icon, enabled);
                a.bitmap_gpu_id = base::RandomString(10);
                a.bitmap_gpu_name = app::ToUtf8((a.action->objectName()));
                if (a.bitmap_gpu_name.empty())
                    a.bitmap_gpu_name = "Menu Icon";
            }
            mMenuHeight += ptr->GetVisibleCount() * mMenuItemHeight;
        }
        else if (auto* ptr = std::get_if<Submenu>(&item))
        {
            QPoint menu_pos;
            menu_pos.setX(mMenuPosition.x() + mMenuWidth);
            menu_pos.setY(mMenuPosition.y() + mMenuHeight);
            ptr->menu->SetMenuPosition(menu_pos);
            ptr->menu->Initialize(rect);

            const auto& icon = ptr->menu->GetIcon();
            const auto enabled = ptr->menu->IsEnabled();
            ptr->icon = CreateIcon(icon, enabled);
            ptr->bitmap_gpu_id = base::RandomString(10);
            ptr->bitmap_gpu_name = app::ToUtf8(ptr->menu->GetText());
            if (ptr->bitmap_gpu_name.empty())
                ptr->bitmap_gpu_name = "Menu Icon";

            mMenuHeight += mMenuItemHeight;
        }
    }

    const auto bottom = mMenuPosition.y() + mMenuHeight;
    const auto right = mMenuPosition.x() + mMenuWidth;
    if (bottom > rect.height())
    {
        const auto shift = bottom - rect.height();
        mMenuPosition.setY(mMenuPosition.y() - shift);
    }
    if (right > rect.width())
    {
        const auto shift = right - rect.width();
        mMenuPosition.setX(mMenuPosition.x() - shift);
    }

}

void GfxMenu::Update(float dt)
{
    // slowly scroll the lists that have the mouse at their edge.
    const float rows_per_second = 6.0f;
    for (auto& item : mMenuItems)
    {
        auto* list = std::get_if<ScrollableActionList>(&item);
        if (!list || list->scroll_dir == 0)
        {
            if (list)
                list->scroll_accum = 0.0f;
            continue;
        }
        list->scroll_accum += dt * rows_per_second;
        const auto max_first = list->actions.size() - list->GetVisibleCount();
        while (list->scroll_accum >= 1.0f)
        {
            list->scroll_accum -= 1.0f;
            if (list->scroll_dir < 0 && list->first > 0)
                list->first--;
            else if (list->scroll_dir > 0 && list->first < max_first)
                list->first++;
        }
        // stop at the ends
        if (list->first == 0 && list->scroll_dir < 0)
            list->scroll_dir = 0;
        else if (list->first >= max_first && list->scroll_dir > 0)
            list->scroll_dir = 0;
    }

    // the submenus need to update too (for scrolling).
    if (mCurrentMenu < mMenuItems.size())
    {
        if (auto* ptr = std::get_if<Submenu>(&mMenuItems[mCurrentMenu]))
            ptr->menu->Update(dt);
    }

    if (mMenuEventQueue.empty())
        return;

    auto& first = mMenuEventQueue.front();
    first.time -= dt;
    if (first.time < 0.0f)
    {
        mCurrentMenu = first.index;
        mMenuEventQueue.pop_front();
    }
}

void GfxMenu::RenderAction(gfx::Painter& painter, const Action& action_item, const gfx::FPoint& item_point) const
{
    const auto* ptr = &action_item;
    const auto* action = ptr->action;
    const auto checked = action->isChecked();
    const auto enabled = action->isEnabled() && mEnabled;
    const auto& text = app::ToUtf8(action->text());

    gfx::FRect item_box;
    item_box.Move(item_point);
    item_box.Resize(mMenuWidth, mMenuItemHeight);
    const auto& text_area = item_box.SubRect(mIconAreaWidth, 0.0f);
    const auto& icon_area = item_box.SubRect(0.0f, 0.0f, mIconAreaWidth, mMenuItemHeight);
    const auto icon_rect = base::CenterRectOnRect(icon_area, gfx::FRect(0.0f, 0.0f, 16.0f, 16.0f));

    gfx::DrawTextRect(painter, text, "app://fonts/OpenSans-Regular.ttf", mFontSize, text_area,
        enabled ? CreateColor(QPalette::Text, QPalette::Active) : CreateColor(QPalette::Text, QPalette::Disabled),
        gfx::TextAlign::AlignLeft | gfx::TextAlign::AlignVCenter);

    if (action->isCheckable())
    {
        gfx::FillRect(painter, icon_rect, CreateColor(QPalette::AlternateBase));
        if (action->isChecked())
            gfx::DrawImage(painter, icon_rect, res::CheckIcon, CreateColor(QPalette::Text), gfx::BlendMode::Alpha);
    }
    else if (ptr->icon)
    {
        gfx::DrawBitmap(painter, icon_rect, ptr->icon, ptr->bitmap_gpu_id, ptr->bitmap_gpu_name);
    }
}

void GfxMenu::Render(gfx::Painter& painter) const
{
    // draw menu background
    {
        gfx::Transform model;
        model.MoveTo(ToGfx(mMenuPosition));
        model.Resize(mMenuWidth, mMenuHeight);

        // drop shadow
        {
            model.Translate(2.0f, 2.0f);
            //painter.Draw(gfx::Rectangle(), model, CreateMaterial(QPalette::Shadow));
            model.Translate(-2.0f, -2.0f);
        }

        // should be either window or base color role
        painter.Draw(gfx::Rectangle(), model, CreateMaterial(QPalette::Window));

        // for bevels and 3d effects we have light, midlight, dark, mid and shadow
        model.Resize(mMenuWidth-2.0f, mMenuHeight-2.0f);
        model.Translate(1.0f, 1.0f);
        //painter.Draw(gfx::Rectangle(gfx::Rectangle::Style::Outline), model, CreateMaterial(QPalette::Dark));

    }

    gfx::FPoint item_point;
    item_point.SetX(mMenuPosition.x());
    item_point.SetY(mMenuPosition.y());

    for (size_t i=0; i<mMenuItems.size(); ++i)
    {
        const auto& item = mMenuItems[i];
        if (i == mCurrentItem && !std::holds_alternative<ScrollableActionList>(item))
        {
            gfx::FRect item_box;
            item_box.Move(item_point);
            item_box.Resize(mMenuWidth, mMenuItemHeight);
            gfx::FillRect(painter, item_box, CreateColor(QPalette::AlternateBase));
            gfx::DrawRectOutline(painter, item_box, CreateColor(QPalette::Highlight));
        }

        if (const auto* ptr = std::get_if<Action>(&item))
        {
            RenderAction(painter, *ptr, item_point);

            item_point.Translate(0.0f, mMenuItemHeight);
        }
        else if (const auto* list = std::get_if<ScrollableActionList>(&item))
        {
            const auto rows = list->GetVisibleCount();
            for (size_t row=0; row<rows; ++row)
            {
                if (i == mCurrentItem && (int)row == list->hover_row)
                {
                    gfx::FRect item_box;
                    item_box.Move(item_point);
                    item_box.Resize(mMenuWidth, mMenuItemHeight);
                    gfx::FillRect(painter, item_box, CreateColor(QPalette::AlternateBase));
                    gfx::DrawRectOutline(painter, item_box, CreateColor(QPalette::Highlight));
                }
                RenderAction(painter, list->actions[list->first + row], item_point);

                // show that there's more to scroll
                const bool more_above = row == 0 && list->first > 0;
                const bool more_below = row + 1 == rows && list->first + rows < list->actions.size();
                if (more_above || more_below)
                {
                    gfx::FRect button_rect;
                    button_rect.Resize(15.0f, mMenuItemHeight);
                    button_rect.Move(item_point);
                    button_rect.Translate(mMenuWidth-25.0f, 0.0f);
                    gfx::DrawButtonIcon(painter, button_rect, CreateColor(QPalette::Text, QPalette::Active),
                                        more_above ? gfx::ButtonIcon::ArrowUp : gfx::ButtonIcon::ArrowDown);
                }
                item_point.Translate(0.0f, mMenuItemHeight);
            }
        }
        else if (const auto* ptr = std::get_if<Separator>(&item))
        {
            gfx::FRect item_box;
            item_box.Move(item_point);
            item_box.Resize(mMenuWidth, mSeparatorHeight);
            auto color = CreateColor(QPalette::Light);
            color.SetAlpha(0.6f);
            gfx::DrawHLine(painter, item_box, color, 0.5f);

            item_point.Translate(0.0f, mSeparatorHeight);
        }
        else if (const auto* ptr = std::get_if<Submenu>(&item))
        {
            gfx::FRect item_box;
            item_box.Move(item_point);
            item_box.Resize(mMenuWidth, mMenuItemHeight);
            const auto& text_area = item_box.SubRect(mIconAreaWidth, 0.0f);
            const auto& icon_area = item_box.SubRect(0.0f, 0.0f, mIconAreaWidth, mMenuItemHeight);
            const auto& menu = ptr->menu;
            const auto& text = app::ToUtf8(menu->GetText());
            const bool enabled = menu->IsEnabled() && mEnabled;

            const auto color = enabled ? CreateColor(QPalette::Text, QPalette::Active) : CreateColor(QPalette::Text, QPalette::Disabled);

            gfx::DrawTextRect(painter, text + " ...", "app://fonts/OpenSans-Regular.ttf", mFontSize, text_area,
                              color, gfx::TextAlign::AlignLeft | gfx::TextAlign::AlignVCenter);

            gfx::FRect button_rect;
            button_rect.Resize(15.0f, mMenuItemHeight);
            button_rect.Move(item_point);
            button_rect.Translate(mMenuWidth-25.0f, 0.0f);
            gfx::DrawButtonIcon(painter, button_rect, color, gfx::ButtonIcon::ArrowRight);
            if (ptr->icon)
            {
                const auto icon_rect = base::CenterRectOnRect(icon_area, gfx::FRect(0.0f, 0.0f, 16.0f, 16.0f));
                gfx::DrawBitmap(painter, icon_rect, ptr->icon, ptr->bitmap_gpu_id, ptr->bitmap_gpu_name);
            }
            // we used to recurse here and do the submenu paint here, but
            // if the submenu overlaps *this* menu then we end up drawing
            // rest of this menu over the submenu which should overlap
            // any this menu item.
            item_point.Translate(0.0f, mMenuItemHeight);
        }
    }

    if (mCurrentMenu >= mMenuItems.size())
        return;

    // Recurse to sub-menu to paint.
    if (const auto* ptr = std::get_if<Submenu>(&mMenuItems[mCurrentMenu]))
    {
        if (ptr->menu->IsEnabled())
            ptr->menu->Render(painter);
    }
}

void GfxMenu::QueueSubmenuUpdate(size_t index, MenuEvent event)
{
    if (mMenuEventQueue.empty() && mCurrentMenu == index)
        return;

    SubmenuEvent e;
    e.event = event;
    e.time  = 0.16f;
    e.index = index;

    if (mMenuEventQueue.empty())
    {
        mMenuEventQueue.push_back(e);
    }
    else
    {
        const auto& back = mMenuEventQueue.back();
        if (back.event == event)
            return;

        mMenuEventQueue[0] = e;
    }
}

gfx::MaterialInstance GfxMenu::CreateMaterial(QPalette::ColorRole role, QPalette::ColorGroup group) const
{
    return gfx::CreateMaterialFromColor(ToGfx(mPalette.color(group, role)));
}
gfx::Color4f GfxMenu::CreateColor(QPalette::ColorRole role, QPalette::ColorGroup group) const
{
    return ToGfx(mPalette.color(group, role));
}


} // namespace gui
