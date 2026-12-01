// Copyright (C) 2020-2022 Sami Väisänen
// Copyright (C) 2020-2022 Ensisoft http://www.ensisoft.com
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
#  include "ui_dlgtilelayer.h"
#  include <QDialog>
#include "warnpop.h"

#include <string>

#include "base/assert.h"
#include "game/tilemap.h"
#include "game/tilemap_types.h"
#include "game/tilemap_layer_class.h"
#include "editor/app/workspace.h"
#include "editor/gui/utility.h"
#include "editor/gui/dlgmaterial.h"

namespace app {
    class Workspace;
} //

namespace gui
{
    class DlgLayer : public QDialog
    {
        Q_OBJECT

    public:
        DlgLayer(const app::Workspace* workspace, QWidget* parent, unsigned map_width, unsigned map_height)
          : QDialog(parent)
          , mWorkspace(workspace)
          , mMapWidth(map_width)
          , mMapHeight(map_height)
        {
            mUI.setupUi(this);
            PopulateFromEnum<game::TilemapLayerClass::Type>(mUI.cmbLayerType);
            PopulateFromEnum<game::TilemapLayerClass::Storage>(mUI.cmbLayerStorage);
            PopulateFromEnum<game::TilemapLayerClass::Cache>(mUI.cmbLayerCache);
            PopulateFromEnum<game::TilemapLayerClass::Resolution>(mUI.cmbLayerResolution);
            PopulateFromEnum<game::TilemapLayerClass::PaletteType>(mUI.cmbPaletteType);
            SetValue(mUI.cmbLayerStorage,    game::TilemapLayerClass::Storage::Dense);
            SetValue(mUI.cmbLayerCache,      game::TilemapLayerClass::Cache::Automatic);
            SetValue(mUI.cmbLayerResolution, game::TilemapLayerClass::Resolution::Original);
            SetRange(mUI.tilePaletteIndex, -1, 254);
            SetRange(mUI.tileDataValue, -0x800000, 0xFFFFFF); // min is 24 bit signed and max is 24bit unsigned
            on_cmbLayerType_currentIndexChanged(0);
        }
        std::string GetName() const
        { return GetValue(mUI.layerName); }
        game::TilemapLayerClass::Type GetLayerType() const
        { return GetValue(mUI.cmbLayerType); }
        game::TilemapLayerClass::Storage GetLayerStorage() const
        { return GetValue(mUI.cmbLayerStorage); }
        game::TilemapLayerClass::Cache GetLayerCache() const
        { return GetValue(mUI.cmbLayerCache); }
        game::TilemapLayerClass::Resolution GetLayerResolution() const
        { return GetValue(mUI.cmbLayerResolution); }
        game::TilemapLayerClass::PaletteType GetPaletteType() const
        { return GetValue(mUI.cmbPaletteType); }
        std::int32_t GetTileDataValue() const
        { return GetValue(mUI.tileDataValue); }
        std::int32_t GetTilePaletteIndex() const
        { return GetValue(mUI.tilePaletteIndex); }
    private slots:
        void on_btnAccept_clicked()
        {
            if (!MustHaveInput(mUI.layerName))
                return;
            accept();
        }
        void on_btnCancel_clicked()
        {
            reject();
        }
        void on_btnResetPaletteIndex_clicked()
        {
            SetValue(mUI.tilePaletteIndex, -1);
        }
        void on_cmbLayerType_currentIndexChanged(int)
        {
            const game::TilemapLayerClass::Type type = GetValue(mUI.cmbLayerType);
            if (game::TilemapLayerClass::HasRenderComponent(type))
            {
                SetEnabled(mUI.tilePaletteIndex, true);
                SetEnabled(mUI.cmbPaletteType, true);
            }
            else
            {
                SetValue(mUI.tilePaletteIndex, -1);
                SetEnabled(mUI.tilePaletteIndex, false);
                SetEnabled(mUI.cmbPaletteType, false);
            }

            if ( game::TilemapLayerClass::HasDataComponent(type))
            {
                const auto [data_min, data_max] = game::detail::GetTileDataRange(type);
                const uint32_t value = GetValue(mUI.tileDataValue);
                if (value < data_min || value > data_max)
                    SetValue(mUI.tileDataValue, 0);

                SetRange(mUI.tileDataValue, data_min, data_max);
                SetEnabled(mUI.tileDataValue, true);
            }
            else
            {
                SetValue(mUI.tileDataValue, 0);
                SetEnabled(mUI.tileDataValue, false);
            }
        }
    private:
        Ui::DlgTileLayer mUI;
    private:
        const app::Workspace* mWorkspace = nullptr;
        const unsigned mMapWidth  = 0;
        const unsigned mMapHeight = 0;
    };
} // namespace
