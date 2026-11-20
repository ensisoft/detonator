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
#  include "ui_dlgentity.h"
#  include <QDialog>
#include "warnpop.h"

#include <memory>

#include "game/entity.h"
#include "game/scene.h"

namespace app{
    class Workspace;
}

namespace gui
{
    class DlgEntity : public QDialog
    {
        Q_OBJECT
    public:
        DlgEntity(QWidget* parent,  const app::Workspace* workspace,
                  const game::EntityClass& klass, game::EntityPlacement& node);
       ~DlgEntity();

    private slots:
        void on_btnAccept_clicked();
        void on_btnCancel_clicked();
        void on_btnResetIdleAnimation_clicked();
        void on_btnResetLifetime_clicked();
        void on_btnResetTag_clicked();
        void on_btnEditVar_clicked();
        void on_btnResetVar_clicked();
        void on_tableView_doubleClicked(const QModelIndex&);
        void on_entityLifetime_valueChanged(double value);
        void on_entityTag_textChanged(const QString& text);
        void ScriptVariableSelectionChanged(const QItemSelection&,  const QItemSelection&);
    private:
        void SetFlag(game::EntityPlacement::Flags flag, QCheckBox* chk);
        void GetFlag(game::EntityPlacement::Flags flag, QCheckBox* chk);
    private:
        Ui::DlgEntity mUI;
    private:
        const app::Workspace* mWorkspace = nullptr;
        class ScriptVarModel;
        const game::EntityClass& mEntityClass;
        game::EntityPlacement& mNodeClass;
        std::unique_ptr<ScriptVarModel> mScriptVars;
    };
} // namespace
