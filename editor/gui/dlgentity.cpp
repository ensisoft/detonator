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
#  include <QAbstractTableModel>
#include "warnpop.h"

#include "base/math.h"
#include "graphics/material_class.h"
#include "graphics/material_instance.h"
#include "editor/app/workspace.h"
#include "editor/gui/dlgentity.h"
#include "editor/gui/dlgscriptvar.h"
#include "editor/gui/utility.h"
#include "editor/app/utility.h"

namespace gui
{
class DlgEntity::ScriptVarModel : public QAbstractTableModel
{
public:
    ScriptVarModel(const app::Workspace* workspace,
            const game::EntityClass& entity, game::EntityPlacement& node)
      : mWorkspace(workspace)
      , mEntity(entity)
      , mNode(node)
    {}
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override
    {
        // the name and the read-only flag are class properties, only
        // the (instance specific) value can be edited here.
        if (index.column() != 2)
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled;

        const auto& var = mEntity.GetScriptVar(index.row());
        if (var.IsReadOnly() || var.IsArray())
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled;

        const auto type = var.GetType();
        if (type == game::ScriptVar::Type::Integer ||
            type == game::ScriptVar::Type::String ||
            type == game::ScriptVar::Type::Float ||
            type == game::ScriptVar::Type::Boolean)
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable;

        return Qt::ItemIsSelectable | Qt::ItemIsEnabled;
    }
    virtual bool setData(const QModelIndex& index, const QVariant& variant, int role) override
    {
        if (role != Qt::EditRole || index.column() != 2)
            return false;

        const auto row = index.row();
        const auto& var = mEntity.GetScriptVar(row);
        if (var.IsReadOnly() || var.IsArray())
            return false;

        game::EntityPlacement::ScriptVarValue value;
        value.id    = var.GetId();
        value.value = GetEffectiveValue(var);

        bool success = false;
        switch (var.GetType())
        {
            case game::ScriptVar::Type::Integer: {
                const auto val = variant.toInt(&success);
                if (!success)
                    return false;
                std::get<std::vector<int>>(value.value)[0] = val;
            } break;
            case game::ScriptVar::Type::Float: {
                const auto val = variant.toFloat(&success);
                if (!success)
                    return false;
                std::get<std::vector<float>>(value.value)[0] = val;
            } break;
            case game::ScriptVar::Type::Boolean:
                std::get<std::vector<bool>>(value.value)[0] = variant.toBool();
                break;
            case game::ScriptVar::Type::String: {
                const auto val = variant.toString();
                if (val.isNull())
                    return false;
                std::get<std::vector<std::string>>(value.value)[0] = app::ToUtf8(val);
            } break;
            default:
                return false;
        }
        SetValue(row, std::move(value));
        return true;
    }
    virtual QVariant data(const QModelIndex& index, int role) const override
    {
        const auto row = index.row();
        const auto col = index.column();
        const auto& var = mEntity.GetScriptVar(row);
        if (role == Qt::DecorationRole && col == 0)
            return GetScriptVarIcon(var.GetType());
        else if (role == Qt::EditRole)
        {
            // the item delegate picks the editor widget based on the type
            // of the edit role data, so provide the raw values.
            if (col != 2 || var.IsArray())
                return {};
            const auto& value = GetEffectiveValue(var);
            switch (var.GetType()) {
                case game::ScriptVar::Type::Integer: return std::get<std::vector<int>>(value)[0];
                case game::ScriptVar::Type::Float:   return static_cast<double>(std::get<std::vector<float>>(value)[0]);
                case game::ScriptVar::Type::Boolean: return static_cast<bool>(std::get<std::vector<bool>>(value)[0]);
                case game::ScriptVar::Type::String:  return app::FromUtf8(std::get<std::vector<std::string>>(value)[0]);
                default: break;
            }
            return {};
        }
        else if (role == Qt::DisplayRole)
        {
            if (col == 0) return app::toString(var.GetName());
            else if (col == 1) return app::toString(var.IsReadOnly());
            else if (col == 2) return GetScriptVarData(var, GetEffectiveValue(var));
            else BUG("Unknown script variable data index.");
        }
        return QVariant();
    }
    virtual QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (role == Qt::DisplayRole && orientation == Qt::Horizontal)
        {
            if (section == 0) return "Name";
            else if (section == 1) return "Read Only";
            else if (section == 2) return "Value";
            else BUG("Unknown script variable data index.");
        }
        return QVariant();
    }
    virtual int rowCount(const QModelIndex&) const override
    { return static_cast<int>(mEntity.GetNumScriptVars()); }
    virtual int columnCount(const QModelIndex&) const override
    { return 3; }

