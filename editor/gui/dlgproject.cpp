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

#define LOGTAG "gui"

#include "config.h"

#include "warnpush.h"
#  include <QStringList>
#  include <QFileInfo>
#  include <QFileDialog>
#  include <QDir>
#include "warnpop.h"

#include "editor/app/eventlog.h"
#include "editor/gui/dlgproject.h"
#include "editor/gui/dlgmaterial.h"
#include "editor/gui/utility.h"
#include "editor/gui/translation.h"
#include "graphics/device.h"

namespace gui
{

DlgProject::DlgProject(QWidget* parent, app::Workspace& workspace, app::Workspace::ProjectSettings& settings)
    : QDialog(parent)
    , mWorkspace(workspace)
    , mSettings(settings)
{
    const QString& library = mSettings.GetApplicationLibrary();
    mUI.setupUi(this);
    PopulateFromEnum<gfx::Device::MinFilter>(mUI.cmbMinFilter);
    PopulateFromEnum<gfx::Device::MagFilter>(mUI.cmbMagFilter);
    PopulateFromEnum<app::Workspace::ProjectSettings::WindowMode>(mUI.cmbWindowMode);
    PopulateFromEnum<app::Workspace::ProjectSettings::CanvasPresentationMode>(mUI.cmbCanvasPresentationMode);
    PopulateFromEnum<app::Workspace::ProjectSettings::CanvasFullScreenStrategy>(mUI.cmbCanvasFSStrategy);
    PopulateFromEnum<app::Workspace::ProjectSettings::PowerPreference>(mUI.cmbPowerPref);
    PopulateFromEnum<app::Workspace::ProjectSettings::MousePointerUnits>(mUI.mouseUnits);
    PopulateFromEnum<app::Workspace::ProjectSettings::DefaultAudioIOStrategy>(mUI.cmbDesktopAudioIO);
    PopulateFromEnum<app::Workspace::ProjectSettings::DefaultAudioIOStrategy>(mUI.cmbWasmAudioIO);
    PopulateFromEnum<audio::SampleType>(mUI.audioFormat);
    PopulateFromEnum<audio::Channels>(mUI.audioChannels);
    PopulateFontNames(mUI.cmbLoadingFont);
    PopulateFontNames(mUI.cmbDebugFont);
    SetList(mUI.mouseDrawable, workspace.ListCursors());
    SetList(mUI.mouseMaterial, workspace.ListAllMaterials());
    SetUIValue(mUI.cmbLoadingFont, mSettings.loading_font);
    SetUIValue(mUI.edtAppIdentifier, mSettings.game_identifier);
    SetUIValue(mUI.cmbMSAA, mSettings.multisample_sample_count);
    SetUIValue(mUI.cmbMinFilter, mSettings.default_min_filter);
    SetUIValue(mUI.cmbMagFilter, mSettings.default_mag_filter);
    SetUIValue(mUI.cmbWindowMode, mSettings.window_mode);
    SetUIValue(mUI.wndWidth, mSettings.window_width);
    SetUIValue(mUI.wndHeight, mSettings.window_height);
    SetUIValue(mUI.cmbDesktopAudioIO, mSettings.desktop_audio_io_strategy);
    SetUIValue(mUI.chkWndCanResize, mSettings.window_can_resize);
    SetUIValue(mUI.chkWndHasBorder, mSettings.window_has_border);
    SetUIValue(mUI.chkSrgb, mSettings.config_srgb);
    SetUIValue(mUI.chkVsync, mSettings.window_vsync);
    SetUIValue(mUI.chkCursor, mSettings.window_cursor);
    SetUIValue(mUI.chkGrabMouse, mSettings.grab_mouse);
    SetUIValue(mUI.chkSaveGeom, mSettings.save_window_geometry);
    SetUIValue(mUI.edtAppName, mSettings.game_name);
    SetUIValue(mUI.edtGameScript, mSettings.game_script);
    SetUIValue(mUI.edtAppVersion, mSettings.game_version);
    SetUIValue(mUI.edtAppLibrary, library);
    SetUIValue(mUI.ticksPerSecond, mSettings.ticks_per_second);
    SetUIValue(mUI.updatesPerSecond, mSettings.updates_per_second);
    SetUIValue(mUI.edtWorkingFolder, mSettings.working_folder);
    SetUIValue(mUI.edtArguments, mSettings.command_line_arguments);
    SetUIValue(mUI.edtGameHome, mSettings.game_home);
    SetUIValue(mUI.chkGameProcess, mSettings.use_gamehost_process);
    SetUIValue(mUI.grpPhysics, mSettings.enable_physics);
    SetUIValue(mUI.numVeloIterations, mSettings.num_velocity_iterations);
    SetUIValue(mUI.numPosIterations, mSettings.num_position_iterations);
    SetUIValue(mUI.gravity, mSettings.physics_gravity);
    SetUIValue(mUI.physicsScale, mSettings.physics_scale);
    SetUIValue(mUI.viewportWidth, mSettings.viewport_width);
    SetUIValue(mUI.viewportHeight, mSettings.viewport_height);
    SetUIValue(mUI.clearColor, mSettings.clear_color);
    SetUIValue(mUI.mouseDrawable, ListItemId(mSettings.mouse_pointer_drawable));
    SetUIValue(mUI.mouseMaterial, ListItemId(mSettings.mouse_pointer_material));
    SetUIValue(mUI.mouse, mSettings.mouse_pointer_visible);
    SetUIValue(mUI.hotspot, mSettings.mouse_pointer_hotspot);
    SetUIValue(mUI.mouseUnits, mSettings.mouse_pointer_units);
    SetUIValue(mUI.cursorSize, mSettings.mouse_pointer_size);
    SetUIValue(mUI.audioFormat, mSettings.audio_sample_type);
    SetUIValue(mUI.audioChannels, mSettings.audio_channels);
    SetUIValue(mUI.audioSampleRate, mSettings.audio_sample_rate);
    SetUIValue(mUI.audioBufferSize, mSettings.audio_buffer_size);
    SetUIValue(mUI.audioCaching, mSettings.enable_audio_pcm_caching);
    SetUIValue(mUI.wasmEngine, mSettings.game_engine_library_wasm);
    SetUIValue(mUI.editWebPage, mSettings.game_web_page_html);
    SetUIValue(mUI.cmbCanvasPresentationMode, mSettings.canvas_mode);
    SetUIValue(mUI.cmbCanvasFSStrategy, mSettings.canvas_fs_strategy);
    SetUIValue(mUI.cmbPowerPref, mSettings.webgl_power_preference);
    SetUIValue(mUI.canvasWidth, mSettings.canvas_width);
    SetUIValue(mUI.canvasHeight, mSettings.canvas_height);
    SetUIValue(mUI.cmbWasmAudioIO, mSettings.wasm_audio_io_strategy);
    SetUIValue(mUI.chkAntialias, mSettings.webgl_antialias);
    SetUIValue(mUI.chkLogDebug, mSettings.log_debug);
    SetUIValue(mUI.chkLogInfo, mSettings.log_info);
    SetUIValue(mUI.chkLogWarnings, mSettings.log_warn);
    SetUIValue(mUI.chkLogErrors, mSettings.log_error);
    SetUIValue(mUI.chkDevUI, mSettings.html5_developer_ui);
    SetUIValue(mUI.chkPointerLock, mSettings.html5_pointer_lock);
    SetUIValue(mUI.cmbDebugFont, mSettings.debug_font);
    SetUIValue(mUI.chkDebugShowFps, mSettings.debug_show_fps);
    SetUIValue(mUI.chkDebugShowMsg, mSettings.debug_show_msg);
    SetUIValue(mUI.chkDebugDraw, mSettings.debug_draw);
    SetUIValue(mUI.chkDebugPrintFps, mSettings.debug_print_fps);
    SetUIValue(mUI.edtPreviewEntityScript, mSettings.preview_entity_script);
    SetUIValue(mUI.edtPreviewSceneScript, mSettings.preview_scene_script);
    SetUIValue(mUI.edtPreviewUIScript, mSettings.preview_ui_script);
    SetUIValue(mUI.edtPreviewMapScript, mSettings.preview_map_script);
}

void DlgProject::on_btnAccept_clicked()
{
    GetUIValue(mUI.cmbLoadingFont, &mSettings.loading_font);
    GetUIValue(mUI.cmbMSAA, &mSettings.multisample_sample_count);
    GetUIValue(mUI.cmbMinFilter, &mSettings.default_min_filter);
    GetUIValue(mUI.cmbMagFilter, &mSettings.default_mag_filter);
    GetUIValue(mUI.wndWidth, &mSettings.window_width);
    GetUIValue(mUI.wndHeight, &mSettings.window_height);
    GetUIValue(mUI.cmbDesktopAudioIO, &mSettings.desktop_audio_io_strategy);
    GetUIValue(mUI.cmbWindowMode, &mSettings.window_mode);
    GetUIValue(mUI.chkWndCanResize, &mSettings.window_can_resize);
    GetUIValue(mUI.chkWndHasBorder, &mSettings.window_has_border);
    GetUIValue(mUI.chkVsync, &mSettings.window_vsync);
    GetUIValue(mUI.chkSrgb, &mSettings.config_srgb);
    GetUIValue(mUI.chkCursor, &mSettings.window_cursor);
    GetUIValue(mUI.chkGrabMouse, &mSettings.grab_mouse);
    GetUIValue(mUI.chkSaveGeom, &mSettings.save_window_geometry);
    GetUIValue(mUI.edtAppName, &mSettings.game_name);
    GetUIValue(mUI.edtAppVersion, &mSettings.game_version);
    GetUIValue(mUI.edtGameScript, &mSettings.game_script);
    GetUIValue(mUI.ticksPerSecond, &mSettings.ticks_per_second);
    GetUIValue(mUI.updatesPerSecond, &mSettings.updates_per_second);
    GetUIValue(mUI.edtWorkingFolder, &mSettings.working_folder);
    GetUIValue(mUI.edtArguments, &mSettings.command_line_arguments);
    GetUIValue(mUI.edtGameHome, &mSettings.game_home);
    GetUIValue(mUI.chkGameProcess, &mSettings.use_gamehost_process);
    GetUIValue(mUI.grpPhysics, &mSettings.enable_physics);
    GetUIValue(mUI.numVeloIterations, &mSettings.num_velocity_iterations);
    GetUIValue(mUI.numPosIterations, &mSettings.num_position_iterations);
    GetUIValue(mUI.gravity, &mSettings.physics_gravity);
    GetUIValue(mUI.physicsScale, &mSettings.physics_scale);
    GetUIValue(mUI.viewportWidth, &mSettings.viewport_width);
    GetUIValue(mUI.viewportHeight, &mSettings.viewport_height);
    GetUIValue(mUI.clearColor, &mSettings.clear_color);
    GetUIValue(mUI.mouse, &mSettings.mouse_pointer_visible);
    GetUIValue(mUI.hotspot, &mSettings.mouse_pointer_hotspot);
    GetUIValue(mUI.mouseUnits, &mSettings.mouse_pointer_units);
    GetUIValue(mUI.cursorSize, &mSettings.mouse_pointer_size);
    GetUIValue(mUI.audioFormat, &mSettings.audio_sample_type);
    GetUIValue(mUI.audioChannels, &mSettings.audio_channels);
    GetUIValue(mUI.audioSampleRate, &mSettings.audio_sample_rate);
    GetUIValue(mUI.audioBufferSize, &mSettings.audio_buffer_size);
    GetUIValue(mUI.audioCaching, &mSettings.enable_audio_pcm_caching);
    GetUIValue(mUI.wasmEngine, &mSettings.game_engine_library_wasm);
    GetUIValue(mUI.editWebPage, &mSettings.game_web_page_html);
    GetUIValue(mUI.cmbCanvasPresentationMode, &mSettings.canvas_mode);
    GetUIValue(mUI.cmbCanvasFSStrategy, &mSettings.canvas_fs_strategy);
    GetUIValue(mUI.cmbPowerPref, &mSettings.webgl_power_preference);
    GetUIValue(mUI.canvasWidth, &mSettings.canvas_width);
    GetUIValue(mUI.canvasHeight, &mSettings.canvas_height);
    GetUIValue(mUI.cmbWasmAudioIO, &mSettings.wasm_audio_io_strategy);
    GetUIValue(mUI.chkAntialias, &mSettings.webgl_antialias);
    GetUIValue(mUI.chkLogDebug, &mSettings.log_debug);
    GetUIValue(mUI.chkLogInfo, &mSettings.log_info);
    GetUIValue(mUI.chkLogWarnings, &mSettings.log_warn);
    GetUIValue(mUI.chkLogErrors, &mSettings.log_error);
    GetUIValue(mUI.chkDevUI, &mSettings.html5_developer_ui);
    GetUIValue(mUI.chkPointerLock, &mSettings.html5_pointer_lock);
    GetUIValue(mUI.cmbDebugFont, &mSettings.debug_font);
    GetUIValue(mUI.chkDebugShowFps, &mSettings.debug_show_fps);
    GetUIValue(mUI.chkDebugShowMsg, &mSettings.debug_show_msg);
    GetUIValue(mUI.chkDebugDraw, &mSettings.debug_draw);
    GetUIValue(mUI.chkDebugPrintFps, &mSettings.debug_print_fps);
    mSettings.mouse_pointer_material = GetItemId(mUI.mouseMaterial);
    mSettings.mouse_pointer_drawable = GetItemId(mUI.mouseDrawable);
    GetUIValue(mUI.edtPreviewEntityScript, &mSettings.preview_entity_script);
    GetUIValue(mUI.edtPreviewSceneScript, &mSettings.preview_scene_script);
    GetUIValue(mUI.edtPreviewUIScript, &mSettings.preview_ui_script);
    GetUIValue(mUI.edtPreviewMapScript, &mSettings.preview_map_script);

    QString library;
    GetUIValue(mUI.edtAppLibrary, &library);
    mSettings.SetApplicationLibrary(library);
    accept();
}
void DlgProject::on_btnCancel_clicked()
{
    reject();
}
void DlgProject::on_btnSelectEngine_clicked()
{
#if defined(POSIX_OS)
    const auto& list = QFileDialog::getOpenFileNames(this,
        tr("Select Engine Library"), "", tr("Library files (*.so)"));
#elif defined(WINDOWS_OS)
    const auto& list = QFileDialog::getOpenFileNames(this,
        tr("Select Engine Library"), "", tr("Library files (*.dll)"));
#endif
    if (list.isEmpty())
        return;
    const auto& file = mWorkspace.MapFileToWorkspace(list[0]);
    SetValue(mUI.edtAppLibrary, file);
}

void DlgProject::on_btnSelectWasmEngine_clicked()
{
    const auto& selection = QFileDialog::getOpenFileName(this,
        tr("Select Engine Library"), "", tr("Wasm files (*.wasm)"));
    if (selection.isEmpty())
        return;
    const auto& file = mWorkspace.MapFileToWorkspace(selection);
    SetValue(mUI.wasmEngine, file);
}

void DlgProject::on_btnSelectWebPage_clicked()
{
    const auto& selection = QFileDialog::getOpenFileName(this,
    tr("Select HTML5 Web Page"), "", tr("HTML files (*.html)"));
    if (selection.isEmpty())
        return;
    const auto& file = mWorkspace.MapFileToWorkspace(selection);
    SetValue(mUI.editWebPage, file);
}

void DlgProject::on_btnResetClearColor_clicked()
{
    SetUIValue(mUI.clearColor, QColor(50, 77, 100, 255));
}

void DlgProject::on_btnResetDebugFont_clicked()
{
    SetValue(mUI.cmbDebugFont, "");
}

void DlgProject::on_btnSelectMaterial_clicked()
{
    DlgMaterial dlg(this, &mWorkspace, false);
    dlg.SetSelectedMaterialId(GetItemId(mUI.mouseMaterial));
    if (dlg.exec() == QDialog::Rejected)
        return;

    SetValue(mUI.mouseMaterial, ListItemId(dlg.GetSelectedMaterialId()));
}

void DlgProject::on_btnSelectPreviewEntityScript_clicked()
{
    const auto& file = QFileDialog::getOpenFileName(this,
        tr("Select Script"), "",
        tr("Lua scripts (*.lua)"));
    if (file.isEmpty())
        return;
    SetValue(mUI.edtPreviewEntityScript, mWorkspace.MapFileToWorkspace(file));
}
void DlgProject::on_btnSelectPreviewSceneScript_clicked()
{
    const auto& file = QFileDialog::getOpenFileName(this,
        tr("Select Script"), "",
        tr("Lua scripts (*.lua)"));
    if (file.isEmpty())
        return;
    SetValue(mUI.edtPreviewSceneScript, mWorkspace.MapFileToWorkspace(file));
}

void DlgProject::on_btnSelectPreviewUIScript_clicked()
{
    const auto& file = QFileDialog::getOpenFileName(this,
        tr("Select Script"), "",
        tr("Lua scripts (*.lua)"));
    if (file.isEmpty())
        return;
    SetValue(mUI.edtPreviewUIScript, mWorkspace.MapFileToWorkspace(file));
}
void DlgProject::on_btnSelectPreviewMapScript_clicked()
{
    const auto& file = QFileDialog::getOpenFileName(this,
        tr("Select Script"), "",
        tr("Lua scripts (*.lua)"));
    if (file.isEmpty())
        return;
    SetValue(mUI.edtPreviewMapScript, mWorkspace.MapFileToWorkspace(file));
}

} // namespace

