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
#  include "ui_dlgproject.h"
#  include <QDialog>
#include "warnpop.h"

#include "editor/app/workspace.h"

namespace gui
{
    class DlgProject :  public QDialog
    {
        Q_OBJECT
    public:
        DlgProject(QWidget* parent, app::Workspace& workspace,
                   app::Workspace::ProjectSettings& settings);

    private slots:
        void on_btnAccept_clicked();
        void on_btnCancel_clicked();
        void on_btnSelectEngine_clicked();
        void on_btnSelectWasmEngine_clicked();
        void on_btnSelectWebPage_clicked();
        void on_btnResetClearColor_clicked();
        void on_btnResetDebugFont_clicked();
        void on_btnSelectMaterial_clicked();
        void on_btnSelectPreviewEntityScript_clicked();
        void on_btnSelectPreviewSceneScript_clicked();
        void on_btnSelectPreviewUIScript_clicked();
        void on_btnSelectPreviewMapScript_clicked();
    private:
        Ui::DlgProject mUI;
    private:
        app::Workspace& mWorkspace;
        app::Workspace::ProjectSettings& mSettings;
    };
} // namespace