    void SetValue(size_t row, const game::EntityPlacement::ScriptVarValue& value)
    {
        ASSERT(mEntity.FindScriptVarById(value.id));

        mNode.SetScriptVarValue(value);
        emit dataChanged(index(row, 0), index(row, 2));
    }
    void SetValue(size_t row, game::EntityPlacement::ScriptVarValue&& value)
    {
        ASSERT(mEntity.FindScriptVarById(value.id));

        mNode.SetScriptVarValue(std::move(value));
        emit dataChanged(index(row, 0), index(row, 2));
    }
    void DeleteValue(size_t row)
    {
        const auto& var = mEntity.GetScriptVar(row);
        mNode.DeleteScriptVarValueById(var.GetId());
        emit dataChanged(index(row, 0), index(row, 2));
    }
    void Reset()
    {
        beginResetModel();
        endResetModel();
    }

private:
    QVariant GetScriptVarData(const game::ScriptVar& var, const game::ScriptVar::VariantType& value) const
    {
        const bool is_array = var.IsArray();
        // for arrays show the first element followed by ellipsis.
        const auto fmt = [is_array](QString str) -> QVariant {
            return is_array ? QString("%1 ...").arg(str) : str;
        };
        const auto num = [](float val) { return QString::number(val, 'f', 2); };

        switch (game::ScriptVar::GetTypeFromVariant(value))
        {
            case game::ScriptVar::Type::Boolean: {
                const bool val = std::get<std::vector<bool>>(value)[0];
                if (!is_array)
                    return val;
                return fmt(QString("%1").arg(val));
            }
            case game::ScriptVar::Type::String: {
                const auto val = app::FromUtf8(std::get<std::vector<std::string>>(value)[0]);
                if (!is_array)
                    return val;
                return fmt(QString("'%1'").arg(val));
            }
            case game::ScriptVar::Type::Float: {
                const auto val = std::get<std::vector<float>>(value)[0];
                return fmt(num(val));
            }
            case game::ScriptVar::Type::Integer: {
                const auto val = std::get<std::vector<int>>(value)[0];
                if (!is_array)
                    return val;
                return fmt(QString::number(val));
            }
            case game::ScriptVar::Type::Color: {
                const auto& color = std::get<std::vector<game::Color4f>>(value)[0];
                return fmt(app::toString(base::ToHex(color)));
            }
            case game::ScriptVar::Type::Vec2: {
                const auto& vec = std::get<std::vector<glm::vec2>>(value)[0];
                return fmt(QString("[%1,%2]").arg(num(vec.x)).arg(num(vec.y)));
            }
            case game::ScriptVar::Type::Vec3: {
                const auto& vec = std::get<std::vector<glm::vec3>>(value)[0];
                return fmt(QString("[%1,%2,%3]").arg(num(vec.x)).arg(num(vec.y)).arg(num(vec.z)));
            }
            case game::ScriptVar::Type::Vec4: {
                const auto& vec = std::get<std::vector<glm::vec4>>(value)[0];
                return fmt(QString("[%1,%2,%3,%4]").arg(num(vec.x)).arg(num(vec.y)).arg(num(vec.z)).arg(num(vec.w)));
            }
            case game::ScriptVar::Type::EntityReference:
                return fmt("Nil");
            case game::ScriptVar::Type::EntityNodeReference: {
                const auto& id = std::get<std::vector<game::ScriptVar::EntityNodeReference>>(value)[0].id;
                QString name = "Nil";
                if (const auto* node = mEntity.FindNodeById(id))
                    name = app::FromUtf8(node->GetName());
                return fmt(name);
            }
            case game::ScriptVar::Type::MaterialReference: {
                const auto& id = std::get<std::vector<game::ScriptVar::MaterialReference>>(value)[0].id;
                QString name = "Nil";
                if (const auto& material = mWorkspace->FindMaterialClassById(id))
                    name = app::FromUtf8(material->GetName());
                return fmt(name);
            }
        }
        BUG("Unknown ScriptVar type.");
        return QVariant();
    }
    // The value that is currently in effect for the variable, i.e. the
    // instance specific override if there's one, otherwise the class value.
    const game::ScriptVar::VariantType& GetEffectiveValue(const game::ScriptVar& var) const
    {
        if (const auto* val = mNode.FindScriptVarValueById(var.GetId()))
            return val->value;
        return var.GetVariantValue();
    }
private:
    const app::Workspace* mWorkspace = nullptr;
    const game::EntityClass& mEntity;
    game::EntityPlacement& mNode;
};

