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

#include "warnpush.h"
#  include <QMenu>
#  include <QToolBar>
#  include <QStandardItemModel>
#  include "ui_tilemapwidget.h"
#include "warnpop.h"

#include <memory>
#include <vector>
#include <optional>
#include <unordered_map>

#include "game/tilemap.h"
#include "engine/renderer.h"
#include "editor/gui/mainwidget.h"
#include "editor/gui/tool.h"
#include "editor/gui/dlgtiletool.h"
#include "editor/gui/settings.h"
#include "editor/gui/tileselection.h"

namespace gui
{
    class MouseTool;
    class PaletteMaterial;
    class PlayWindow;

    class TilemapWidget : public MainWidget
    {
        Q_OBJECT

    public:
        TilemapWidget(app::Workspace* workspace);
        TilemapWidget(app::Workspace* workspace, const app::Resource& resource);
       ~TilemapWidget();

        QString GetId() const override;
        QImage TakeScreenshot() const override;
        void InitializeSettings(const UISettings& settings) override;
        void AddActions(QToolBar& bar) override;
        void AddActions(QMenu& menu) override;
        bool SaveState(Settings& settings) const override;
        bool LoadState(const Settings& settings) override;
        bool CanTakeAction(Actions action, const Clipboard* clipboard) const override;
        void Cut(Clipboard& clipboard) override;
        void Copy(Clipboard& clipboard)  const override;
        void Paste(const Clipboard& clipboard) override;
        void ZoomIn() override;
        void ZoomOut() override;
        void ReloadShaders() override;
        void ReloadTextures() override;
        void Shutdown() override;
        void Update(double dt) override;
        void Render() override;
        void Save() override;
        void Undo() override;
        bool HasUnsavedChanges() const override;
        bool OnEscape() override;
        bool OnKeyDown(QKeyEvent* key) override;
        bool GetStats(Stats* stats) const override;
        void Refresh() override;
        void RunGameLoopOnce() override;
        bool StartPreview() override;
        bool StopPreview() override;
        bool TakePreviewScreenshot(const app::AnyString& file) override;
        bool ExecutePreviewEventScript(const app::AnyString& file) override;
        void OnAddResource(const app::Resource* resource) override;
        void OnRemoveResource(const app::Resource* resource) override;
        void OnUpdateResource(const app::Resource* resource) override;
    private slots:
        void on_mapName_textChanged();
        void on_cmbPerspective_currentIndexChanged(int);
        void on_mapTileSize_valueChanged(int);
        void on_mapDimensions_ValueChanged(const Vector2i*);
        void on_tileScale_ValueChanged(const Vector2*);
        void on_btnApplyMapSize_clicked();
        void on_actionSave_triggered();
        void on_actionPreview_triggered();
        void on_actionNewLayer_triggered();
        void on_actionEditLayer_triggered();
        void on_actionDeleteLayer_triggered();
        void on_actionMoveLayerUp_triggered();
        void on_actionMoveLayerDown_triggered();
        void on_btnEditBrushes_clicked();
        void on_btnNewLayer_clicked();
        void on_btnDeleteLayer_clicked();
        void on_btnEditLayer_clicked();
        void on_btnViewReset_clicked();
        void on_btnViewMinus90_clicked();
        void on_btnViewPlus90_clicked();
        void on_btnMoreViewportSettings_clicked();
        void on_widgetColor_colorChanged(QColor color);
        void on_layers_doubleClicked(const QModelIndex& index);
        void on_layerName_textChanged();
        void on_cmbLayerCache_currentIndexChanged(int);
        void on_cmbPaletteType_currentIndexChanged(int);
        void on_cmbTilemap_currentIndexChanged(int);
        void on_layerDepth_valueChanged(int);
        void on_layerIndex_valueChanged(int);
        void on_renderLayer_valueChanged(int);
        void on_cmbMapScript_currentIndexChanged(int);
        void on_chkTickMapScript_stateChanged(int);
        void on_chkUpdateMapScript_stateChanged(int);
        void on_actionNewMapScript_triggered();
        void on_actionEditMapScript_triggered();
        void on_actionResetMapScript_triggered();
        void on_actionScriptVarAdd_triggered();
        void on_actionScriptVarDel_triggered();
        void on_actionScriptVarEdit_triggered();
        void on_btnNewScriptVar_clicked();
        void on_btnEditScriptVar_clicked();
        void on_btnDeleteScriptVar_clicked();
        void on_scriptVarList_customContextMenuRequested(QPoint);
        void on_scriptVarList_doubleClicked(const QModelIndex&);
        void on_chkLayerVisible_stateChanged(int);
        void on_chkLayerEnabled_stateChanged(int);
        void on_chkLayerReadOnly_stateChanged(int);
        void on_tilePaletteIndex_currentIndexChanged(int);
        void on_tileValue_valueChanged(int);
        void on_layers_customContextMenuRequested(const QPoint&);

