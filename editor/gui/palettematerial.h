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
        void ResetMaterial();
        void SetMaterial(const app::AnyString& id);
        void SetTileIndex(unsigned tile_index);

        void ResetDrawable();
        void SetDrawable(const app::AnyString& id);

        bool HasSelectedMaterial() const;
        bool HasSelectedDrawable() const;

        void SetOcclusion(game::TileOcclusion sort)
        {
            SetValue(mUI.cmbOcclusion, sort);
        }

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

        unsigned GetTileIndex() const
        {
            return mTileIndex;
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
        void ValueChanged(const PaletteMaterial* material);

    private slots:
        void on_btnSelectMaterial_clicked();
        void on_btnSetMaterialParams_clicked();
        void on_btnResetMaterial_clicked();
        void on_btnResetDrawable_clicked();
        void on_cmbMaterial_currentIndexChanged(int);
        void on_cmbDrawable_currentIndexChanged(int);
        void on_cmbOcclusion_currentIndexChanged(int);
    private:
        Ui::PaletteMaterial mUI;
    private:
        const app::Workspace* mWorkspace = nullptr;
        app::AnyString mTilemapMaterialId;
        app::AnyString mPreviewMaterialId;
        QWidget* mParent = nullptr;
        std::size_t mPaletteIndex = 0;
        std::uint16_t mTileIndex = 0;
        Size2Df mPreviewScale = {1.0f, 1.0f};
        game::TilemapPaletteType mPaletteType =
            game::TilemapPaletteType::MultiMaterial;
    private:

    };
} // namespace