DlgEntity::DlgEntity(QWidget* parent, const app::Workspace* workspace,
                     const game::EntityClass& klass, game::EntityPlacement& node)
    : QDialog(parent)
    , mWorkspace(workspace)
    , mEntityClass(klass)
    , mNodeClass(node)
{
    mScriptVars.reset(new ScriptVarModel(workspace, klass, node));

    mUI.setupUi(this);
    mUI.tableView->setModel(mScriptVars.get());
    mUI.tableView->setItemDelegate(new ScriptVarItemDelegate(mUI.tableView));

    SetValue(mUI.grpEntity, app::toString("Entity instance - %1", node.GetName()));
    SetValue(mUI.entityLifetime, 0.0f);
    SetValue(mUI.chkKillAtLifetime, Qt::PartiallyChecked);
    SetValue(mUI.chkKillAtBoundary, Qt::PartiallyChecked);
    SetValue(mUI.chkUpdateEntity, Qt::PartiallyChecked);
    SetValue(mUI.chkTickEntity, Qt::PartiallyChecked);
    SetValue(mUI.chkKeyEvents, Qt::PartiallyChecked);
    SetValue(mUI.chkMouseEvents, Qt::PartiallyChecked);
    SetEnabled(mUI.btnResetVar, false);
    SetEnabled(mUI.btnEditVar, false);

    if (const auto* tag = node.GetTag())
    {
        SetValue(mUI.entityTag, *tag);
        // the tag string could be an empty string which means the
        // placeholder text must be removed in order to indicate on the UI
        // correctly that the placeholder text is set, but it's set to an
        // emtpy string. Otherwise, the UI will indicate "Class Default".
        SetPlaceholderText(mUI.entityTag, QString(""));
    }
    else
    {
        SetValue(mUI.entityTag, QString(""));
        SetPlaceholderText(mUI.entityTag, QString("Class Default"));
    }

    std::vector<ResourceListItem> tracks;
    for (size_t i=0; i< klass.GetNumAnimations(); ++i)
    {
        const auto& track = klass.GetAnimation(i);
        ResourceListItem item;
        item.name = app::FromUtf8(track.GetName());
        item.id   = app::FromUtf8(track.GetId());
        tracks.push_back(std::move(item));
    }
    SetList(mUI.idleAnimation, tracks);
    SetValue(mUI.idleAnimation, ListItemId(node.GetIdleAnimationId()));
    if (mNodeClass.HasLifetimeSetting())
        SetValue(mUI.entityLifetime, mNodeClass.GetLifetime());

    GetFlag(game::EntityPlacement::Flags::KillAtLifetime, mUI.chkKillAtLifetime);
    GetFlag(game::EntityPlacement::Flags::KillAtBoundary, mUI.chkKillAtBoundary);
    GetFlag(game::EntityPlacement::Flags::UpdateEntity, mUI.chkUpdateEntity);
    GetFlag(game::EntityPlacement::Flags::TickEntity, mUI.chkTickEntity);
    GetFlag(game::EntityPlacement::Flags::WantsKeyEvents, mUI.chkKeyEvents);
    GetFlag(game::EntityPlacement::Flags::WantsMouseEvents, mUI.chkMouseEvents);

    connect(mUI.tableView->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &DlgEntity::ScriptVariableSelectionChanged);
}

DlgEntity::~DlgEntity() = default;

void DlgEntity::on_btnAccept_clicked()
{
    mNodeClass.SetIdleAnimationId(GetItemId(mUI.idleAnimation));

    const float lifetime = GetValue(mUI.entityLifetime);
    if (lifetime != 0.0)
    {
        mNodeClass.SetLifetime(lifetime);
        mNodeClass.SetFlag(game::EntityPlacement::Flags::LimitLifetime, true);
    }
    else
    {
        mNodeClass.ResetLifetime();
        mNodeClass.SetFlag(game::EntityPlacement::Flags::LimitLifetime, false);
    }

    SetFlag(game::EntityPlacement::Flags::KillAtLifetime, mUI.chkKillAtLifetime);
    SetFlag(game::EntityPlacement::Flags::KillAtBoundary, mUI.chkKillAtBoundary);
    SetFlag(game::EntityPlacement::Flags::UpdateEntity, mUI.chkUpdateEntity);
    SetFlag(game::EntityPlacement::Flags::TickEntity, mUI.chkTickEntity);
    SetFlag(game::EntityPlacement::Flags::WantsKeyEvents, mUI.chkKeyEvents);
    SetFlag(game::EntityPlacement::Flags::WantsMouseEvents, mUI.chkMouseEvents);

    accept();
}
void DlgEntity::on_btnCancel_clicked()
{
    reject();
}