        void DeleteSelectedTileMaterial();
        void SelectSelectedTileMaterial();

        void StartToolAction();
        void LayerSelectionChanged(const QItemSelection&, const QItemSelection&);
        void PaletteMaterialChanged(const PaletteMaterial* material);
        void PaletteMaterialDeleted(const PaletteMaterial* material);
    private:
        void StartTool(const QString& id);
        void StopTool();
        void DisplayCurrentCameraLocation();
        void SetMapProperties();
        void UpdateScriptVarButtons();
        void SetLayerProperties();
        void DisplayMapProperties();
        void DisplayLayerProperties();
        void DisplaySelection();
        void UpdateLayerPalette();
        void UpdateTileModel(bool force);
        void ClearTileModel();
        void UpdateLayerPaletteUsage();
        void UpdateTilePaletteList();
        void PaintScene(gfx::Painter& painter, double sec);
        void MouseMove(QMouseEvent* mickey);
        void MousePress(QMouseEvent* mickey);
        void MouseRelease(QMouseEvent* mickey);
        void MouseDoubleClick(QMouseEvent* mickey);
        void MouseWheel(QWheelEvent* wheel);
        void MouseZoom(const std::function<void(void)>& zoom_function);
        bool KeyPress(QKeyEvent* key);
        game::TilemapLayerClass* GetCurrentLayer();
        game::TilemapLayer* GetCurrentLayerInstance();
        const game::TilemapLayerClass* GetCurrentLayer() const;
        const game::TilemapLayer* GetCurrentLayerInstance() const;
        size_t GetCurrentLayerIndex() const;
        void GenerateLayerTools(const game::TilemapLayerClass& klass);
        void UpdateToolToolbar();
        void UncheckTools();
        void ModifyCurrentLayer();
        void ReplaceDeletedResources();
        bool SelectLayerOnKey(unsigned index);

        using Tool = TileTool;
        Tool* GetTool(const QString& id, size_t* index = nullptr);
        bool ValidateToolAgainstLayer(const Tool& tool, const game::TilemapLayer& layer);
        void UpdateMaterialLists();
        void RefreshPreviews(bool force);

        struct Tile {
            unsigned col = 0;
            unsigned row = 0;
        };
        std::optional<Tile> FindTileUnderMouse()const;

        static void ToolIntoJson(const Tool& tool, QJsonObject& json);
        static bool ToolFromJson(Tool& tool, const QJsonObject& json);

    private:
        Ui::Tilemap mUI;
        QMenu* mHamburger = nullptr;
        QMenu* mBrushMenu = nullptr;
        QToolBar* mButtonBar = nullptr;
    private:
        class LayerModel;
        class ScriptVarModel;
        class LayerData;
        class TileBrushTool;
        class TileSelectTool;
        class TileMoveTool;

        using ToolFunction = TileToolFunction;
        using ToolShape    = TileToolShape;
        std::vector<std::shared_ptr<Tool>> mTools;

        struct State {
            app::Workspace* workspace = nullptr;
            std::shared_ptr<game::TilemapClass> klass;
            std::unique_ptr<game::Tilemap> map;
            TileSelection selection;
            float camera_offset_x = 0.0f;
            float camera_offset_y = 0.0f;
            engine::Renderer renderer;
        } mState;
        // Preview window (if any)
        std::unique_ptr<PlayWindow> mPreview;

        Settings mTileToolSettings;

        std::unique_ptr<MouseTool> mCurrentTool;
        std::unique_ptr<MouseTool> mCameraTool;
        std::unique_ptr<LayerModel> mModel;
        std::unique_ptr<ScriptVarModel> mScriptVarModel;
        std::unordered_map<std::string,
            std::shared_ptr<LayerData>> mLayerData;
        std::vector<PaletteMaterial*> mPaletteMaterialWidgets;
        // list of tiles (preview + tile index) of the current tilemap material
        // shared by all the palette widgets when the layer palette type is tilemap.
        QStandardItemModel* mTileModel = nullptr;
        std::string mTileModelId;
        std::size_t mHash = 0;
        double mCurrentTime = 0.0;

        UIAnimator mAnimator;
    };
    QString GenerateTilemapScriptSource(QString map);

} // namespace
