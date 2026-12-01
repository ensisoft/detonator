// Copyright (C) 2020-2021 Sami Väisänen
// Copyright (C) 2020-2021 Ensisoft http://www.ensisoft.com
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

#include "game/enum.h"
#include "editor/app/workspace.h"
#include "editor/gui/palettematerial.h"
#include "editor/gui/dlgmaterial.h"
#include "editor/gui/utility.h"
#include "editor/gui/translation.h"

namespace {
    // A fabricated item in the drawable list that stands for the default
    // tile shape, i.e. no drawable. Selecting it clears the selection.
    constexpr auto BuiltinTileShapeId   = "_builtin_tile_shape";
    constexpr auto BuiltinTileShapeName = "Builtin Tile Shape";
} // namespace

namespace gui
{
PaletteMaterial::PaletteMaterial(const app::Workspace* workspace, QWidget* parent)
   : QWidget(parent)
   , mWorkspace(workspace)
   , mParent(parent)
{
    mUI.setupUi(this);

    // The material combo has a double purpose. When the palette type is
    // MultiMaterial it selects a material resource. When the type is Tilemap
    // it selects a tile from the tilemap. The combo is switched between models
    // and the default (material) model needs to survive that.
    mMaterialModel = mUI.cmbMaterial->model();
    mMaterialModel->setParent(this);
    mNoTilesModel = new QStandardItemModel(this);

    PopulateFromEnum<game::TileOcclusion>(mUI.cmbOcclusion);
    SetEnabled(mUI.btnDeleteEntry, false);
    SetPaletteType(game::TilemapPaletteType::MultiMaterial);
}

void PaletteMaterial::ClearValues()
{
    SetValue(mUI.cmbMaterial, -1);
    SetValue(mUI.cmbDrawable, -1);
    SetValue(mUI.cmbOcclusion, -1);
    SetPlaceholderText(mUI.cmbDrawable, "");
    SetPlaceholderText(mUI.cmbMaterial, game::IsTilemapPalette(mPaletteType)
        ? "Select Tile to Start"
        : "Select Material to Start");
    // the entry is created by selecting the material/tile. Until
    // then there's nothing else to edit.
    SetEnabled(mUI.cmbDrawable, false);
    SetEnabled(mUI.cmbOcclusion, false);
    SetEnabled(mUI.btnDeleteEntry, false);
    ClearPreview();
}

void PaletteMaterial::SetMultiMaterialEntry(const app::AnyString& material_id, const app::AnyString& drawable_id, game::TileOcclusion occlusion)
{
    ASSERT(mPaletteType == game::TilemapPaletteType::MultiMaterial);
    SetValue(mUI.cmbMaterial, ListItemId(material_id));
    SetValue(mUI.cmbDrawable, ListItemId(drawable_id));
    SetValue(mUI.cmbOcclusion, occlusion);
    SetPlaceholderText(mUI.cmbDrawable, "Builtin Tile Shape");
    SetEnabled(mUI.cmbDrawable, true);
    SetEnabled(mUI.cmbOcclusion, true);
    SetEnabled(mUI.btnDeleteEntry, true);
}

void PaletteMaterial::SetTilemapEntry(const app::AnyString& drawable_id, uint16_t tile_index, game::TileOcclusion occlusion)
{
    ASSERT(game::IsTilemapPalette(mPaletteType));
    SetValue(mUI.cmbDrawable, ListItemId(drawable_id));
    SetValue(mUI.cmbOcclusion, occlusion);
    SetPlaceholderText(mUI.cmbDrawable, "Builtin Tile Shape");
    SetEnabled(mUI.cmbDrawable, true);
    SetEnabled(mUI.cmbOcclusion, true);
    SetEnabled(mUI.btnDeleteEntry, true);

    // the tile model (the tiles) must have been set before this.
    {
        QSignalBlocker s(mUI.cmbMaterial);
        const auto index = mUI.cmbMaterial->findData(QVariant(static_cast<unsigned>(tile_index)), Qt::UserRole);
        mUI.cmbMaterial->setCurrentIndex(index);
    }
}

void PaletteMaterial::SetTileModel(QAbstractItemModel* model)
{
    mTileModel = model;
    UpdateComboModel();
}

void PaletteMaterial::UseComboModel(QAbstractItemModel* model)
{
    if (mUI.cmbMaterial->model() == model)
        return;
    QSignalBlocker s(mUI.cmbMaterial);

    // when replacing a model that has tiles with another model that has tiles
    // then try to maintain the selected tile.
    QVariant tile;
    if (mUI.cmbMaterial->model() != mMaterialModel && model != mMaterialModel)
        tile = mUI.cmbMaterial->currentData(Qt::UserRole);

    mUI.cmbMaterial->setModel(model);
    mUI.cmbMaterial->setCurrentIndex(-1);
    if (tile.isValid())
        mUI.cmbMaterial->setCurrentIndex(mUI.cmbMaterial->findData(tile, Qt::UserRole));
}

void PaletteMaterial::UpdateComboModel()
{
    if (game::IsTilemapPalette(mPaletteType))
    {
        UseComboModel(mTileModel ? mTileModel.data() : mNoTilesModel);
        mUI.cmbMaterial->setIconSize(QSize(32, 32));
        mUI.cmbMaterial->setToolTip("Tile from the tilemap material");
        mUI.btnSelectMaterial->setToolTip("Select tile at palette index");
    }
    else if (mPaletteType == game::TilemapPaletteType::MultiMaterial)
    {
        UseComboModel(mMaterialModel);
        mUI.cmbMaterial->setIconSize(QSize());
        mUI.cmbMaterial->setToolTip("Material that is set on the tile");
        mUI.btnSelectMaterial->setToolTip("Select material at palette index");
    } else BUG("Missing palette type handling.");
}

void PaletteMaterial::UpdateMaterialList(const ResourceList& list)
{
    // always update the material model, regardless of what the
    // combo is currently showing.
    UseComboModel(mMaterialModel);
    SetList(mUI.cmbMaterial, list);
    // switch back to the tile model if needed. This also restores the
    // tile selection that was lost on the model switches.
    UpdateComboModel();
}

void PaletteMaterial::UpdateDrawableList(const ResourceList& list)
{
    ResourceListItem builtin;
    builtin.id   = BuiltinTileShapeId;
    builtin.name = BuiltinTileShapeName;

    ResourceList items;
    items.push_back(std::move(builtin));
    items.insert(items.end(), list.begin(), list.end());
    SetList(mUI.cmbDrawable, items);
}

void PaletteMaterial::SetPreview(const std::shared_ptr<const gfx::IBitmap>& bitmap, const app::AnyString& id)
{
    if (bitmap)
        SetImage(mUI.preview, *bitmap);
    else
        SetImage(mUI.preview, QPixmap());

    mPreviewMaterialId = id;
}

void PaletteMaterial::ClearPreview()
{
    SetImage(mUI.preview, QPixmap());
    mPreviewMaterialId.Clear();
}

void PaletteMaterial::SetPaletteType(game::TilemapPaletteType palette)
{
    if (palette == game::TilemapPaletteType::Tilemap)
    {
        SetVisible(mUI.cmbDrawable, true);
        SetVisible(mUI.cmbMaterial, true);
        SetVisible(mUI.cmbOcclusion, true);
        SetVisible(mUI.btnSelectMaterial, true);
    }
    else if (palette == game::TilemapPaletteType::PackedTilemap)
    {
        SetVisible(mUI.cmbDrawable, false);
        SetVisible(mUI.cmbMaterial, true);
        SetVisible(mUI.cmbOcclusion, false);
        SetVisible(mUI.btnSelectMaterial, true);
    }
    else if (palette == game::TilemapPaletteType::MultiMaterial)
    {
        SetVisible(mUI.cmbDrawable, true);
        SetVisible(mUI.cmbMaterial, true);
        SetVisible(mUI.cmbOcclusion, true);
        SetVisible(mUI.btnSelectMaterial, true);
    }
    // the preview shows a tile when in tilemap mode. Clear it when leaving
    // the mode, the owner will then refresh the previews as needed.
    if (game::IsTilemapPalette(mPaletteType) && !game::IsTilemapPalette(palette))
        ClearPreview();

    mPaletteType = palette;
    UpdateComboModel();
}

void PaletteMaterial::on_btnSelectMaterial_clicked()
{
    // in tilemap mode the button selects a tile from the tilemap material
    if (game::IsTilemapPalette(mPaletteType))
    {
        const auto tilemap = mWorkspace->FindMaterialClassById(mTilemapMaterialId);
        if (!tilemap)
            return;

        DlgTileChooser dlg(mParent, tilemap);
        if (mUI.cmbMaterial->currentIndex() != -1)
            dlg.SetTileIndex(GetTileIndex());
        if (dlg.exec() == QDialog::Rejected)
            return;

        {
            QSignalBlocker s(mUI.cmbMaterial);
            const auto index = mUI.cmbMaterial->findData(QVariant(dlg.GetTileIndex()), Qt::UserRole);
            mUI.cmbMaterial->setCurrentIndex(index);
        }
        EnableEntryValues();
        emit ValueChanged(this);
        return;
    }

    // using *this* as the parent to DlgMaterial sometimes fucks up the
    // rendering and the tilemap widget goes blank.
    // This seems similar to previous bug in the UI widget that was
    // fixed in commit  a7c167ca991f9c0a688212f4c926fc32d9cea77a
    DlgMaterial dlg(mParent, mWorkspace, false);

    dlg.SetPreviewScale(mPreviewScale);
    dlg.SetSelectedMaterialId(GetItemId(mUI.cmbMaterial));
    dlg.ShowTileIndex(false);

    if (dlg.exec() == QDialog::Rejected)
        return;

    SetValue(mUI.cmbMaterial, ListItemId(dlg.GetSelectedMaterialId()));
    EnableEntryValues();

    emit ValueChanged(this);
}

// Selecting a material/tile is what creates a palette entry. After that
// the rest of the entry values can be edited.
void PaletteMaterial::EnableEntryValues()
{
    if (mUI.cmbOcclusion->currentIndex() == -1)
        SetValue(mUI.cmbOcclusion, game::TileOcclusion::None);

    SetEnabled(mUI.cmbDrawable, true);
    SetEnabled(mUI.cmbOcclusion, true);
    SetEnabled(mUI.btnDeleteEntry, true);
}

void PaletteMaterial::on_btnDeleteEntry_clicked()
{
    emit DeleteEntry(this);
}

void PaletteMaterial::on_cmbMaterial_currentIndexChanged(int)
{
    EnableEntryValues();
    emit ValueChanged(this);
}

void PaletteMaterial::on_cmbDrawable_currentIndexChanged(int index)
{
    // selecting the builtin tile shape means no drawable. Clear the
    // selection which then shows the placeholder text.
    if (index != -1)
    {
        const QString id = GetItemId(mUI.cmbDrawable);
        if (id == BuiltinTileShapeId)
            SetValue(mUI.cmbDrawable, -1);
    }

    emit ValueChanged(this);
}

void PaletteMaterial::on_cmbOcclusion_currentIndexChanged(int)
{
    emit ValueChanged(this);
}

} // namespace