void DlgEntity::on_btnResetIdleAnimation_clicked()
{
    SetValue(mUI.idleAnimation, -1);
}

void DlgEntity::on_btnResetLifetime_clicked()
{
    SetValue(mUI.entityLifetime, 0.0);
}

void DlgEntity::on_btnResetTag_clicked()
{
    mNodeClass.ResetTag();
    SetValue(mUI.entityTag, QString(""));
    SetPlaceholderText(mUI.entityTag, "Class Default");
}

void DlgEntity::on_btnEditVar_clicked()
{
    auto items = mUI.tableView->selectionModel()->selectedRows();
    if (items.isEmpty())
        return;
    const auto index = items[0];
    const auto& var = mEntityClass.GetScriptVar(index.row());
    if (var.IsReadOnly())
        return;
    game::EntityPlacement::ScriptVarValue value;
    value.id    = var.GetId();
    value.value = var.GetVariantValue();
    if (const auto* val = mNodeClass.FindScriptVarValueById(value.id))
        value.value = val->value;

    std::vector<ResourceListItem> entities;
    std::vector<ResourceListItem> nodes;
    for (size_t i = 0; i < mEntityClass.GetNumNodes(); ++i)
    {
        const auto& node = mEntityClass.GetNode(i);
        ResourceListItem item;
        item.name = node.GetName();
        item.id   = node.GetId();
        nodes.push_back(std::move(item));
    }

    DlgScriptVal dlg(nodes, entities, mWorkspace->ListAllMaterials(),
                     this, value.value, var.IsArray());
    if (dlg.exec() == QDialog::Rejected)
        return;

    mScriptVars->SetValue(index.row(), value);

}
void DlgEntity::on_tableView_doubleClicked(const QModelIndex&)
{
    // double click is not one of the edit triggers (see the UI designer),
    // instead it opens the edit dialog.
    on_btnEditVar_clicked();
}
void DlgEntity::on_btnResetVar_clicked()
{
    auto items = mUI.tableView->selectionModel()->selectedRows();
    if (items.isEmpty())
        return;
    const auto index = items[0];
    mScriptVars->DeleteValue(index.row());
}

void DlgEntity::on_entityLifetime_valueChanged(double value)
{
    // QDoubleSpinBox doesn't unfortunately have a feature for detecting
    // "no value has been set", but it has a "special value text" which is
    // display when the value equals the minimum. we're abusing -1.0 here
    // as a special value for indicating "no value has been set". Thus if
    // the spin value is changed the "real" value must be clamped between
    // 0.0f and X to hide the -1.0 special.
    value = math::clamp(0.0, mUI.entityLifetime->maximum(), value);
    SetValue(mUI.entityLifetime, value);
}

void DlgEntity::on_entityTag_textChanged(const QString& text)
{
    mNodeClass.SetTag(GetValue(mUI.entityTag));
    SetPlaceholderText(mUI.entityTag, QString(""));
}

void DlgEntity::ScriptVariableSelectionChanged(const QItemSelection&, const QItemSelection&)
{
    SetEnabled(mUI.btnEditVar, false);
    SetEnabled(mUI.btnResetVar, false);

    auto items = mUI.tableView->selectionModel()->selectedRows();
    if (items.isEmpty())
        return;
    const auto& var = mEntityClass.GetScriptVar(items[0].row());
    if (var.IsReadOnly())
        return;

    SetEnabled(mUI.btnEditVar, true);
    SetEnabled(mUI.btnResetVar, true);
}

void DlgEntity::SetFlag(game::EntityPlacement::Flags flag, QCheckBox* chk)
{
    if (chk->checkState() == Qt::PartiallyChecked)
        mNodeClass.ClearFlagSetting(flag);
    else mNodeClass.SetFlag(flag, GetValue(chk));
}

void DlgEntity::GetFlag(game::EntityPlacement::Flags flag, QCheckBox* chk)
{
    SetValue(chk, Qt::PartiallyChecked);
    if (mNodeClass.HasFlagSetting(flag))
        SetValue(chk, mNodeClass.TestFlag(flag));
}

} // namespace
