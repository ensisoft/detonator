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

#define LOGTAG "gui"

#include "config.h"

#include "warnpush.h"
#  include <QMessageBox>
#  include <QFileDialog>
#  include <QFileInfo>
#  include <nlohmann/json.hpp>
#include "warnpop.h"

#include <algorithm>

#include "base/json.h"
#include "graphics/material.h"
#include "graphics/material_class.h"
#include "graphics/material_instance.h"
#include "graphics/painter.h"
#include "graphics/drawing.h"
#include "graphics/texture_file_source.h"
#include "editor/app/eventlog.h"
#include "editor/gui/drawing.h"
#include "editor/gui/utility.h"
#include "editor/gui/dlgtilemap.h"
#include "editor/gui/imgpack.h"

namespace gui
{

namespace {
ImagePack::Tilemap ReadTilemapFromUI(const Ui::DlgTilemap& ui)
{
    ImagePack::Tilemap map;
    const glm::ivec2 tile_size    = GetValue(ui.tileSize);
    const glm::ivec2 tile_offset  = GetValue(ui.tileOffset);
    const glm::ivec2 tile_spacing = GetValue(ui.tileSpacing);
    map.tile_width  = tile_size.x;
    map.tile_height = tile_size.y;
    map.xoffset     = tile_offset.x;
    map.yoffset     = tile_offset.y;
    map.xspacing    = tile_spacing.x;
    map.yspacing    = tile_spacing.y;
    return map;
}
} // namespace

DlgTilemap::DlgTilemap(QWidget* parent) : QDialog(parent)
{
    mUI.setupUi(this);
    mUI.widget->onPaintScene   = std::bind(&DlgTilemap::OnPaintScene, this, std::placeholders::_1, std::placeholders::_2);
    mUI.widget->onMouseMove    = std::bind(&DlgTilemap::OnMouseMove, this, std::placeholders::_1);
    mUI.widget->onMousePress   = std::bind(&DlgTilemap::OnMousePress, this, std::placeholders::_1);
    mUI.widget->onMouseRelease = std::bind(&DlgTilemap::OnMouseRelease, this, std::placeholders::_1);
    mUI.widget->onKeyPress     = std::bind(&DlgTilemap::OnKeyPress, this, std::placeholders::_1);
    mUI.widget->onZoomOut = [this]() {
        float zoom = GetValue(mUI.zoom);
        SetValue(mUI.zoom, zoom - 0.1);
    };
    mUI.widget->onZoomIn = [this]() {
        float zoom = GetValue(mUI.zoom);
        SetValue(mUI.zoom, zoom + 0.2);
    };
    mUI.widget->onInitScene = [this](unsigned, unsigned) {
        mTimer.setInterval(1000.0/60.0);
        mTimer.start();
    };

    connect(this, &QDialog::finished, this,  &DlgTilemap::finished);
    connect(&mTimer, &QTimer::timeout, this, &DlgTilemap::timer);

    PopulateFromEnum<gfx::TextureFileSource::ColorSpace>(mUI.cmbColorSpace);
    PopulateFromEnum<gfx::MaterialClass::MinTextureFilter>(mUI.cmbMinFilter);
    PopulateFromEnum<gfx::MaterialClass::MagTextureFilter>(mUI.cmbMagFilter);
    SetEnabled(mUI.btnExport, false);
    SetValue(mUI.zoom, 1.0f);
    SetValue(mUI.tileOffset,  glm::ivec2(0, 0));
    SetValue(mUI.tileSize,    glm::ivec2(32, 32));
    SetValue(mUI.tileSpacing, glm::ivec2(0, 0));
    SetValue(mUI.cmbColorSpace, gfx::TextureFileSource::ColorSpace::sRGB);
}

DlgTilemap::~DlgTilemap()
{}

void DlgTilemap::LoadImage(const QString& file)
{
    const QFileInfo info(file);
    const auto& name = info.baseName();

    std::string file_uri  = app::ToUtf8(file);
    std::string file_name = app::ToUtf8(name);
    auto source = std::make_unique<gfx::TextureFileSource>();
    source->SetFileName(file_uri);
    source->SetName(file_name);
    source->SetColorSpace(GetValue(mUI.cmbColorSpace));
    auto bitmap = source->GetData();
    if (!bitmap)
    {
        QMessageBox msg(this);
        msg.setStandardButtons(QMessageBox::Ok);
        msg.setIcon(QMessageBox::Critical);
        msg.setText("The selected image file could not be loaded.");
        msg.exec();
        return;
    }

    const auto img_width = bitmap->GetWidth();
    const auto img_height = bitmap->GetHeight();
    const auto width  = mUI.widget->width();
    const auto height = mUI.widget->height();
    const auto scale = std::min((float)width/(float)img_width,
                                (float)height/(float)img_height);
    mTrackingOffset = QPoint(0, 0);
    mWidth  = img_width;
    mHeight = img_height;
    mClass = std::make_shared<gfx::MaterialClass>(gfx::MaterialClass::Type::Texture);
    mClass->SetSurfaceType(gfx::MaterialClass::SurfaceType::Transparent);
    mClass->SetTexture(std::move(source));
    mClass->SetTextureRect(gfx::FRect(0.0f, 0.0f, 1.0f, 1.0f));
    mMaterial = gfx::CreateMaterialInstance(mClass);
    SetValue(mUI.imageFile, info.absoluteFilePath());
    SetValue(mUI.zoom, scale);
    SetEnabled(mUI.btnExport, true);

    const auto& json = app::FindImageJsonFile(file);
    if (json.isEmpty())
        return;

    ImagePack pack;
    if (!ReadImagePack(json, &pack) || !pack.tilemap.has_value())
        return;

    const auto& tilemap = pack.tilemap.value();
    SetValue(mUI.tileOffset,  glm::ivec2(tilemap.xoffset,   tilemap.yoffset));
    SetValue(mUI.tileSize,    glm::ivec2(tilemap.tile_width, tilemap.tile_height));
    SetValue(mUI.tileSpacing, glm::ivec2(tilemap.xspacing,  tilemap.yspacing));
}

void DlgTilemap::on_widgetColor_colorChanged(const QColor& color)
{
    mUI.widget->SetClearColor(ToGfx(color));
}

void DlgTilemap::on_btnSelectImage_clicked()
{
    const auto ret = QFileDialog::getOpenFileName(this,
        tr("Select Image File"), "",
        tr("Images (*.png *.jpg *.jpeg)"));
    if (ret.isEmpty())
        return;
    LoadImage(ret);
}

void DlgTilemap::on_btnExport_clicked()
{
    const QString image_file = GetValue(mUI.imageFile);
    const QFileInfo image_file_info(GetValue(mUI.imageFile));

    QString json_file = image_file;
    json_file.remove(image_file_info.suffix());
    json_file.append("json");
    json_file = QFileDialog::getSaveFileName(this,
        tr("Select Save File"), json_file, "*.json");
    if (json_file.isEmpty())
        return;

    // the tilemap is described with the offset of the first tile and the
    // spacing between the tiles. the legacy symmetric padding is left at 0.
    ImagePack pack;
    pack.image_file   = image_file_info.fileName();
    pack.image_width  = mWidth;
    pack.image_height = mHeight;
    pack.padding      = 0;
    pack.tilemap      = ReadTilemapFromUI(mUI);
    pack.color_space  = GetValue(mUI.cmbColorSpace);
    pack.min_filter   = GetValue(mUI.cmbMinFilter);
    pack.mag_filter   = GetValue(mUI.cmbMagFilter);
    pack.premultiply_alpha_hint = GetValue(mUI.chkPremulAlpha);
    pack.premultiply_blend_hint = GetValue(mUI.chkPremulAlphaBlend);

    if (!WriteImagePack(json_file, pack))
    {
        QMessageBox msg(this);
        msg.setStandardButtons(QMessageBox::Ok);
        msg.setIcon(QMessageBox::Critical);
        msg.setText(tr("Failed to write the JSON description file."));
        msg.exec();
    }
    NOTE(QString("Wrote %1").arg(image_file));
}

void DlgTilemap::on_btnClose_clicked()
{
    mClosed = true;
    close();
}

void DlgTilemap::finished()
{
    mClosed = true;
    mUI.widget->Dispose();
}

void DlgTilemap::timer()
{
    mUI.widget->TriggerPaint();
}

void DlgTilemap::OnPaintScene(gfx::Painter& painter, double secs)
{
    SetValue(mUI.widgetColor, mUI.widget->GetCurrentClearColor());

    const float width  = mUI.widget->width();
    const float height = mUI.widget->height();
    painter.SetViewport(0, 0, width, height);

    if (!mMaterial)
    {
        ShowInstruction(
            "Create a tilemap description based on an image.\n\n"
            "INSTRUCTIONS\n"
            "1. Select the tilemap image file.\n"
            "2. Adjust the tile region position.\n"
            "3. Adjust the tile dimensions.\n"
            "4. When the tiles align with the guide grid you're done.\n"
            "5. Click 'Export' to save the tile JSON.\n",
            gfx::FRect(0, 0, width, height),
            painter);
        return;
    }
    mClass->SetFlag(gfx::MaterialClass::Flags::PremultipliedAlpha, GetValue(mUI.chkPremulAlphaBlend));
    mClass->SetTextureMinFilter(GetValue(mUI.cmbMinFilter));
    mClass->SetTextureMagFilter(GetValue(mUI.cmbMagFilter));
    auto* map = mClass->GetTextureMap(0);
    auto* src = map->GetTextureSource(0);
    auto* texture_source = dynamic_cast<gfx::TextureFileSource*>(src);
    texture_source->SetColorSpace(GetValue(mUI.cmbColorSpace));
    texture_source->SetFlag(gfx::TextureFileSource::Flags::PremulAlpha, GetValue(mUI.chkPremulAlpha));

    const float zoom   = GetValue(mUI.zoom);
    const float img_width  = mWidth * zoom;
    const float img_height = mHeight * zoom;
    const auto xpos = (width - img_width) * 0.5f;
    const auto ypos = (height - img_height) * 0.5f;

    gfx::FRect img(0.0f, 0.0f, img_width, img_height);
    img.Translate(xpos, ypos);
    img.Translate(mTrackingOffset.x(), mTrackingOffset.y());
    gfx::FillRect(painter, img, *mMaterial);

    const bool show_grid = GetValue(mUI.chkGrid);
    const auto tilemap = ReadTilemapFromUI(mUI);

    const auto max_rows = tilemap.GetNumTileRows(mHeight);
    const auto max_cols = tilemap.GetNumTileCols(mWidth);
    const int mouse_posx = (mCurrentPoint.x() - mTrackingOffset.x() - xpos) / zoom;
    const int mouse_posy = (mCurrentPoint.y() - mTrackingOffset.y() - ypos) / zoom;

    // figure out the tile under the mouse. when the mouse is in the
    // spacing between tiles (or outside the grid) there's no current tile.
    int current_row = -1;
    int current_col = -1;
    const int rel_x = mouse_posx - (int)tilemap.xoffset;
    const int rel_y = mouse_posy - (int)tilemap.yoffset;
    if (rel_x >= 0 && rel_y >= 0)
    {
        if ((rel_x % tilemap.GetTileBoxWidth()) < (int)tilemap.tile_width)
            current_col = rel_x / tilemap.GetTileBoxWidth();
        if ((rel_y % tilemap.GetTileBoxHeight()) < (int)tilemap.tile_height)
            current_row = rel_y / tilemap.GetTileBoxHeight();
    }

    const gfx::Color4f grid_color(gfx::Color::HotPink, 0.8);

    for (unsigned row=0; row<max_rows; ++row)
    {
        for (unsigned col=0; col<max_cols; ++col)
        {
            // the outline is the tile itself, not the tile plus spacing.
            gfx::FRect tile(0.0f, 0.0f, tilemap.tile_width*zoom, tilemap.tile_height*zoom);
            tile.Translate(xpos, ypos);
            tile.Translate(mTrackingOffset.x(), mTrackingOffset.y());
            tile.Translate(tilemap.GetTileXPos(col) * zoom, tilemap.GetTileYPos(row) * zoom);
            if (show_grid)
            {
                gfx::DrawRectOutline(painter, tile, gfx::CreateMaterialFromColor(grid_color));
            }
            if ((int)row == current_row && (int)col == current_col)
            {
                gfx::DrawRectOutline(painter, tile, gfx::CreateMaterialFromColor(gfx::Color::HotPink));
            }
        }
    }
}
void DlgTilemap::OnMousePress(QMouseEvent* mickey)
{
    if (mickey->button() == Qt::LeftButton)
    {
        mMode = Mode::Selecting;
    }
    else if (mickey->button() == Qt::RightButton)
        mMode = Mode::Tracking;

    mStartPoint = mickey->pos();
}
void DlgTilemap::OnMouseMove(QMouseEvent* mickey)
{
    mCurrentPoint = mickey->pos();

    if (mMode == Mode::Selecting)
    {
        //ToggleSelection();
    }
    else if (mMode == Mode::Tracking)
    {
        mTrackingOffset += (mCurrentPoint - mStartPoint);
        mStartPoint = mCurrentPoint;
    }
}
void DlgTilemap::OnMouseRelease(QMouseEvent* mickey)
{
    mMode = Mode::Nada;
}

bool DlgTilemap::OnKeyPress(QKeyEvent* event)
{
    const auto key   = event->key();
    const auto shift = event->modifiers() & Qt::ShiftModifier;

    if (!shift)
        return false;

    // nudge the position of the first tile by one pixel.
    glm::ivec2 offset = GetValue(mUI.tileOffset);
    if (key == Qt::Key_Up)
        offset.y -= 1;
    else if (key == Qt::Key_Down)
        offset.y += 1;
    else if (key == Qt::Key_Left)
        offset.x -= 1;
    else if (key == Qt::Key_Right)
        offset.x += 1;
    else return false;

    // the widget clamps the value to its min/max range.
    SetValue(mUI.tileOffset, offset);
    return true;
}


} // namespace
