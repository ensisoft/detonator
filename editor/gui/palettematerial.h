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

#pragma once

#include "config.h"

#include "warnpush.h"
#  include <QWidget>
#  include <QPointer>
#  include <QAbstractItemModel>
#  include <QStandardItemModel>
#  include "ui_palettematerial.h"
#include "warnpop.h"

#include <string>

#include "game/enum.h"
#include "editor/app/types.h"
#include "editor/gui/utility.h"
#include "editor/gui/types.h"

namespace app {
    class Workspace;
} //

namespace gui
{
    class PaletteMaterial : public QWidget
    {
        Q_OBJECT

    public:
        PaletteMaterial(const app::Workspace* workspace, QWidget* parent);

        void SetMaterialPreviewScale(const Size2Df& scale)
        { mPreviewScale = scale; }

        void SetLabel(const QString& str)
        {
            SetValue(mUI.label, str);
        }
        void SetPaletteIndex(std::size_t index)
        {
            mPaletteIndex = index;
        }
        // Clear the material/tile, drawable and occlusion comboboxes so that
        // they have no value and show no text. This is used when there's no
        // palette entry for the widget. The tile index is not changed, i.e. it
        // remains as the default for when the palette entry gets created.
        void ClearValues();

        void SetMultiMaterialEntry(const app::AnyString& material_id,
                                   const app::AnyString& drawable_id,
                                   game::TileOcclusion occlusion);

        void SetTilemapEntry(const app::AnyString& drawable_id,
            uint16_t tile_index, game::TileOcclusion occlusion);

        app::AnyString GetPreviewId() const
        {
            return mPreviewMaterialId;
        }

        app::AnyString GetTilemapMaterialId() const
        {
            return mTilemapMaterialId;
        }

        app::AnyString GetMaterialId() const
        {
            // in tilemap mode the combobox has tiles and not materials.
            if (mPaletteType == game::TilemapPaletteType::Tilemap)
                return app::AnyString();
            return GetItemId(mUI.cmbMaterial);
        }
        app::AnyString GetDrawableId() const
        {
            return GetItemId(mUI.cmbDrawable);
        }

        std::size_t GetPaletteIndex() const
        {
            return mPaletteIndex;
        }
        game::TileOcclusion GetOcclusion() const
        {
            return GetValue(mUI.cmbOcclusion);
        }

        // The selected tile. A palette entry is created by selecting a tile
        // so there's always a tile selected when this is called.
        // Whether a tile has been selected. This is the case when the palette
        // type is tilemap and the palette entry exists.
        bool HasTileSelection() const
        {
            return mPaletteType == game::TilemapPaletteType::Tilemap &&
                   mUI.cmbMaterial->currentIndex() != -1;
        }

        unsigned GetTileIndex() const
        {
            ASSERT(mPaletteType == game::TilemapPaletteType::Tilemap);
            const auto index = mUI.cmbMaterial->currentIndex();
            ASSERT(index != -1);
            return mUI.cmbMaterial->itemData(index, Qt::UserRole).toUInt();
        }

        // Set the list of tiles that the material combobox shows when the palette
        // type is Tilemap. The model is owned by the caller and can be shared by all
        // the palette widgets. Each item must have the tile preview as the icon and
        // the tile index as Qt::UserRole data. Pass nullptr for no tiles.
        void SetTileModel(QAbstractItemModel* model);
        const QAbstractItemModel* GetTileModel() const
        {
            return mTileModel;
        }

        void SetPreview(const std::shared_ptr<const gfx::IBitmap>& bitmap, const app::AnyString& id);
        void ClearPreview();

        void UpdateMaterialList(const ResourceList& list);
        void UpdateDrawableList(const ResourceList& list);

        void SetPaletteType(game::TilemapPaletteType palette);
        void SetTilemapMaterialId(app::AnyString id)
        {
            mTilemapMaterialId = std::move(id);
        }

    signals:
        // the user changed some value of the palette entry.
        void ValueChanged(const PaletteMaterial* material);
        // the user wants to delete the whole palette entry.
        void DeleteEntry(const PaletteMaterial* material);

    private slots:
        void on_btnSelectMaterial_clicked();
        void on_btnDeleteEntry_clicked();
        void on_cmbMaterial_currentIndexChanged(int);
        void on_cmbDrawable_currentIndexChanged(int);
        void on_cmbOcclusion_currentIndexChanged(int);
    private:
        void UpdateComboModel();
        void EnableEntryValues();
        void UseComboModel(QAbstractItemModel* model);
    private:
        Ui::PaletteMaterial mUI;
    private:
        // the model that the material combo has by default.
        QAbstractItemModel* mMaterialModel = nullptr;
        // model with no items
        QStandardItemModel* mNoTilesModel = nullptr;
        // the (shared) model with the tiles of the tilemap material.
        QPointer<QAbstractItemModel> mTileModel;
        const app::Workspace* mWorkspace = nullptr;
        app::AnyString mTilemapMaterialId;
        app::AnyString mPreviewMaterialId;
        QWidget* mParent = nullptr;
        std::size_t mPaletteIndex = 0;
        Size2Df mPreviewScale = {1.0f, 1.0f};
        game::TilemapPaletteType mPaletteType =
            game::TilemapPaletteType::MultiMaterial;
    private:

    };
} // namespace