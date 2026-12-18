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

#define LOGTAG "scene"

#include "config.h"

#include "warnpush.h"
#  include <QPoint>
#  include <QMouseEvent>
#  include <QMessageBox>
#  include <QFile>
#  include <QTextStream>
#  include <QAbstractTableModel>
#  include <base64/base64.h>
#  include <glm/glm.hpp>
#  include <glm/gtx/matrix_decompose.hpp>
#include "warnpop.h"

#include <algorithm>
#include <unordered_set>
#include <cmath>

#include "base/assert.h"
#include "base/format.h"
#include "base/math.h"
#include "data/json.h"
#include "base/transform.h"
#include "game/treeop.h"
#include "game/entity_class.h"
#include "graphics/painter.h"
#include "graphics/material.h"
#include "graphics/material_class.h"
#include "graphics/material_instance.h"
#include "graphics/transform.h"
#include "graphics/drawing.h"
#include "graphics/types.h"
#include "graphics/utility.h"
#include "editor/app/eventlog.h"
#include "editor/app/utility.h"
#include "editor/app/workspace.h"
#include "editor/gui/settings.h"
#include "editor/gui/treewidget.h"
#include "editor/gui/treemodel.h"
#include "editor/gui/nerd.h"
#include "editor/gui/tool.h"
#include "editor/gui/gfxmenu.h"
#include "editor/gui/scenewidget.h"
#include "editor/gui/scriptwidget.h"
#include "editor/gui/tilemapwidget.h"
#include "editor/gui/utility.h"
#include "editor/gui/drawing.h"
#include "editor/gui/dlgscriptvar.h"
#include "editor/gui/dlgscriptvarname.h"
#include "editor/gui/dlgentity.h"
#include "editor/gui/clipboard.h"
#include "editor/gui/playwindow.h"
#include "editor/gui/translation.h"

namespace gui
{

class DlgFindEntity::TableModel : public QAbstractTableModel
{
public:
    explicit TableModel(const game::SceneClass& klass)
      : mScene(klass)
    {}
    QVariant data(const QModelIndex& index, int role) const override
    {
        const auto& placement = mScene.GetPlacement(index.row());
        const auto& entity = placement.GetEntityClass();
        if (role == Qt::DisplayRole)
        {
            if (index.column() == 0) return app::toString(placement.GetName());
            else if (index.column() == 1) {
                if (entity)
                    return app::toString(entity->GetName());
                else return "*Deleted Class*";
            }
        }
        return QVariant();
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (role == Qt::DisplayRole && orientation == Qt::Horizontal)
        {
            if (section == 0) return "Name";
            else if (section == 1) return "Class";
        }
        return QVariant();
    }
    int rowCount(const QModelIndex&) const override
    {
        return static_cast<int>(mScene.GetNumNodes());
    }
    int columnCount(const QModelIndex&) const override
    {
        return 2;
    }
private:
    const game::SceneClass& mScene;
};

class DlgFindEntity::TableProxy : public QSortFilterProxyModel
{
public:
    explicit TableProxy(const game::SceneClass& klass)
      : mScene(klass)
    {}

    void SetFilterString(const QString& string)
    { mFilterString = string; }
protected:
    virtual bool filterAcceptsRow(int row, const QModelIndex&) const override
    {
        if (mFilterString.isEmpty())
            return true;

        const auto& node = mScene.GetPlacement(row);
        const auto& name = app::FromUtf8(node.GetName());
        if (name.contains(mFilterString, Qt::CaseInsensitive))
            return true;
        const auto& entity_klass = node.GetEntityClass();
        if (!entity_klass)
            return false;
        const auto& klass_name = app::FromUtf8(entity_klass->GetName());
        return klass_name.contains(mFilterString, Qt::CaseInsensitive);
    }
private:
    QString mFilterString;
    const game::SceneClass& mScene;
};


DlgFindEntity::DlgFindEntity(QWidget* parent, const game::SceneClass& klass)
  : QDialog(parent)
  , mScene(klass)
{
    mModel.reset(new TableModel(mScene));
    mProxy.reset(new TableProxy(mScene));
    mProxy->setSourceModel(mModel.get());

    mUI.setupUi(this);
    mUI.filter->installEventFilter(this);
    mUI.tableView->setModel(mProxy.get());
    mProxy->invalidate();
}

DlgFindEntity::~DlgFindEntity() = default;

void DlgFindEntity::on_btnAccept_clicked()
{
    const auto current = GetSelectedIndex(mUI.tableView);
    if (current.isValid())
        mNode = &mScene.GetPlacement(current.row());

    accept();
}
void DlgFindEntity::on_btnCancel_clicked()
{
    reject();
}

void DlgFindEntity::on_filter_textChanged(const QString&)
{
    mProxy->SetFilterString(GetValue(mUI.filter));
    mProxy->invalidate();
    SelectRow(mUI.tableView, 0);
}

bool DlgFindEntity::eventFilter(QObject* destination, QEvent* event)
{
    if (destination != mUI.filter)
        return false;
    else if (event->type() != QEvent::KeyPress)
        return false;
    else if (mScene.GetNumNodes() == 0)
        return false;

    const auto* key = static_cast<QKeyEvent*>(event);
    const bool ctrl = key->modifiers() & Qt::ControlModifier;
    const bool shift = key->modifiers() & Qt::ShiftModifier;

    int current = GetSelectedRow(mUI.tableView);

    const auto max = GetCount(mUI.tableView);
    if (ctrl && key->key() == Qt::Key_N)
        current = math::wrap(0, max-1, current+1);
    else if (ctrl && key->key() == Qt::Key_P)
        current = math::wrap(0, max-1, current-1);
    else if (key->key() == Qt::Key_Up)
        current = math::wrap(0, max-1, current-1);
    else if (key->key() == Qt::Key_Down)
        current = math::wrap(0, max-1, current+1);
    else return false;

    SelectRow(mUI.tableView, current);
    return true;
}

// todo: refactor this and the similar model from EntityWidget into
// some reusable class
class SceneWidget::ScriptVarModel : public QAbstractTableModel
{
public:
    explicit ScriptVarModel(SceneWidget::State& state) : mState(state)
    {}
    Qt::ItemFlags flags(const QModelIndex& index) const override
    {
        if (index.column() == 0)
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable;

        const auto& var = mState.scene->GetScriptVar(index.row());
        if (var.IsArray())
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled;

        const auto type = var.GetType();
        if (type == game::ScriptVar::Type::Integer ||
            type == game::ScriptVar::Type::String ||
            type == game::ScriptVar::Type::Float ||
            type == game::ScriptVar::Type::Boolean)
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable;

        return Qt::ItemIsSelectable | Qt::ItemIsEnabled;
    }
    bool setData(const QModelIndex& index, const QVariant& variant, int role) override
    {
        if (role != Qt::EditRole)
            return false;

        const auto row = index.row();
        const auto col = index.column();

        auto& var = mState.scene->GetScriptVar(row);

        bool success = false;
        if (col == 0)
        {
            const auto& name = variant.toString();
            if (name.isEmpty())
                return false;
            var.SetName(app::ToUtf8(name));
        }
        else if (col == 1)
        {
            if (var.IsArray())
                return false;
            const auto type = var.GetType();
            if (type == game::ScriptVar::Type::Integer)
            {
                const auto val = variant.toInt(&success);
                if (!success)
                    return false;
                var.GetArray<int>()[0] = val;
            }
            else if (type == game::ScriptVar::Type::Float)
            {
                const auto val = variant.toFloat(&success);
                if (!success)
                    return false;
                var.GetArray<float>()[0] = val;
            }
            else if (type == game::ScriptVar::Type::Boolean)
            {
                var.GetArray<bool>()[0] = variant.toBool();
            }
            else if (type == game::ScriptVar::Type::String)
            {
                const auto val = variant.toString();
                if (val.isNull())
                    return false;
                var.GetArray<std::string>()[0] = app::ToUtf8(val);
            }
            else return false;
        }
        emit dataChanged(this->index(row, col), this->index(row, col));
        return true;
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        const auto& var = mState.scene->GetScriptVar(index.row());
        if (role == Qt::DecorationRole && index.column() == 0)
            return GetScriptVarIcon(var.GetType());
        else if (role == Qt::EditRole)
        {
            // the item delegate picks the editor widget based on the type
            // of the edit role data, so provide the raw values.
            if (index.column() == 0)
                return app::FromUtf8(var.GetName());
            if (var.IsArray())
                return {};
            switch (var.GetType()) {
                case game::ScriptVar::Type::Integer: return var.GetValue<int>();
                case game::ScriptVar::Type::Float:   return static_cast<double>(var.GetValue<float>());
                case game::ScriptVar::Type::Boolean: return var.GetValue<bool>();
                case game::ScriptVar::Type::String:  return app::FromUtf8(var.GetValue<std::string>());
                default: break;
            }
            return {};
        }
        else if (role == Qt::DisplayRole)
        {
            switch (index.column()) {
                //case 0: return app::toString(var.GetType());
                case 0: return app::FromUtf8(var.GetName());
                case 1: return GetScriptVarData(var);
                default: BUG("Unknown script variable data index.");
            }
        }
        return {};
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (role == Qt::DisplayRole && orientation == Qt::Horizontal)
        {
            switch (section) {
                //case 0: return "Type";
                case 0: return "Name";
                case 1: return "Value";
                default: BUG("Unknown script variable data index.");
            }
        }
        return {};
    }
    int rowCount(const QModelIndex&) const override
    {
        return static_cast<int>(mState.scene->GetNumScriptVars());
    }
    int columnCount(const QModelIndex&) const override
    {
        return 2;
        //return 3;
    }
    void AddVariable(game::ScriptVar&& var)
    {
        const auto count = static_cast<int>(mState.scene->GetNumScriptVars());
        beginInsertRows(QModelIndex(), count, count);
        mState.scene->AddScriptVar(std::move(var));
        endInsertRows();
    }
    void EditVariable(size_t row, game::ScriptVar&& var)
    {
        mState.scene->SetScriptVar(row, std::move(var));
        emit dataChanged(index(row, 0), index(row, 3));
    }
    void DeleteVariable(size_t row)
    {
        beginRemoveRows(QModelIndex(), row, row);
        mState.scene->DeleteScriptVar(row);
        endRemoveRows();
    }
    void Reset()
    {
        beginResetModel();
        endResetModel();
    }

private:
    QVariant GetScriptVarData(const game::ScriptVar& var) const
    {
        using app::toString;

        switch (var.GetType())
        {
            case game::ScriptVar::Type::Boolean:
                if (!var.IsArray())
                    return var.GetValue<bool>();
                return QString("%1 ...").arg(var.GetArray<bool>()[0]);
            case game::ScriptVar::Type::String:
                if (!var.IsArray())
                    return app::FromUtf8(var.GetValue<std::string>());
                return QString("'%1' ...").arg(app::FromUtf8(var.GetArray<std::string>()[0]));
            case game::ScriptVar::Type::Float:
                if (!var.IsArray())
                    return QString::number(var.GetValue<float>(), 'f', 2);
                return QString("%1 ...").arg(QString::number(var.GetArray<float>()[0], 'f', 2));
            case game::ScriptVar::Type::Integer:
                if (!var.IsArray())
                    return var.GetValue<int>();
                return QString("%1 ...").arg(var.GetArray<int>()[0]);
            case game::ScriptVar::Type::Color:
            {
                if (!var.IsArray())
                {
                    const auto& color = var.GetValue<game::Color4f>();
                    return app::toString(base::ToHex(color));
                }
                const auto& color = var.GetArray<game::Color4f>()[0];
                return app::toString("%1 ...", base::ToHex(color));
            }

            case game::ScriptVar::Type::Vec2: {
                if (!var.IsArray()) {
                    const auto& val = var.GetValue<glm::vec2>();
                    return QString("[%1,%2]")
                            .arg(QString::number(val.x, 'f', 2))
                            .arg(QString::number(val.y, 'f', 2));
                } else {
                    const auto& val = var.GetArray<glm::vec2>()[0];
                    return QString("[%1,%2] ...")
                            .arg(QString::number(val.x, 'f', 2))
                            .arg(QString::number(val.y, 'f', 2));
                }
            }
            case game::ScriptVar::Type::Vec3: {
                if (!var.IsArray()) {
                    const auto& val = var.GetValue<glm::vec3>();
                    return QString("[%1,%2,%3]")
                            .arg(QString::number(val.x, 'f', 2))
                            .arg(QString::number(val.y, 'f', 2))
                            .arg(QString::number(val.z, 'f', 2));
                } else {
                    const auto& val = var.GetArray<glm::vec3>()[0];
                    return QString("[%1,%2,%3] ...")
                            .arg(QString::number(val.x, 'f', 2))
                            .arg(QString::number(val.y, 'f', 2))
                            .arg(QString::number(val.z, 'f', 2));
                }
            }
            case game::ScriptVar::Type::Vec4: {
                if (!var.IsArray()) {
                    const auto& val = var.GetValue<glm::vec4>();
                    return QString("[%1,%2,%3,%4]")
                            .arg(QString::number(val.x, 'f', 2))
                            .arg(QString::number(val.y, 'f', 2))
                            .arg(QString::number(val.z, 'f', 2))
                            .arg(QString::number(val.w, 'f', 2));
                } else {
                    const auto& val = var.GetArray<glm::vec4>()[0];
                    return QString("[%1,%2,%3,%4] ...")
                            .arg(QString::number(val.x, 'f', 2))
                            .arg(QString::number(val.y, 'f', 2))
                            .arg(QString::number(val.z, 'f', 2))
                            .arg(QString::number(val.w, 'f', 2));
                }
            }
            case game::ScriptVar::Type::EntityNodeReference:
                if (!var.IsArray()) {
                    return "Nil";
                } else {
                    return "Nil ...";
                }
                break;
            case game::ScriptVar::Type::EntityReference:
                if (!var.IsArray()) {
                    const auto& val = var.GetValue<game::ScriptVar::EntityReference>();
                    if (const auto* node = mState.scene->FindPlacementById(val.id))
                        return app::FromUtf8(node->GetName());
                    return "Nil";
                } else {
                    const auto& val = var.GetArray<game::ScriptVar::EntityReference>()[0];
                    if (const auto* node = mState.scene->FindPlacementById(val.id))
                        return QString("%1 ...").arg(app::FromUtf8(node->GetName()));
                    return "Nil ...";
                }
                break;
            case game::ScriptVar::Type::MaterialReference:
                if (!var.IsArray()) {
                    const auto& val = var.GetValue<game::ScriptVar::MaterialReference>();
                    if (const auto& material = mState.workspace->FindMaterialClassById(val.id))
                        return toString(material->GetName());
                    return "Nil";
                } else {
                    const auto& val = var.GetArray<game::ScriptVar::MaterialReference>()[0];
                    if (const auto& material = mState.workspace->FindMaterialClassById(val.id))
                        return toString("%1 ...", material->GetName());
                    return "Nil ...";
                }
                break;
        }
        BUG("Unknown ScriptVar type.");
        return QVariant();
    }
private:
    SceneWidget::State& mState;
};

class SceneWidget::PlaceEntityTool : public MouseTool
{
public:
    PlaceEntityTool(SceneWidget::State& state, std::shared_ptr<const game::EntityClass> klass, bool snap, unsigned grid)
      : mState(state)
      , mClass(std::move(klass))
      , mSnapToGrid(snap)
      , mGridSize(grid)
    {
        mEntityIds = mState.workspace->ListUserDefinedEntityIds();
        for (mCurrentEntityIdIndex=0; mCurrentEntityIdIndex<mEntityIds.size(); ++mCurrentEntityIdIndex)
        {
            if (mEntityIds[mCurrentEntityIdIndex] == app::FromUtf8(mClass->GetId()))
                break;
        }
        StartNextPlacement();
    }
    PlaceEntityTool(SceneWidget::State& state, bool snap, unsigned grid)
        : mState(state)
        , mSnapToGrid(snap)
        , mGridSize(grid)
    {
        mEntityIds = mState.workspace->ListUserDefinedEntityIds();
        mClass = mState.workspace->GetEntityClassById(mEntityIds[0]);
        for (unsigned i=0; i<mEntityIds.size(); ++i)
        {
            if (mEntityIds[i] == mState.last_placed_entity)
            {
                mCurrentEntityIdIndex = i;
                mClass = mState.workspace->GetEntityClassById(mEntityIds[i]);
                break;
            }
        }
        StartNextPlacement();
    }
    ~PlaceEntityTool() override
    {
        ASSERT(mCurrentPlacement);
        mState.scene->DeletePlacement(mCurrentPlacement);
    }

    void Render(gfx::Painter& painter, gfx::Painter& scene_painter) const override
    {
        const auto& rect = mClass->GetBoundingRect();
        const auto width = rect.GetWidth();
        const auto height = rect.GetHeight();
        const auto right = rect.GetX() + width;
        const auto bottom = rect.GetY() + height;

        mCurrentPlacement->SetTranslation(mWorldPos);

        const auto& pos = engine::ProjectPoint(scene_painter.GetProjMatrix(),
                                               scene_painter.GetViewMatrix(),
                                               painter.GetProjMatrix(),
                                               painter.GetViewMatrix(),
                                               glm::vec3(mWorldPos.x + right + 10.0f,
                                                         mWorldPos.y + bottom + 10.0f, 0.0f));
        ShowMessage(mClass->GetName(), gfx::FRect(pos.x, pos.y, 200.0f, 20.0f), painter);
    }
    void MouseMove(const MouseEvent& mickey, gfx::Transform&) override
    {
        mWorldPos = mickey.MapToPlane();
    }
    void MousePress(const MouseEvent& mickey, gfx::Transform& view) override
    {
    }
    bool MouseRelease(const MouseEvent& mickey, gfx::Transform& view) override
    {
        const auto button = mickey->button();
        if (button != Qt::LeftButton)
            return false;

        bool snap = mSnapToGrid;

        // allow control modifier to be used to toggle
        // snap to grid for this placement.
        if (mickey->modifiers() & Qt::ControlModifier)
            snap = !snap;

        if (snap)
        {
            mWorldPos.x = std::round(mWorldPos.x / (float)mGridSize) * (float)mGridSize;
            mWorldPos.y = std::round(mWorldPos.y / (float)mGridSize) * (float)mGridSize;
        }
        mCurrentPlacement->SetScale(1.0f, 1.0f);
        mCurrentPlacement->SetName(CreateName());
        mCurrentPlacement->SetTranslation(mWorldPos);

        mState.view->Rebuild();
        mState.view->SelectItemById(mCurrentPlacement->GetId());
        mState.last_placed_entity = app::FromUtf8(mClass->GetId());
        DEBUG("Added new entity '%1'", mCurrentPlacement->GetName());

        // start the next placement
        StartNextPlacement();

        // return false to indicate that another object can be placed.
        // in fact object placement continues until it's cancelled.
        // this makes it quite convenient to place multiple objects
        // in rapid succession.
        return false;
    }
    void StartNextPlacement()
    {
        // Create a new placement for temporarily adding the entity
        // to the scene in order to visualize it while it's being
        // placed. If the placement is completed we leave it there
        // or on cancellation we delete it.
        game::EntityPlacement placement;
        placement.SetEntity(mClass);
        placement.SetTranslation(glm::vec2(mWorldPos.x, mWorldPos.y));
        // leave this empty for the class default to take place.
        // placement.SetIdleAnimationId(mClass->GetIdleTrackId());

        // add and link to the scene.
        mCurrentPlacement = mState.scene->PlaceEntity(placement);
        // link to the root
        mState.scene->LinkChild(nullptr, mCurrentPlacement);
    }

    void SelectNextEntity()
    {
        mCurrentEntityIdIndex = (mCurrentEntityIdIndex + 1) % mEntityIds.size();
        mClass = mState.workspace->GetEntityClassById(mEntityIds[mCurrentEntityIdIndex]);
        mCurrentPlacement->SetEntity(mClass);
    }
    void SelectPrevEntity()
    {
        mCurrentEntityIdIndex = mCurrentEntityIdIndex > 0 ? mCurrentEntityIdIndex - 1 : mEntityIds.size() - 1;
        mClass = mState.workspace->GetEntityClassById(mEntityIds[mCurrentEntityIdIndex]);
        mCurrentPlacement->SetEntity(mClass);
    }
    void SetWorldPos(const glm::vec2& pos)
    {
        mWorldPos = pos;
    }
private:
    std::string CreateName() const
    {
        QString name = mState.workspace->MapResourceIdToName(mEntityIds[mCurrentEntityIdIndex]);
        for (size_t i=0; i<10000; ++i)
        {
            QString suggestion = QString("%1_%2").arg(name).arg(i);
            if (mState.scene->FindPlacementByName(app::ToUtf8(suggestion)) == nullptr)
                return app::ToUtf8(suggestion);
        }
        return "???";
    }
private:
    SceneWidget::State& mState;
    // the current entity position in scene coordinates of the placement
    // based on the mouse position at the time.
    glm::vec2 mWorldPos = {0.0f, 0.0f};
    // entity class for the item we're going to add to scene.
    std::shared_ptr<const game::EntityClass> mClass;
    // true if we want the x,y coords to be aligned on grid size units.
    bool mSnapToGrid = false;
    // the grid size in scene units to align the object onto.
    unsigned mGridSize = 0;
    // the list of of entity ids currently available for cycling through.
    QStringList mEntityIds;
    // the current index into the mEntityIds list.
    unsigned mCurrentEntityIdIndex = 0;

    game::EntityPlacement* mCurrentPlacement = nullptr;
};

SceneWidget::SceneWidget(app::Workspace* workspace) : mUndoStack(3)
{
    DEBUG("Create SceneWidget");

    mState.scene = std::make_shared<game::SceneClass>();

    mRenderTree = std::make_unique<TreeModel>(*mState.scene);
    mScriptVarModel = std::make_unique<ScriptVarModel>(mState);

    mUI.setupUi(this);
    mUI.scriptVarList->setModel(mScriptVarModel.get());
    mUI.scriptVarList->setItemDelegate(new ScriptVarItemDelegate(mUI.scriptVarList));
    QHeaderView* verticalHeader = mUI.scriptVarList->verticalHeader();
    verticalHeader->setSectionResizeMode(QHeaderView::Fixed);
    verticalHeader->setDefaultSectionSize(16);
    mUI.tree->SetModel(mRenderTree.get());
    mUI.tree->Rebuild();
    mUI.actionPlay->setEnabled(true);
    mUI.actionPause->setEnabled(false);
    mUI.actionStop->setEnabled(false);
    mUI.widget->onZoomIn        = std::bind(&SceneWidget::ZoomIn, this);
    mUI.widget->onZoomOut       = std::bind(&SceneWidget::ZoomOut, this);
    mUI.widget->onMouseMove     = std::bind(&SceneWidget::MouseMove, this, std::placeholders::_1);
    mUI.widget->onMousePress    = std::bind(&SceneWidget::MousePress, this, std::placeholders::_1);
    mUI.widget->onMouseRelease  = std::bind(&SceneWidget::MouseRelease, this, std::placeholders::_1);
    mUI.widget->onMouseWheel    = std::bind(&SceneWidget::MouseWheel, this, std::placeholders::_1);
    mUI.widget->onMouseDoubleClick = std::bind(&SceneWidget::MouseDoubleClick, this, std::placeholders::_1);
    mUI.widget->onKeyPress      = std::bind(&SceneWidget::KeyPress, this, std::placeholders::_1);
    mUI.widget->onPaintScene    = std::bind(&SceneWidget::PaintScene, this, std::placeholders::_1,
                                            std::placeholders::_2);
    // the menu for adding entities in the scene.
    mEntities = new QMenu(this);
    mEntities->menuAction()->setIcon(QIcon("level:entity.png"));
    mEntities->menuAction()->setText("Place Entity");

    // enabled when there is something to paste, see OnClipboardChanged
    SetEnabled(mUI.actionNodePaste, false);

    mHamburger = new QMenu(this);
    mHamburger->setIcon(QIcon("icons:hamburger.png"));
    mHamburger->addAction(mUI.actionSnapGrid);
    mHamburger->addAction(mUI.actionShowViewport);
    mHamburger->addAction(mUI.actionShowOrigin);
    mHamburger->addAction(mUI.actionShowGrid);
    mHamburger->addAction(mUI.actionShowMap);
    mHamburger->addAction(mUI.actionShowFog);
    connect(mUI.btnHamburger, &QPushButton::clicked, this, [this]() {
        QPoint point;
        point.setX(0);
        point.setY(mUI.btnHamburger->width());
        mHamburger->popup(mUI.btnHamburger->mapToGlobal(point));
    });

    mState.scene->SetName("My Scene");
    mState.workspace = workspace;
    mState.renderer.SetClassLibrary(workspace);
    mState.renderer.SetEditingMode(true);
    mState.renderer.SetName("SceneWidgetRenderer/" + mState.scene->GetId());
    mState.view = mUI.tree;
    mOriginalHash = mState.scene->GetHash();

    // connect tree widget signals
    connect(mUI.tree, &TreeWidget::currentRowChanged, this, &SceneWidget::TreeCurrentNodeChangedEvent);
    connect(mUI.tree, &TreeWidget::dragEvent,  this, &SceneWidget::TreeDragEvent);
    connect(mUI.tree, &TreeWidget::clickEvent, this, &SceneWidget::TreeClickEvent);

    PopulateFromEnum<game::SceneClass::SpatialIndex>(mUI.cmbSpatialIndex);
    PopulateFromEnum<game::SceneClass::SceneShadingMode>(mUI.cmbShading);
    PopulateFromEnum<game::SceneClass::SceneProjection>(mUI.cmbProjection);
    PopulateFromEnum<game::SceneClass::BasicFogMode>(mUI.cmbFogMode);
    PopulateFromEnum<GridDensity>(mUI.cmbGrid);
    SetValue(mUI.cmbGrid, GridDensity::Grid50x50);
    SetValue(mUI.zoom, 1.0f);
    SetValue(mUI.ID, mState.scene->GetId());
    SetValue(mUI.name, mState.scene->GetName());
    SetVisible(mUI.transform, false);
    SetValue(mUI.fogColor, QColor(0x2f, 0x2f, 0x2f, 0xff));

    RebuildMenus();
    RebuildCombos();

    DisplaySceneProperties();
    DisplayCurrentNodeProperties();
    DisplayCurrentCameraLocation();
    setWindowTitle("My Scene");

    SetValue(mUI.cmbUIOverlay,-1);
}

SceneWidget::SceneWidget(app::Workspace* workspace, const app::Resource& resource)
  : SceneWidget(workspace)
{
    DEBUG("Editing scene '%1'", resource.GetName());
    const game::SceneClass* content = nullptr;
    resource.GetContent(&content);

    *mState.scene = *content;
    mOriginalHash = mState.scene->GetHash();
    mScriptVarModel->Reset();

    GetUserProperty(resource, "zoom", mUI.zoom);
    GetUserProperty(resource, "grid", mUI.cmbGrid);
    GetUserProperty(resource, "snap", mUI.actionSnapGrid);
    GetUserProperty(resource, "show_origin", mUI.actionShowOrigin);
    GetUserProperty(resource, "show_grid", mUI.actionShowGrid);
    GetUserProperty(resource, "show_viewport", mUI.actionShowViewport);
    GetUserProperty(resource, "show_map", mUI.actionShowMap);
    GetUserProperty(resource, "show_fog", mUI.actionShowFog);
    GetUserProperty(resource, "widget", mUI.widget);
    GetUserProperty(resource, "camera_scale_x", mUI.scaleX);
    GetUserProperty(resource, "camera_scale_y", mUI.scaleY);
    GetUserProperty(resource, "camera_rotation", mUI.rotation);
    GetUserProperty(resource, "quadtree_max_items", mUI.spQuadMaxItems);
    GetUserProperty(resource, "quadtree_max_levels", mUI.spQuadMaxLevels);
    GetUserProperty(resource, "densegrid_num_rows", mUI.spDenseGridRows);
    GetUserProperty(resource, "densegrid_num_cols", mUI.spDenseGridCols);
    GetUserProperty(resource, "left_boundary", mUI.spinLeftBoundary);
    GetUserProperty(resource, "right_boundary", mUI.spinRightBoundary);
    GetUserProperty(resource, "top_boundary", mUI.spinTopBoundary);
    GetUserProperty(resource, "bottom_boundary", mUI.spinBottomBoundary);
    GetUserProperty(resource, "camera_offset_x", &mState.camera_offset_x);
    GetUserProperty(resource, "camera_offset_y", &mState.camera_offset_y);
    GetUserProperty(resource, "variables_group", mUI.sceneVariablesGroup);
    GetUserProperty(resource, "base_group", mUI.sceneBaseGroup);
    GetUserProperty(resource, "bounds_group", mUI.sceneBoundsGroup);
    GetUserProperty(resource, "index_group", mUI.sceneIndexGroup);
    GetUserProperty(resource, "renderer_group", mUI.rendererGroup);
    GetUserProperty(resource, "bloom_threshold", &mBloom.threshold);
    GetUserProperty(resource, "bloom_red",       &mBloom.red);
    GetUserProperty(resource, "bloom_green",     &mBloom.green);
    GetUserProperty(resource, "bloom_blue",      &mBloom.blue);
    GetUserProperty(resource, "main_splitter", mUI.mainSplitter);
    GetUserProperty(resource, "right_splitter", mUI.rightSplitter);
    GetUserProperty(resource, "ui_overlay", mUI.cmbUIOverlay);

    UpdateResourceReferences();
    DisplayCurrentNodeProperties();
    DisplaySceneProperties();
    DisplayCurrentCameraLocation();

    mRenderTree = std::make_unique<TreeModel>(*mState.scene);
    mUI.tree->SetModel(mRenderTree.get());
    mUI.tree->Rebuild();
}

SceneWidget::~SceneWidget()
{
    DEBUG("Destroy SceneWidget");
}

QString SceneWidget::GetId() const
{
    return GetValue(mUI.ID);
}

void SceneWidget::InitializeSettings(const UISettings& settings)
{
    SetValue(mUI.actionSnapGrid,     settings.snap_to_grid);
    SetValue(mUI.actionShowViewport, settings.show_viewport);
    SetValue(mUI.actionShowOrigin,   settings.show_origin);
    SetValue(mUI.actionShowGrid,     settings.show_grid);
    SetValue(mUI.cmbGrid,            settings.grid);
    SetValue(mUI.zoom,               settings.zoom);
    SetValue(mUI.actionShowMap,      true);
    SetValue(mUI.actionShowFog,      true);

    // try to make the default splitter partitions sane.
    // looks like this garbage needs to be done *after* the
    // widget has been shown (of course) so using a timer
    // hack for a hack
    QTimer::singleShot(0, this, [this]() {
        QList<int> sizes;
        sizes << mUI.left->sizeHint().width() + 150;
        sizes << mUI.center->sizeHint().width();
        sizes << mUI.rightSplitter->sizeHint().width() + 0;
        mUI.mainSplitter->setSizes(sizes);
    });
}

void SceneWidget::AddActions(QToolBar& bar)
{
    bar.addAction(mUI.actionPlay);
    bar.addAction(mUI.actionPause);
    bar.addAction(mUI.actionStop);
    bar.addSeparator();
    bar.addAction(mUI.actionPreview);
    bar.addSeparator();
    bar.addAction(mUI.actionSave);
    bar.addSeparator();
    bar.addAction(mEntities->menuAction());
    bar.addSeparator();
    bar.addAction(mUI.actionFind);
}
void SceneWidget::AddActions(QMenu& menu)
{
    menu.addAction(mUI.actionPlay);
    menu.addAction(mUI.actionPause);
    menu.addAction(mUI.actionStop);
    menu.addSeparator();
    menu.addAction(mUI.actionPreview);
    menu.addSeparator();
    menu.addAction(mUI.actionSave);
    menu.addSeparator();
    menu.addAction(mEntities->menuAction());
    menu.addAction(mUI.actionFind);
}

bool SceneWidget::SaveState(Settings& settings) const
{
    data::JsonObject json;
    mState.scene->IntoJson(json);
    settings.SetValue("Scene", "content", json);
    settings.SetValue("Scene", "hash", mOriginalHash);
    settings.SetValue("Scene", "camera_offset_x", mState.camera_offset_x);
    settings.SetValue("Scene", "camera_offset_y", mState.camera_offset_y);
    settings.SetValue("Scene", "bloom_threshold", mBloom.threshold);
    settings.SetValue("Scene", "bloom_red",   mBloom.red);
    settings.SetValue("Scene", "bloom_green", mBloom.green);
    settings.SetValue("Scene", "bloom_blue",  mBloom.blue);
    settings.SaveWidget("Scene", mUI.scaleX);
    settings.SaveWidget("Scene", mUI.scaleY);
    settings.SaveWidget("Scene", mUI.rotation);
    settings.SaveWidget("Scene", mUI.actionShowOrigin);
    settings.SaveWidget("Scene", mUI.actionShowGrid);
    settings.SaveWidget("Scene", mUI.actionShowViewport);
    settings.SaveWidget("Scene", mUI.actionSnapGrid);
    settings.SaveWidget("Scene", mUI.cmbGrid);
    settings.SaveWidget("Scene", mUI.actionShowMap);
    settings.SaveWidget("Scene", mUI.actionShowFog);
    settings.SaveWidget("Scene", mUI.zoom);
    settings.SaveWidget("Scene", mUI.widget);
    settings.SaveWidget("Scene", mUI.sceneVariablesGroup);
    settings.SaveWidget("Scene", mUI.sceneBaseGroup);
    settings.SaveWidget("Scene", mUI.sceneBoundsGroup);
    settings.SaveWidget("Scene", mUI.sceneIndexGroup);
    settings.SaveWidget("Scene", mUI.rendererGroup);
    settings.SaveWidget("Scene", mUI.mainSplitter);
    settings.SaveWidget("Scene", mUI.rightSplitter);
    settings.SaveWidget("Scene", mUI.cmbUIOverlay);
    return true;
}
bool SceneWidget::LoadState(const Settings& settings)
{
    data::JsonObject json;
    settings.GetValue("Scene", "content", &json);
    settings.GetValue("Scene", "hash", &mOriginalHash);
    settings.GetValue("Scene", "camera_offset_x", &mState.camera_offset_x);
    settings.GetValue("Scene", "camera_offset_y", &mState.camera_offset_y);
    settings.GetValue("Scene", "bloom_threshold", &mBloom.threshold);
    settings.GetValue("Scene", "bloom_red",   &mBloom.red);
    settings.GetValue("Scene", "bloom_green", &mBloom.green);
    settings.GetValue("Scene", "bloom_blue",  &mBloom.blue);
    settings.LoadWidget("Scene", mUI.scaleX);
    settings.LoadWidget("Scene", mUI.scaleY);
    settings.LoadWidget("Scene", mUI.rotation);
    settings.LoadWidget("Scene", mUI.actionShowOrigin);
    settings.LoadWidget("Scene", mUI.actionShowGrid);
    settings.LoadWidget("Scene", mUI.actionShowViewport);
    settings.LoadWidget("Scene", mUI.actionSnapGrid);
    settings.LoadWidget("Scene", mUI.cmbGrid);
    settings.LoadWidget("Scene", mUI.actionShowMap);
    settings.LoadWidget("Scene", mUI.actionShowFog);
    settings.LoadWidget("Scene", mUI.zoom);
    settings.LoadWidget("Scene", mUI.widget);
    settings.LoadWidget("Scene", mUI.sceneVariablesGroup);
    settings.LoadWidget("Scene", mUI.sceneBaseGroup);
    settings.LoadWidget("Scene", mUI.sceneBoundsGroup);
    settings.LoadWidget("Scene", mUI.sceneIndexGroup);
    settings.LoadWidget("Scene", mUI.rendererGroup);
    settings.LoadWidget("Scene", mUI.mainSplitter);
    settings.LoadWidget("Scene", mUI.rightSplitter);
    settings.LoadWidget("Scene", mUI.cmbUIOverlay);

    if (!mState.scene->FromJson(json))
        WARN("Failed to restore scene state.");

    UpdateResourceReferences();
    DisplaySceneProperties();
    DisplayCurrentNodeProperties();
    DisplayCurrentCameraLocation();

    mScriptVarModel->Reset();
    mRenderTree = std::make_unique<TreeModel>(*mState.scene);
    mUI.tree->SetModel(mRenderTree.get());
    mUI.tree->Rebuild();
    return true;
}

bool SceneWidget::CanTakeAction(Actions action, const Clipboard* clipboard) const
{
    switch (action)
    {
        case Actions::CanPaste:
            if (clipboard->GetType() == "application/json/scene_node")
                return true;
            return false;
        case Actions::CanCopy:
        case Actions::CanCut:
            if (GetCurrentNode())
                return true;
            return false;
        case Actions::CanUndo:
            return mUndoStack.size() > 1;
        case Actions::CanZoomIn:
            return CanZoomIn(mUI.zoom);
        case Actions::CanZoomOut:
            return CanZoomOut(mUI.zoom);
        case Actions::CanReloadShaders:
        case Actions::CanReloadTextures:
        case Actions::CanScreenshot:
            return true;
    }
    return false;
}

void SceneWidget::Cut(Clipboard& clipboard)
{
    if (auto* node = GetCurrentNode())
    {
        data::JsonObject json;
        const auto& tree = mState.scene->GetRenderTree();
        game::RenderTreeIntoJson(tree, [](data::Writer& writer, const auto* node) {
            node->IntoJson(writer);
        }, json, node);

        clipboard.Clear();
        clipboard.SetType("application/json/scene_node");
        clipboard.SetText(json.ToString());
        NOTE("Copied JSON to application clipboard.");

        mState.scene->DeletePlacement(node);
        mUI.tree->Rebuild();
        mUI.tree->ClearSelection();
    }
}
void SceneWidget::Copy(Clipboard& clipboard) const
{
    if (const auto* node = GetCurrentNode())
    {
        data::JsonObject json;
        const auto& tree = mState.scene->GetRenderTree();
        game::RenderTreeIntoJson(tree, [](data::Writer& writer, const auto* node) {
            node->IntoJson(writer);
         }, json, node);

        clipboard.Clear();
        clipboard.SetType("application/json/scene_node");
        clipboard.SetText(json.ToString());
        NOTE("Copied JSON to application clipboard.");
    }
}
void SceneWidget::OnClipboardChanged(const Clipboard& clipboard)
{
    SetEnabled(mUI.actionNodePaste, CanTakeAction(Actions::CanPaste, &clipboard));
}

void SceneWidget::on_actionNodeCut_triggered()
{
    if (GetCurrentNode())
        emit RequestAction("cut");
}
void SceneWidget::on_actionNodeCopy_triggered()
{
    if (GetCurrentNode())
        emit RequestAction("copy");
}
void SceneWidget::on_actionNodePaste_triggered()
{
    emit RequestAction("paste");
}

void SceneWidget::Paste(const Clipboard& clipboard)
{
    if (clipboard.IsEmpty())
    {
        NOTE("Clipboard is empty.");
        return;
    }
    else if (clipboard.GetType() != "application/json/scene_node")
    {
        NOTE("No scene node JSON data found in clipboard.");
        return;
    }

    data::JsonObject json;
    auto [success, _] = json.ParseString(clipboard.GetText());
    if (!success)
    {
        NOTE("Clipboard JSON parse failed.");
        return;
    }

    // use a temporary vector in case there's a problem
    std::vector<std::unique_ptr<game::EntityPlacement>> nodes;
    bool error = false;
    game::SceneClass::RenderTree tree;
    game::RenderTreeFromJson(tree, [&nodes, &error](const data::Reader& data) {
        game::EntityPlacement ret;
        if (ret.FromJson(data)) {
            auto node = std::make_unique<game::EntityPlacement>(ret.Clone());
            node->SetName(base::FormatString("Copy of %1", ret.GetName()));
            nodes.push_back(std::move(node));
            return nodes.back().get();
        }
        error = true;
        return (game::EntityPlacement*)nullptr;
    }, json);
    if (error || nodes.empty())
    {
        NOTE("No render tree JSON found.");
        return;
    }

    // if the mouse pointer is not within the widget then adjust
    // the paste location to the center of the widget.
    QPoint mickey = mUI.widget->mapFromGlobal(QCursor::pos());
    if (mickey.x() < 0 || mickey.x() > mUI.widget->width() ||
        mickey.y() < 0 || mickey.y() > mUI.widget->height())
        mickey = QPoint(mUI.widget->width() * 0.5, mUI.widget->height() * 0.5);

    const auto& world_pos = MapWindowCoordinateToWorld(mUI, mState, mickey);

    auto* paste_root = nodes[0].get();
    paste_root->SetTranslation(world_pos);
    tree.LinkChild(nullptr, paste_root);

    // if we got this far, nodes should contain the nodes to be added
    // into the scene and tree should contain their hierarchy.
    for (auto& node : nodes)
    {
        // moving the unique ptr means that node address stays the same
        // thus the tree is still valid!
        node->SetEntity(mState.workspace->FindEntityClassById(node->GetEntityId()));
        mState.scene->PlaceEntity(std::move(node));
    }
    nodes.clear();
    // walk the tree and link the nodes into the scene.
    tree.PreOrderTraverseForEach([&nodes, this, &tree](game::EntityPlacement* node) {
        if (node == nullptr)
            return;
        auto* parent = tree.GetParent(node);
        mState.scene->LinkChild(parent, node);
    });

    mUI.tree->Rebuild();
    mUI.tree->SelectItemById(paste_root->GetId());
}

void SceneWidget::Undo()
{
    if (mUndoStack.size() <= 1)
    {
        NOTE("No undo available.");
        return;
    }
    // if the timer has run the top of the undo stack
    // is the same copy as the actual scene object.
    if (mUndoStack.back().GetHash() == mState.scene->GetHash())
        mUndoStack.pop_back();

    *mState.scene = mUndoStack.back();
    mState.view->Rebuild();
    mUndoStack.pop_back();
    mScriptVarModel->Reset();
    DisplayCurrentNodeProperties();
    DisplaySceneProperties();
    NOTE("Undo!");
}

void SceneWidget::Save()
{
    on_actionSave_triggered();
}

void SceneWidget::ZoomIn()
{
    const float value = GetValue(mUI.zoom);
    SetValue(mUI.zoom, value + 0.1f);
}
void SceneWidget::ZoomOut()
{
    const float value = GetValue(mUI.zoom);
    SetValue(mUI.zoom, value - 0.1f);
}
void SceneWidget::ReloadShaders()
{
    mUI.widget->ReloadShaders();
}
void SceneWidget::ReloadTextures()
{
    mUI.widget->ReloadTextures();
}
void SceneWidget::Shutdown()
{
    if (mPreview)
    {
        mPreview->Shutdown();
        mPreview->close();
        mPreview.reset();
    }

    mUI.widget->Dispose();
}
void SceneWidget::Update(double dt)
{
    const auto projection = mState.scene->GetProjection();
    // todo: we're passing nullptr for the tilemap here even though we
    // might have one associated with the scene. Right now though we know
    // that the renderer update doesn't use it, but this assumption should
    // be fixed.
    mState.renderer.SetProjection(projection);
    mState.renderer.UpdateRendererState(*mState.scene, nullptr);

    if (mPlayState == PlayState::Playing)
    {
        // todo: we're passing nullptr for the tilemap here even though we
        // might have one associated with the scene. Right now though we know
        // that the renderer update doesn't use it, but this assumption should
        // be fixed.
        mState.renderer.Update(*mState.scene, nullptr, mSceneTime, dt);
        mSceneTime += dt;

        if (mUIOverlayState.ui)
        {
            std::vector<engine::UIEngine::WidgetAction> widget_actions;
            std::vector<engine::UIEngine::WindowAction> window_actions;
            mUIOverlayState.ui->UpdateWindow(mSceneTime, dt, &widget_actions);
            mUIOverlayState.ui->UpdateState(mSceneTime, dt, &window_actions);
        }
    }
    else
    {
        mState.renderer.Update(*mState.scene, nullptr, 0.0f, 0.0f);
    }
    mCurrentTime += dt;

    mAnimator.Update(mUI, mState);

}
void SceneWidget::Render()
{
    // call for the widget to paint, it will set its own OpenGL context on this thread
    // and everything should be fine.
    mUI.widget->TriggerPaint();
}

void SceneWidget::RunGameLoopOnce()
{
    // WARNING: Calling into PlayWindow will change the OpenGL context on *this* thread
    if (!mPreview)
        return;

    if (mPreview->IsClosed())
    {
        mPreview->SaveState("preview_window");
        mPreview->Shutdown();
        mPreview->close();
        mPreview.reset();
    }
    else
    {
        mPreview->RunGameLoopOnce();
    }
}

bool SceneWidget::HasUnsavedChanges() const
{
    if (mOriginalHash == mState.scene->GetHash())
        return false;
    return true;
}

bool SceneWidget::OnEscape()
{
    if (mCurrentTool)
    {
        mCurrentTool.reset();
        UncheckPlacementActions();
    }
    else if (mUI.tree->GetSelectedItem())
    {
        mUI.tree->ClearSelection();
    }
    else
    {
        on_btnViewReset_clicked();
    }
    return true;
}

void SceneWidget::Refresh()
{
    if (mPreview && !mPreview->IsClosed())
    {
        mPreview->NonGameTick();
    }

    // don't take an undo snapshot while the mouse tool is in
    // action.
    if (mCurrentTool)
        return;
    // don't take an undo snapshot while the node name is being
    // edited.
    if (mUI.nodeName->hasFocus())
        return;

    if (mUndoStack.empty())
    {
        mUndoStack.push_back(*mState.scene);
    }
    const auto curr_hash = mState.scene->GetHash();
    const auto undo_hash = mUndoStack.back().GetHash();
    if (curr_hash != undo_hash)
    {
        mUndoStack.push_back(*mState.scene);
        DEBUG("Created undo copy. stack size: %1", mUndoStack.size());
    }
}

bool SceneWidget::GetStats(Stats* stats) const
{
    stats->time  = mSceneTime;
    stats->graphics.valid = true;
    stats->graphics.fps   = mUI.widget->GetCurrentFPS();
    const auto& dev_stats = mUI.widget->GetDeviceResourceStats();
    stats->device.static_vbo_mem_alloc    = dev_stats.static_vbo_mem_alloc;
    stats->device.static_vbo_mem_use      = dev_stats.static_vbo_mem_use;
    stats->device.dynamic_vbo_mem_alloc   = dev_stats.dynamic_vbo_mem_alloc;
    stats->device.dynamic_vbo_mem_use     = dev_stats.dynamic_vbo_mem_use;
    stats->device.streaming_vbo_mem_use   = dev_stats.streaming_vbo_mem_use;
    stats->device.streaming_vbo_mem_alloc = dev_stats.streaming_vbo_mem_alloc;
    return true;
}

void SceneWidget::SetState(MainWidget::State state)
{
    if (state == MainWidget::State::Play)
        on_actionPlay_triggered();
    else if (state == MainWidget::State::Pause)
        on_actionPause_triggered();
    else if (state == MainWidget::State::Stop)
        on_actionStop_triggered();
    else BUG("Missing state handling.");
}

QImage SceneWidget::TakeScreenshot() const
{
    return mUI.widget->TakeScreenshot();
}

void SceneWidget::on_name_textChanged(const QString&)
{
    mState.scene->SetName(GetValue(mUI.name));
}

void SceneWidget::on_cmbScripts_currentIndexChanged(int)
{
    mState.scene->SetScriptFileId(GetItemId(mUI.cmbScripts));
    SetEnabled(mUI.btnEditScript, true);
}

void SceneWidget::on_cmbTilemaps_currentIndexChanged(int)
{
    mState.scene->SetTilemapId(GetItemId(mUI.cmbTilemaps));
    SetEnabled(mUI.btnEditMap, true);
}

void SceneWidget::on_cmbSpatialIndex_currentIndexChanged(int)
{
    // Set the values based on what is currently in UI
    SetSpatialIndexParams();
    // then display appropriately (enable/disable the right stuff)
    DisplaySceneProperties();
}

void SceneWidget::on_spQuadMaxLevels_valueChanged(int)
{
    SetSpatialIndexParams();
}
void SceneWidget::on_spQuadMaxItems_valueChanged(int)
{
    SetSpatialIndexParams();
}

void SceneWidget::on_spDenseGridRows_valueChanged(int)
{
    SetSpatialIndexParams();
}
void SceneWidget::on_spDenseGridCols_valueChanged(int)
{
    SetSpatialIndexParams();
}
void SceneWidget::on_spinLeftBoundary_valueChanged(bool has_value, double value)
{
    SetSceneBoundary();
}
void SceneWidget::on_spinRightBoundary_valueChanged(bool has_value, double value)
{
    SetSceneBoundary();
}
void SceneWidget::on_spinTopBoundary_valueChanged(bool has_value, double value)
{
    SetSceneBoundary();
}
void SceneWidget::on_spinBottomBoundary_valueChanged(bool has_value, double value)
{
    SetSceneBoundary();
}

void SceneWidget::on_chkEnableBloom_stateChanged(int)
{
    if (GetValue(mUI.chkEnableBloom))
    {
        mState.scene->SetBloom(mBloom);
    }
    else
    {
        if (auto* bloom = mState.scene->GetBloom())
            mBloom = *bloom;
        mState.scene->ResetBloom();
    }
    DisplaySceneProperties();
}

void SceneWidget::on_bloomThresholdSpin_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->threshold = value;
        SetValue(mUI.bloomThresholdSlide, value);
    }
}

void SceneWidget::on_bloomRSpin_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->red = value;
        SetValue(mUI.bloomRSlide, value);
    }
}
void SceneWidget::on_bloomGSpin_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->green = value;
        SetValue(mUI.bloomGSlide, value);
    }
}
void SceneWidget::on_bloomBSpin_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->blue = value;
        SetValue(mUI.bloomBSlide, value);
    }
}

void SceneWidget::on_bloomThresholdSlide_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->threshold = value;
        SetValue(mUI.bloomThresholdSpin, value);
    }
}
void SceneWidget::on_bloomRSlide_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->red = value;
        SetValue(mUI.bloomRSpin, value);
    }
}
void SceneWidget::on_bloomGSlide_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->green = value;
        SetValue(mUI.bloomGSpin, value);
    }
}
void SceneWidget::on_bloomBSlide_valueChanged(double value)
{
    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->blue = value;
        SetValue(mUI.bloomBSpin, value);
    }
}

void SceneWidget::on_btnResetBloom_clicked()
{
    game::SceneClass::BloomFilter defaults;

    SetValue(mUI.bloomRSlide, defaults.red);
    SetValue(mUI.bloomGSlide, defaults.green);
    SetValue(mUI.bloomBSlide, defaults.blue);

    SetValue(mUI.bloomRSpin, defaults.red);
    SetValue(mUI.bloomGSpin, defaults.green);
    SetValue(mUI.bloomBSpin, defaults.blue);

    if (auto* bloom = mState.scene->GetBloom())
    {
        bloom->red   = defaults.red;
        bloom->green = defaults.green;
        bloom->blue  = defaults.blue;
    }
}

void SceneWidget::on_cmbShading_currentIndexChanged(int)
{
    mState.scene->SetShadingMode(GetValue(mUI.cmbShading));
}

void SceneWidget::on_cmbProjection_currentIndexChanged(int)
{
    mState.scene->SetProjection(GetValue(mUI.cmbProjection));
}

void SceneWidget::on_cmbFogMode_currentIndexChanged(int)
{
    SetSceneFog();
}

void SceneWidget::on_fogColor_colorChanged(const QColor&)
{
    SetSceneFog();
}

void SceneWidget::on_fogStartDepth_valueChanged(double)
{
    SetSceneFog();
}
void SceneWidget::on_fogEndDepth_valueChanged(double)
{
    SetSceneFog();
}

void SceneWidget::on_fogDensity_valueChanged()
{
    SetSceneFog();
}

void SceneWidget::on_translateX_valueChanged(double)
{
    const float value = GetValue(mUI.translateX);
    mState.camera_offset_x = -value;
}
void SceneWidget::on_translateY_valueChanged(double)
{
    const float value = GetValue(mUI.translateY);
    mState.camera_offset_y = -value;
}

void SceneWidget::on_actionPlay_triggered()
{
    mPlayState = PlayState::Playing;
    mUI.actionPlay->setEnabled(false);
    mUI.actionPause->setEnabled(true);
    mUI.actionStop->setEnabled(true);

    // the only way to reset the state is to create a new instance of UI
    mUIOverlayState.ui.reset();
    mUIOverlayState.id.clear();

}
void SceneWidget::on_actionPause_triggered()
{
    mPlayState = PlayState::Paused;
    mUI.actionPlay->setEnabled(true);
    mUI.actionPause->setEnabled(false);
    mUI.actionStop->setEnabled(true);
}
void SceneWidget::on_actionStop_triggered()
{
    mSceneTime = 0.0f;
    mPlayState = PlayState::Stopped;
    mUI.actionPlay->setEnabled(true);
    mUI.actionPause->setEnabled(false);
    mUI.actionStop->setEnabled(false);
    mState.renderer.ClearPaintState();
}
void SceneWidget::on_actionSave_triggered()
{
    if (!MustHaveInput(mUI.name))
        return;

    app::SceneResource resource(mState.scene, GetValue(mUI.name));
    SetUserProperty(resource, "camera_offset_x", mState.camera_offset_x);
    SetUserProperty(resource, "camera_offset_y", mState.camera_offset_y);
    SetUserProperty(resource, "camera_scale_x", mUI.scaleX);
    SetUserProperty(resource, "camera_scale_y", mUI.scaleY);
    SetUserProperty(resource, "camera_rotation", mUI.rotation);
    SetUserProperty(resource, "zoom", mUI.zoom);
    SetUserProperty(resource, "grid", mUI.cmbGrid);
    SetUserProperty(resource, "snap", mUI.actionSnapGrid);
    SetUserProperty(resource, "show_origin", mUI.actionShowOrigin);
    SetUserProperty(resource, "show_grid", mUI.actionShowGrid);
    SetUserProperty(resource, "show_viewport", mUI.actionShowViewport);
    SetUserProperty(resource, "show_map", mUI.actionShowMap);
    SetUserProperty(resource, "show_fog", mUI.actionShowFog);
    SetUserProperty(resource, "widget", mUI.widget);
    SetUserProperty(resource, "quadtree_max_items", mUI.spQuadMaxItems);
    SetUserProperty(resource, "quadtree_max_levels", mUI.spQuadMaxLevels);
    SetUserProperty(resource, "densegrid_num_rows", mUI.spDenseGridRows);
    SetUserProperty(resource, "densegrid_num_cols", mUI.spDenseGridCols);
    SetUserProperty(resource, "left_boundary", mUI.spinLeftBoundary);
    SetUserProperty(resource, "right_boundary", mUI.spinRightBoundary);
    SetUserProperty(resource, "top_boundary", mUI.spinTopBoundary);
    SetUserProperty(resource, "bottom_boundary", mUI.spinBottomBoundary);
    SetUserProperty(resource, "variables_group", mUI.sceneVariablesGroup);
    SetUserProperty(resource, "base_group", mUI.sceneBaseGroup);
    SetUserProperty(resource, "bounds_group", mUI.sceneBoundsGroup);
    SetUserProperty(resource, "index_group", mUI.sceneIndexGroup);
    SetUserProperty(resource, "renderer_group", mUI.rendererGroup);
    SetUserProperty(resource, "bloom_threshold", mBloom.threshold);
    SetUserProperty(resource, "bloom_red",       mBloom.red);
    SetUserProperty(resource, "bloom_green",     mBloom.green);
    SetUserProperty(resource, "bloom_blue",      mBloom.blue);
    SetUserProperty(resource, "main_splitter", mUI.mainSplitter);
    SetUserProperty(resource, "right_splitter", mUI.rightSplitter);
    SetUserProperty(resource, "ui_overlay", mUI.cmbUIOverlay);

    mState.workspace->SaveResource(resource);
    mOriginalHash = mState.scene->GetHash();
}

void SceneWidget::on_actionFind_triggered()
{
    DlgFindEntity dlg(this, *mState.scene);
    if (dlg.exec() == QDialog::Rejected)
        return;

    const auto* node = dlg.GetNode();
    if (node == nullptr)
        return;

    FindNode(node);
    mUI.tree->SelectItemById(node->GetId());
    mUI.widget->setFocus();
}

void SceneWidget::on_actionEditEntityClass_triggered()
{
    on_btnEditEntity_clicked();
}

bool SceneWidget::StartPreview()
{
    on_actionPreview_triggered();
    return mPreview != nullptr;
}
bool SceneWidget::StopPreview()
{
    if (!mPreview)
        return false;
    mPreview->SaveState("preview_window");
    mPreview->Shutdown();
    mPreview->close();
    mPreview.reset();
    return true;
}

bool SceneWidget::TakePreviewScreenshot(const app::AnyString& file)
{
    if (!mPreview || mPreview->IsClosed())
        return false;
    return mPreview->TakeScreenshot(file);
}

bool SceneWidget::ExecutePreviewEventScript(const app::AnyString& file)
{
    if (!mPreview || mPreview->IsClosed())
        return false;
    return mPreview->ExecuteEventScript(file);
}

void SceneWidget::on_actionPreview_triggered()
{
    if (mPreview)
    {
        mPreview->ActivateWindow();
    }
    else
    {
        auto preview = std::make_unique<PlayWindow>(*mState.workspace);
        preview->LoadState("preview_window", this);
        preview->ShowWithWAR();
        preview->LoadPreview(mState.scene);
        mPreview = std::move(preview);
    }
}

void SceneWidget::on_actionNodeEdit_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        auto klass = node->GetEntityClass();
        if (!klass)
            return;

        DlgEntity dlg(this, mState.workspace, *klass, *node);
        dlg.exec();

        node->ClearStaleScriptValues(*klass);
    }
}

void SceneWidget::on_actionNodeDelete_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        mState.scene->DeletePlacement(node);

        mUI.tree->Rebuild();
        mUI.tree->ClearSelection();
    }
}

void SceneWidget::on_actionNodeBreakLink_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        node->SetParentRenderTreeNodeId("");
        mState.scene->BreakChild(node);
        mState.scene->LinkChild(nullptr, node);
        mUI.tree->Rebuild();
    }
}

void SceneWidget::on_actionNodeDuplicate_triggered()
{
    if (const auto* node = GetCurrentNode())
    {
        auto* dupe = mState.scene->DuplicatePlacement(node);
        // update the translation for the parent of the new hierarchy
        // so that it's possible to tell it apart from the source of the copy.
        dupe->SetTranslation(node->GetTranslation() * 1.2f);
        // unlock (in case it was locked) it's 100% the user wants
        // to move the object immediately after duplication.
        dupe->SetFlag(game::EntityPlacement::Flags::LockedInEditor, false);

        mState.view->Rebuild();
        mState.view->SelectItemById(dupe->GetId());
    }
}

void SceneWidget::on_actionNodeMoveUpLayer_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        const int layer = node->GetRenderLayer();
        node->SetRenderLayer(layer + 1);
    }
    DisplayCurrentNodeProperties();
}
void SceneWidget::on_actionNodeMoveDownLayer_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        const int layer = node->GetRenderLayer();
        node->SetRenderLayer(layer - 1);
    }
    DisplayCurrentNodeProperties();
}

void SceneWidget::on_actionNodeFind_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        FindNode(node);
        mUI.tree->SelectItemById(node->GetId());
        mUI.widget->setFocus();
    }
}

void SceneWidget::on_actionEntityVarRef_triggered()
{
    if (auto* node = GetCurrentNode())
    {
        std::vector<ResourceListItem> entities;
        std::vector<ResourceListItem> nodes;
        for (size_t i = 0; i < mState.scene->GetNumNodes(); ++i)
        {
            const auto& placement = mState.scene->GetPlacement(i);
            ResourceListItem item;
            item.name = placement.GetName();
            item.id   = placement.GetId();
            entities.push_back(std::move(item));
        }
        QString name = app::FromUtf8(node->GetName());
        name = name.replace(' ', '_');
        name = name.toLower();
        game::ScriptVar::EntityReference  ref;
        ref.id = node->GetId();

        game::ScriptVar var(app::ToUtf8(name), ref);
        var.SetPrivate(true);
        DlgScriptVar dlg(nodes, entities, mState.workspace->ListAllMaterials(),
                         this, var);
        if (dlg.exec() == QDialog::Rejected)
            return;

        mScriptVarModel->AddVariable(std::move(var));
        SetEnabled(mUI.btnEditScriptVar, true);
        SetEnabled(mUI.btnDeleteScriptVar, true);
    }
}

void SceneWidget::on_actionScriptVarAdd_triggered()
{
    on_btnNewScriptVar_clicked();
}
void SceneWidget::on_actionScriptVarDel_triggered()
{
    on_btnDeleteScriptVar_clicked();
}
void SceneWidget::on_actionScriptVarEdit_triggered()
{
    on_btnEditScriptVar_clicked();
}

void SceneWidget::on_btnEditScript_clicked()
{
    const auto& id = (QString)GetItemId(mUI.cmbScripts);
    if (id.isEmpty())
        return;
    emit OpenResource(id);
}

void SceneWidget::on_btnResetScript_clicked()
{
    mState.scene->ResetScriptFile();
    SetValue(mUI.cmbScripts, -1);
    SetEnabled(mUI.btnEditScript, false);
}
void SceneWidget::on_btnAddScript_clicked()
{
    app::LuaScript script;
    // use the script ID as the file name so that we can
    // avoid naming clashes and always find the correct lua
    // file even if the entity is later renamed.
    const auto& uri  = app::toString("ws://lua/%1.lua", script.GetId());
    const auto& file = mState.workspace->MapFileToFilesystem(uri);

    if (app::FileExists(file))
    {
        QMessageBox msg(this);
        msg.setIcon(QMessageBox::Question);
        msg.setWindowTitle(tr("File already exists"));
        msg.setText(tr("Overwrite existing script file?\n%1").arg(file));
        msg.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        if (msg.exec() == QMessageBox::Cancel)
            return;
    }

    bool accepted = false;

    QString name = app::GenerateScriptVarName(GetValue(mUI.name), "scene");

    DlgScriptVarName dlg(this, name, "scene");
    if (dlg.exec() == QDialog::Rejected)
        return;

    name = dlg.GetName();
    if (name.isEmpty())
        return;

    QString source = GenerateSceneScriptSource(name);

    QFile::FileError err_val = QFile::FileError::NoError;
    QString err_str;
    if (!app::WriteTextFile(file, source, &err_val, &err_str))
    {
        ERROR("Failed to write file. [file='%1', err_val=%2, err_str='%3']", file, err_val, err_str);
        QMessageBox msg(this);
        msg.setIcon(QMessageBox::Critical);
        msg.setWindowTitle("Error Occurred");
        msg.setText(tr("Failed to write the script file. [%1]").arg(err_str));
        msg.setStandardButtons(QMessageBox::Ok);
        msg.exec();
        return;
    }

    script.SetFileURI(uri);
    app::LuaScriptResource resource(script, name);
    mState.workspace->SaveResource(resource);
    mState.scene->SetScriptFileId(script.GetId());

    auto* widget = new ScriptWidget(mState.workspace, resource);
    emit OpenNewWidget(widget);

    SetValue(mUI.cmbScripts, ListItemId(script.GetId()));
    SetEnabled(mUI.btnEditScript, true);
}

void SceneWidget::on_btnEditMap_clicked()
{
    const auto& id = (QString)GetItemId(mUI.cmbTilemaps);
    if (id.isEmpty())
        return;

    emit OpenResource(id);
}
void SceneWidget::on_btnAddMap_clicked()
{
    auto* widget = new TilemapWidget(mState.workspace);
    widget->Save();
    emit OpenNewWidget(widget);

    QString id = widget->GetId();
    mState.scene->SetTilemapId(app::ToUtf8(id));
    SetValue(mUI.cmbTilemaps, ListItemId(id));
    SetEnabled(mUI.btnEditMap, true);
}

void SceneWidget::on_btnResetMap_clicked()
{
    mState.scene->ResetTilemap();
    SetValue(mUI.cmbTilemaps, -1);
    SetEnabled(mUI.btnEditMap, false);
    mTilemap.reset();
}

void SceneWidget::on_btnNewScriptVar_clicked()
{
    NewScriptVar(game::ScriptVar::Type::String);
}
void SceneWidget::NewScriptVar(game::ScriptVar::Type type)
{
    std::vector<ResourceListItem> entities;
    std::vector<ResourceListItem> nodes;
    for (size_t i=0; i<mState.scene->GetNumNodes(); ++i)
    {
        const auto& node = mState.scene->GetPlacement(i);
        ResourceListItem item;
        item.name = node.GetName();
        item.id   = node.GetId();
        entities.push_back(std::move(item));
    }

    game::ScriptVar var = CreateScriptVar("My_Var", type);
    var.SetPrivate(true);
    DlgScriptVar dlg(nodes, entities, mState.workspace->ListAllMaterials(),
                     this, var);
    if (dlg.exec() == QDialog::Rejected)
        return;

    mScriptVarModel->AddVariable(std::move(var));
    SetEnabled(mUI.btnEditScriptVar, true);
    SetEnabled(mUI.btnDeleteScriptVar, true);
}
void SceneWidget::on_btnEditScriptVar_clicked()
{
    auto items = mUI.scriptVarList->selectionModel()->selectedRows();
    if (items.isEmpty())
        return;

    std::vector<ResourceListItem> entities;
    std::vector<ResourceListItem> nodes;
    for (size_t i=0; i<mState.scene->GetNumNodes(); ++i)
    {
        const auto& node = mState.scene->GetPlacement(i);
        ResourceListItem item;
        item.name = node.GetName();
        item.id   = node.GetId();
        entities.push_back(std::move(item));
    }

    // single selection for now.
    const auto index = items[0];
    game::ScriptVar var = mState.scene->GetScriptVar(index.row());
    DlgScriptVar dlg(nodes, entities, mState.workspace->ListAllMaterials(),
                     this, var);
    if (dlg.exec() == QDialog::Rejected)
        return;

    mScriptVarModel->EditVariable(index.row(), std::move(var));
}
void SceneWidget::on_btnDeleteScriptVar_clicked()
{
    auto items = mUI.scriptVarList->selectionModel()->selectedRows();
    if (items.isEmpty())
        return;

    // single selection for now.
    const auto index = items[0];
    mScriptVarModel->DeleteVariable(index.row());
    const auto vars = mState.scene->GetNumScriptVars();
    SetEnabled(mUI.btnEditScriptVar, vars > 0);
    SetEnabled(mUI.btnDeleteScriptVar, vars > 0);
}

void SceneWidget::on_btnViewPlus90_clicked()
{
    mAnimator.Plus90(mUI, mState);
}

void SceneWidget::on_btnViewMinus90_clicked()
{
    mAnimator.Minus90(mUI, mState);
}

void SceneWidget::on_btnViewReset_clicked()
{
    mAnimator.Reset(mUI, mState);
    SetValue(mUI.scaleX,     1.0f);
    SetValue(mUI.scaleY,     1.0f);
}

void SceneWidget::on_btnMoreViewportSettings_clicked()
{
    const auto visible = mUI.transform->isVisible();
    SetVisible(mUI.transform, !visible);
    if (!visible)
        mUI.btnMoreViewportSettings->setArrowType(Qt::ArrowType::DownArrow);
    else mUI.btnMoreViewportSettings->setArrowType(Qt::ArrowType::UpArrow);
}

void SceneWidget::on_btnResetUI_clicked()
{
    mUIOverlayState.id.clear();
    mUIOverlayState.ui.reset();
    SetValue(mUI.cmbUIOverlay, -1);
}

void SceneWidget::on_widgetColor_colorChanged(QColor color)
{
    mUI.widget->SetClearColor(ToGfx(color));
}

void SceneWidget::on_nodeName_textChanged(const QString& text)
{
    TreeWidget::TreeItem* item = mUI.tree->GetSelectedItem();
    if (item == nullptr)
        return;
    else if (!item->GetUserData())
        return;
    auto* node = static_cast<game::EntityPlacement*>(item->GetUserData());
    node->SetName(app::ToUtf8(text));
    item->SetText(text);
    mUI.tree->Update();
}

void SceneWidget::on_nodeEntity_currentIndexChanged(const QString& name)
{
    if (auto* node = GetCurrentNode())
    {
        auto klass = mState.workspace->GetEntityClassById(GetItemId(mUI.nodeEntity));
        node->SetEntity(klass);

        const auto visible_in_game = node->TestFlag(game::EntityPlacement::Flags::VisibleInGame);
        const auto visible_in_editor = node->TestFlag(game::EntityPlacement::Flags::VisibleInEditor);
        // reset the entity instance parameters to defaults since the
        // entity class has changed. only save the flags that are changed
        // through this editor UI.
        node->ResetEntityParams();
        node->SetFlag(game::EntityPlacement::Flags::VisibleInGame, visible_in_game);
        node->SetFlag(game::EntityPlacement::Flags::VisibleInEditor, visible_in_editor);
        NOTE("Entity parameters were reset to default.");
    }
}

void SceneWidget::on_nodeRenderLayer_valueChanged(int layer)
{
    if (auto* node = GetCurrentNode())
    {
        node->SetRenderLayer(layer);
    }
}

void SceneWidget::on_nodeLink_currentIndexChanged(const QString&)
{
    if (auto* node = GetCurrentNode())
    {
        const auto& id = mUI.nodeLink->currentData().toString();
        node->SetParentRenderTreeNodeId(app::ToUtf8(id));
    }
}

void SceneWidget::on_nodeIsVisible_stateChanged(int)
{
    if (auto* node = GetCurrentNode())
    {
        node->SetFlag(game::EntityPlacement::Flags::VisibleInGame, GetValue(mUI.nodeIsVisible));
    }
}
void SceneWidget::on_nodeTranslate_ValueChanged(const Vector2*)
{
    ApplyNodeTransform();
}
void SceneWidget::on_nodeScale_ValueChanged(const Vector2*)
{
    ApplyNodeTransform();
}
void SceneWidget::on_nodeRotation_valueChanged(double value)
{
    ApplyNodeTransform();
}

void SceneWidget::on_btnEditEntity_clicked()
{
    if (auto* node = GetCurrentNode())
    {
        const auto& id = (QString)GetItemId(mUI.nodeEntity);
        if (id.isEmpty())
            return;

        emit OpenResource(id);
    }
}

void SceneWidget::on_btnEntityParams_clicked()
{
    if (auto* node = GetCurrentNode())
    {
        auto klass = node->GetEntityClass();
        if (!klass)
            return;

        DlgEntity dlg(this, mState.workspace, *klass, *node);
        dlg.exec();

        node->ClearStaleScriptValues(*klass);
    }
}

void SceneWidget::on_btnNodePlus90_clicked()
{
    if (auto* node = GetCurrentNode())
    {
        const float value = GetValue(mUI.nodeRotation);
        // careful, triggers value changed event.
        mUI.nodeRotation->setValue(math::clamp(-180.0f, 180.0f, value + 90.0f));
    }
}
void SceneWidget::on_btnNodeMinus90_clicked()
{
    if (auto* node = GetCurrentNode())
    {
        const float value = GetValue(mUI.nodeRotation);
        // careful, triggers value changed event.
        mUI.nodeRotation->setValue(math::clamp(-180.0f, 180.0f, value - 90.0f));
    }
}

void SceneWidget::on_tree_customContextMenuRequested(QPoint)
{
    const auto& tree = mState.scene->GetRenderTree();
    const auto* node = GetCurrentNode();
    mUI.actionNodeDuplicate->setEnabled(node != nullptr);
    mUI.actionNodeDelete->setEnabled(node != nullptr);
    mUI.actionNodeMoveDownLayer->setEnabled(node != nullptr);
    mUI.actionNodeMoveUpLayer->setEnabled(node != nullptr);
    mUI.actionNodeBreakLink->setEnabled(node != nullptr && tree.GetParent(node));
    mUI.actionNodeEdit->setEnabled(node != nullptr);
    mUI.actionNodeFind->setEnabled(node != nullptr);
    mUI.actionEntityVarRef->setEnabled(node != nullptr);
    mUI.actionEditEntityClass->setEnabled(node != nullptr);

    QMenu menu(this);
    menu.addAction(mUI.actionNodeMoveUpLayer);
    menu.addAction(mUI.actionNodeMoveDownLayer);
    menu.addAction(mUI.actionNodeDuplicate);
    menu.addAction(mUI.actionNodeBreakLink);
    menu.addAction(mUI.actionNodeFind);
    menu.addSeparator();
    menu.addAction(mUI.actionNodeEdit);
    menu.addAction(mUI.actionEditEntityClass);
    menu.addSeparator();
    menu.addAction(mUI.actionEntityVarRef);
    menu.addSeparator();
    menu.addAction(mUI.actionNodeDelete);
    menu.exec(QCursor::pos());
}

void SceneWidget::on_scriptVarList_customContextMenuRequested(QPoint)
{
    QMenu menu(this);
    menu.addAction(mUI.actionScriptVarAdd);
    menu.addAction(mUI.actionScriptVarEdit);
    menu.addAction(mUI.actionScriptVarDel);
    menu.exec(QCursor::pos());
}

void SceneWidget::on_scriptVarList_doubleClicked(const QModelIndex&)
{
    // double click is not one of the edit triggers (see the UI designer),
    // instead it opens the edit dialog.
    on_btnEditScriptVar_clicked();
}

void SceneWidget::PlaceAnyEntity()
{
    const auto snap = (bool)GetValue(mUI.actionSnapGrid);
    const auto grid = (GridDensity)GetValue(mUI.cmbGrid);
    const auto grid_size = (unsigned)grid;
    auto tool = std::make_unique<PlaceEntityTool>(mState, snap, grid_size);
    tool->SetWorldPos(MapWindowCoordinateToWorld(mUI, mState, mUI.widget->mapFromGlobal(QCursor::pos())));
    mCurrentTool = std::move(tool);
}

void SceneWidget::PlaceNewEntity()
{
    const auto* action = qobject_cast<QAction*>(sender());
    const auto klassid = action->data().toString();
    auto entity = mState.workspace->GetEntityClassById(klassid);
    ASSERT(entity);

    const auto snap = (bool)GetValue(mUI.actionSnapGrid);
    const auto grid = (GridDensity)GetValue(mUI.cmbGrid);
    const auto grid_size = (unsigned)grid;
    mCurrentTool = std::make_unique<PlaceEntityTool>(mState, entity, snap, grid_size);
}

void SceneWidget::TreeCurrentNodeChangedEvent()
{
    DisplayCurrentNodeProperties();
}
void SceneWidget::TreeDragEvent(TreeWidget::TreeItem* item, TreeWidget::TreeItem* target)
{
    auto& tree = mState.scene->GetRenderTree();
    auto* src_value = static_cast<game::EntityPlacement*>(item->GetUserData());
    auto* dst_value = static_cast<game::EntityPlacement*>(target->GetUserData());

    // check if we're trying to drag a parent onto its own child
    if (game::SearchChild(tree, dst_value, src_value))
        return;

    const bool retain_world_transform = true;
    mState.scene->ReparentChild(dst_value, src_value, retain_world_transform);

}
void SceneWidget::TreeClickEvent(TreeWidget::TreeItem* item, unsigned icon_index)
{
    if (auto* node = GetCurrentNode())
    {
        if (icon_index == 0)
        {
            const bool visibility = !node->TestFlag(game::EntityPlacement::Flags::VisibleInEditor);
            node->SetFlag(game::EntityPlacement::Flags::VisibleInEditor, visibility);
            item->SetVisibilityIcon(visibility ? QIcon() : QIcon("icons:crossed_eye.png"));
        }
        else if (icon_index == 1)
        {
            const bool locked = !node->TestFlag(game::EntityPlacement::Flags::LockedInEditor);
            node->SetFlag(game::EntityPlacement::Flags::LockedInEditor, locked);
            item->SetLockedIcon(locked ? QIcon("icons:lock.png") : QIcon());
            SetEnabled(mUI.nodeTransform, !locked);
        }
        mUI.tree->Update();
    }
}

void SceneWidget::OnAddResource(const app::Resource* resource)
{
    RebuildCombos();
    RebuildMenus();
    DisplaySceneProperties();
    DisplayCurrentNodeProperties();
}
void SceneWidget::OnRemoveResource(const app::Resource* resource)
{
    UpdateResourceReferences();
    RebuildCombos();
    RebuildMenus();
    DisplayCurrentNodeProperties();
    DisplaySceneProperties();
}
void SceneWidget::OnUpdateResource(const app::Resource* resource)
{
    mState.renderer.ClearPaintState();

    RebuildCombos();
    RebuildMenus();

    if (resource->IsUI())
    {
        if (resource->GetId() == mUIOverlayState.id)
        {
            mUIOverlayState.id.clear();
            mUIOverlayState.ui.reset();
        }
    }

    if (!resource->IsTilemap())
        return;

    if (!mState.scene->HasTilemap())
        return;

    const auto& mapId = mState.scene->GetTilemapId();
    if (mapId != resource->GetIdUtf8())
        return;

    // if the tilemap this scene refers to was just modified
    // then force a re-load by resetting the map object.
    mTilemap.reset();
}

void SceneWidget::PaintScene(gfx::Painter& painter, double /*secs*/)
{
    const auto width  = mUI.widget->width();
    const auto height = mUI.widget->height();
    const auto zoom   = (float)GetValue(mUI.zoom);
    const auto xs     = (float)GetValue(mUI.scaleX);
    const auto ys     = (float)GetValue(mUI.scaleY);
    const auto grid   = (GridDensity)GetValue(mUI.cmbGrid);
    const auto scene_projection = mState.scene->GetProjection();

    SetValue(mUI.widgetColor, mUI.widget->GetCurrentClearColor());

    gfx::Device* device = painter.GetDevice();

    gfx::Painter scene_painter(device);
    scene_painter.SetViewMatrix(CreateViewMatrix(mUI, mState, scene_projection));
    scene_painter.SetProjectionMatrix(CreateProjectionMatrix(mUI, engine::Projection::Orthographic));
    scene_painter.SetPixelRatio(glm::vec2{xs*zoom, ys*zoom});
    scene_painter.SetViewport(0, 0, width, height);
    scene_painter.SetSurfaceSize(width, height);
    scene_painter.SetEditingMode(true);

    // render the actual scene
    {
        if (mState.scene->HasTilemap())
        {
            const auto& mapId = mState.scene->GetTilemapId();
            if (!mTilemap || mTilemap->GetClassId() != mapId)
            {
                auto klass = mState.workspace->GetTilemapClassById(mapId);
                mTilemap = game::CreateTilemap(klass);
                mTilemap->Load(*mState.workspace);
            }
        }

        // setup a viewport rect for culling draw packets against
        // draw packets which don't intersect with the viewrect are culled
        // for improved perf.

        //const game::FRect viewport(0, 0, width, height);

        // todo: reimplement culling
        const game::FRect viewport(0, 0, 0, 0);

        DrawHook draw_hook(GetCurrentNode(), viewport);
        draw_hook.SetIsPlaying(mPlayState == PlayState::Playing);
        draw_hook.SetDrawVectors(true);
        draw_hook.SetDrawSelectionBox(true);
        draw_hook.SetTilemap(mTilemap.get());
        draw_hook.SetSceneProjection(scene_projection);
        draw_hook.SetViewZoom(glm::vec2(xs*zoom,ys*zoom));

        const auto camera_position = glm::vec2{mState.camera_offset_x, mState.camera_offset_y};
        const auto camera_scale    = glm::vec2{xs, ys};
        const auto camera_rotation = (float)GetValue(mUI.rotation);

        LowLevelRenderHook low_level_render_hook(
                camera_position,
                camera_scale,
                scene_projection,
                camera_rotation,
                width, height,
                zoom,
                grid,
                GetValue(mUI.actionShowGrid));

        engine::Renderer::Camera camera;
        camera.clear_color = mUI.widget->GetCurrentClearColor();
        camera.position    = camera_position;
        camera.rotation    = camera_rotation;
        camera.scale       = camera_scale * zoom;
        camera.viewport    = game::FRect(-width*0.5f, -height*0.5f, width, height);
        camera.ppa         = engine::ComputePerspectiveProjection(camera.viewport);
        mState.renderer.SetCamera(camera);

        engine::Renderer::Surface surface;
        surface.viewport = gfx::IRect(0, 0, width, height);
        surface.size     = gfx::USize(width, height);
        mState.renderer.SetSurface(surface);

        mState.renderer.SetLowLevelRendererHook(&low_level_render_hook);
        mState.renderer.SetClassLibrary(mState.workspace);
        mState.renderer.SetEditingMode(true);
        mState.renderer.SetProjection(scene_projection);
        mState.renderer.SetPacketFilter(&draw_hook);

        const auto shading = (game::SceneClass::SceneShadingMode)GetValue(mUI.cmbShading);
        if (shading == game::SceneClass::SceneShadingMode::BasicLight)
            mState.renderer.SetStyle(engine::Renderer::RenderingStyle::BasicShading);
        else if (shading == game::SceneClass::SceneShadingMode::Flat)
            mState.renderer.SetStyle(engine::Renderer::RenderingStyle::FlatColor);

        if (auto* bloom = mState.scene->GetBloom())
        {
            engine::Renderer::BloomParams bloom_params;
            bloom_params.threshold = bloom->threshold;
            bloom_params.red       = bloom->red;
            bloom_params.green     = bloom->green;
            bloom_params.blue      = bloom->blue;
            mState.renderer.SetBloom(bloom_params);
            mState.renderer.EnableEffect(engine::Renderer::Effects::Bloom, true);
        }
        else
        {
            mState.renderer.EnableEffect(engine::Renderer::Effects::Bloom, false);
        }

        if (auto* fog = mState.scene->GetFog())
        {
            const bool show_fog = GetValue(mUI.actionShowFog);
            mState.renderer.SetFog(*fog);
            mState.renderer.EnableFog(show_fog);
        }
        else
        {
            mState.renderer.EnableFog(false);
        }
        // we don't have an UI to control the individual map layers in the
        // scene widget so only expose a "master" flag that controls the map
        // visibility in the scene overall and then the layers are controlled
        // by the map klass setting (which are available currently only in the
        // map editor...)
        const bool show_map = GetValue(mUI.actionShowMap);
        const auto* map = show_map ? mTilemap.get() : nullptr;

        mState.renderer.BeginFrame();
        mState.renderer.CreateFrame(*mState.scene, map, &draw_hook);
        mState.renderer.DrawFrame(*device);

        if (mCurrentTool)
            mCurrentTool->Render(painter, scene_painter);

        // Remember that the tool can also render using the renderer.
        // If that happens after the call to "EndFrame" the renderer
        // resources are lost in EndFrame and the tool's render call will
        // end up recreating them again.
        mState.renderer.EndFrame();
    }

    for (size_t i=0; i<mState.scene->GetNumNodes(); ++i)
    {
        const auto& node = mState.scene->GetPlacement(i);
        const auto& entity_klass = node.GetEntityClass();
        if (entity_klass)
            continue;
        const auto& pos = mState.scene->MapCoordsFromNodeBox({0.0f, 0.0f}, &node);
        ShowError(base::FormatString("%1 Missing entity reference!", node.GetName()), pos, scene_painter);
    }

    if (mState.scene->GetNumNodes() == 0)
    {
        ShowInstruction(
            "Create a new scene where game play takes place.\n\n"
            "INSTRUCTIONS\n"
            "1. Select 'Place Entity' in the main tool bar above.\n"
            "2. Move the mouse to place the entity into the scene.\n"
            "3. Use the mouse wheel to scroll through the entities.\n"
            "4. Press 'Escape' to quit placing entities.\n\n\n"
            "Hit 'Play' to animate materials and shapes.\n"
            "Hit 'Test Run' to test the scene.\n"
            "Hit 'Save' to save the scene.",
            gfx::FRect(0, 0, width, height),
            painter, 28
        );
        return;
    }

    // right arrow
    if (GetValue(mUI.actionShowOrigin))
    {
        gfx::Transform view;
        DrawBasisVectors(scene_painter, view, glm::vec2(xs*zoom, ys*zoom));
    }

    if (GetValue(mUI.actionShowViewport))
    {
        gfx::Transform view;
        MakeViewTransform(mUI, mState, view);
        const auto& settings = mState.workspace->GetProjectSettings();
        const float game_width = settings.viewport_width;
        const float game_height = settings.viewport_height;
        DrawViewport(painter, view, game_width, game_height, width, height);
    }

    auto CreateUserInterfaceOverlay = [this]() {
        const std::string& id = GetItemId(mUI.cmbUIOverlay);
        if (id.empty()) {
            mUIOverlayState.ui.reset();
            mUIOverlayState.id.clear();
            return;
        }
        if (mUIOverlayState.ui && mUIOverlayState.id == id)
            return;
        const auto& window_klass = mState.workspace->FindUIById(id);
        if (!window_klass)
            return;
        auto window = std::make_shared<uik::Window>(*window_klass);

        auto ui = std::make_unique<engine::UIEngine>();
        ui->SetClassLibrary(mState.workspace);
        ui->SetLoader(mState.workspace);
        ui->SetEditingMode(false);
        ui->OpenWindowStackState(window);
        mUIOverlayState.ui = std::move(ui);
        mUIOverlayState.id = id;
    };

    CreateUserInterfaceOverlay();

    if (mUIOverlayState.ui)
    {
        const auto& settings = mState.workspace->GetProjectSettings();

        gfx::Transform view;
        MakeViewTransform(mUI, mState, view);
        game::FBox viewport(settings.viewport_width, settings.viewport_height);
        viewport.Transform(view.GetAsMatrix());

        const auto viewport_width = viewport.GetWidth();
        const auto viewport_height = viewport.GetHeight();
        const auto xpos = (width - viewport_width) / 2;
        const auto ypos = (height - viewport_height) / 2;

        auto* device = painter.GetDevice();
        mUIOverlayState.ui->SetSurfaceSize(width, height);
        mUIOverlayState.ui->Draw(gfx::FRect(xpos, ypos, viewport_width, viewport_height), *device);
    }

    PrintMousePos(painter);
}

void SceneWidget::MouseMove(QMouseEvent* event)
{
    if (mCurrentTool)
    {
        const auto projection = mState.scene->GetProjection();
        const MouseEvent mickey(event, mUI, mState, projection);

        mCurrentTool->MouseMove(mickey);
        // update the properties that might have changed as the result of application
        // of the current tool.
        DisplayCurrentCameraLocation();
        DisplayCurrentNodeProperties();
    }
}
void SceneWidget::MousePress(QMouseEvent* event)
{
    const auto projection = mState.scene->GetProjection();
    const MouseEvent mickey(event, mUI, mState, projection);

    if (!mCurrentTool && (mickey->button() == Qt::LeftButton))
    {
        const auto snap = (bool)GetValue(mUI.actionSnapGrid);
        const auto grid_type = (GridDensity)GetValue(mUI.cmbGrid);
        const auto grid_size = static_cast<unsigned>(grid_type);
        const auto& click_point = mickey->pos();

        // if we have a current node see if the mouse click point is in the special
        // areas that are used to select a tool for resizing/rotating the node.
        // the visualization of these is in the editor/gui/drawing.cpp/.h files.
        if (auto* current = GetCurrentNode())
        {
            const auto& entity_klass = current->GetEntityClass();
            if (!entity_klass)
                return;
            const auto& box  = entity_klass->GetBoundingRect();

            const base::Transform model(mState.scene->FindEntityTransform(current));

            const auto hotspot = TestToolHotspot(mUI, mState, model, box, click_point, projection);
            if (hotspot == ToolHotspot::Resize)
                mCurrentTool.reset(new ScaleRenderTreeNodeTool(*mState.scene, current));
            else if (hotspot == ToolHotspot::Rotate)
                mCurrentTool.reset(new RotateRenderTreeNodeTool(*mState.scene, current));
            else if (hotspot == ToolHotspot::Remove)
                mCurrentTool.reset(new MoveRenderTreeNodeTool(*mState.scene, current, snap, grid_size, engine::GameView::AxisAligned));
            else mUI.tree->ClearSelection();
        }

        // pick another node
        if (!GetCurrentNode())
        {
            if (auto* selection = SelectNode(click_point))
            {
                const auto& entity_klass = selection->GetEntityClass();
                if (!entity_klass)
                    return;
                const auto& box  = entity_klass->GetBoundingRect();

                const base::Transform model(mState.scene->FindEntityTransform(selection));

                const auto hotspot = TestToolHotspot(mUI, mState, model, box, click_point, projection);
                if (hotspot == ToolHotspot::Resize)
                    mCurrentTool.reset(new ScaleRenderTreeNodeTool(*mState.scene, selection));
                else if (hotspot == ToolHotspot::Rotate)
                    mCurrentTool.reset(new RotateRenderTreeNodeTool(*mState.scene, selection));
                else if (hotspot == ToolHotspot::Remove)
                    mCurrentTool.reset(new MoveRenderTreeNodeTool(*mState.scene, selection, snap, grid_size, engine::GameView::AxisAligned));

                mUI.tree->SelectItemById(selection->GetId());
            }
        }
    }
    else if (!mCurrentTool && (mickey->button() == Qt::RightButton))
    {
        mCurrentTool.reset(new PerspectiveCorrectCameraTool(mUI, mState));
    }

    if (mCurrentTool)
    {
        if (mCurrentTool->GetToolFunction() == MouseTool::ToolFunctionType::TransformNode &&
            GetCurrentNode()->TestFlag(game::EntityPlacement::Flags::LockedInEditor))
        {
            NOTE("Unlock node to apply node transformations.");
            mCurrentTool.reset();
        } else mCurrentTool->MousePress(mickey);
    }
}
void SceneWidget::MouseRelease(QMouseEvent* event)
{
    if (!mCurrentTool)
        return;

    const auto projection = mState.scene->GetProjection();
    const MouseEvent mickey(event, mUI, mState, projection);

    if (mCurrentTool->MouseRelease(mickey))
    {
        // right click without moving the camera opens the context menu.
        using CameraTool = PerspectiveCorrectCameraTool<State>;
        bool open_context_menu = false;
        if (const auto* camera_tool = dynamic_cast<const CameraTool*>(mCurrentTool.get()))
        {
            if (!camera_tool->DidApplyFunction() && event->button() == Qt::RightButton)
                open_context_menu = true;
        }
        mCurrentTool.reset();
        UncheckPlacementActions();
        DisplayCurrentNodeProperties();
        if (open_context_menu)
            OpenContextMenu(event->pos());
    }
}

void SceneWidget::OpenContextMenu(const QPoint& point)
{
    if (const auto* node = GetCurrentNode())
    {
        const auto& tree = mState.scene->GetRenderTree();
        SetEnabled(mUI.actionNodeBreakLink, tree.GetParent(node) != nullptr);
        SetEnabled(mUI.actionNodeMoveUpLayer, true);
        SetEnabled(mUI.actionNodeMoveDownLayer, true);
        SetEnabled(mUI.actionNodeDuplicate, true);
        SetEnabled(mUI.actionNodeEdit, true);
        SetEnabled(mUI.actionEditEntityClass, true);
        SetEnabled(mUI.actionEntityVarRef, true);
        SetEnabled(mUI.actionNodeCut, true);
        SetEnabled(mUI.actionNodeCopy, true);
        SetEnabled(mUI.actionNodeDelete, true);

        const auto locked = node->TestFlag(game::EntityPlacement::Flags::LockedInEditor);

        GfxMenu menu;
        if (locked)
        {
            menu.AddAction("Unlock", [this]() {
                if (auto* node = GetCurrentNode()) {
                    node->SetFlag(game::EntityPlacement::Flags::LockedInEditor, false);
                    mState.view->Rebuild();
                    DisplayCurrentNodeProperties();
                }
            });
        }
        else
        {
            menu.AddAction("Lock", QIcon("icons:lock.png"), [this]() {
                if (auto* node = GetCurrentNode()) {
                    node->SetFlag(game::EntityPlacement::Flags::LockedInEditor, true);
                    mState.view->Rebuild();
                    DisplayCurrentNodeProperties();
                }
            });
        }
        menu.AddSeparator();
        menu.AddAction(mUI.actionNodeMoveUpLayer);
        menu.AddAction(mUI.actionNodeMoveDownLayer);
        menu.AddAction(mUI.actionEntityVarRef);
        menu.AddAction(mUI.actionNodeBreakLink);
        menu.AddSeparator();
        menu.AddAction(mUI.actionNodeEdit);
        menu.AddAction(mUI.actionEditEntityClass);
        menu.AddSeparator();
        menu.AddAction(mUI.actionNodeDuplicate);
        menu.AddSeparator();
        menu.AddAction(mUI.actionNodeCut);
        menu.AddAction(mUI.actionNodeCopy);
        menu.AddSeparator();
        menu.AddAction(mUI.actionNodeDelete);
        mUI.widget->OpenContextMenu(point, std::move(menu));
        return;
    }

    GfxMenu menu_placement;
    menu_placement.SetText(mEntities->menuAction()->text());
    menu_placement.SetIcon(mEntities->menuAction()->icon());
    menu_placement.SetEnabled(mEntities->isEnabled());
    // "Any Entity" and a separator come first followed by the (possibly long)
    // list of entities which is shown as a scrollable list.
    QList<QAction*> entity_actions;
    bool in_list = false;
    for (auto* action : mEntities->actions())
    {
        if (!in_list && action->isSeparator())
        {
            menu_placement.AddSeparator();
            in_list = true;
        }
        else if (in_list)
            entity_actions.push_back(action);
        else menu_placement.AddAction(action);
    }
    if (!entity_actions.isEmpty())
        menu_placement.AddScrollableActionList(entity_actions, 10);

    GfxMenu menu_variable;
    menu_variable.SetText("Script variable");
    menu_variable.SetIcon(QIcon("icons32:script.png"));
    for (const auto type : magic_enum::enum_values<game::ScriptVar::Type>())
    {
        menu_variable.AddAction(GetScriptVarTypeName(type), GetScriptVarIcon(type), [this, type]() {
            NewScriptVar(type);
        });
    }

    GfxMenu view_menu;
    view_menu.SetText("View");
    view_menu.SetIcon(mHamburger->icon());
    view_menu.AddActions(mHamburger->actions());

    GfxMenu grid_menu;
    grid_menu.SetIcon(QIcon("icons32:guidegrid.png"));
    grid_menu.SetText("Grid");
    grid_menu.AddAction("10x10",   [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid10x10); });
    grid_menu.AddAction("20x20",   [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid20x20); });
    grid_menu.AddAction("50x50",   [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid50x50); });
    grid_menu.AddAction("100x100", [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid100x100); });

    GfxMenu menu;
    menu.AddSubMenu(std::move(menu_placement));
    menu.AddSubMenu(std::move(menu_variable));
    menu.AddSeparator();
    menu.AddAction(mUI.actionNodePaste);
    menu.AddSeparator();
    menu.AddSubMenu(std::move(view_menu));
    menu.AddSeparator();
    menu.AddSubMenu(std::move(grid_menu));
    mUI.widget->OpenContextMenu(point, std::move(menu));
}

void SceneWidget::MouseDoubleClick(QMouseEvent* mickey)
{
    // double-click is preceded by a regular click event and quick
    // googling suggests that there's really no way to filter out
    // single click when trying to react only to double-click other
    // than to set a timer (which adds latency).
    // Going to simply discard any tool selection here on double click.
    mCurrentTool.reset();

    auto scene_node = SelectNode(mickey->pos());
    if (!scene_node)
        return;

    auto entity_klass = scene_node->GetEntityClass();
    if (!entity_klass)
        return;

    DlgEntity dlg(this, mState.workspace, *entity_klass, *scene_node);
    dlg.exec();

    scene_node->ClearStaleScriptValues(*entity_klass);
}

void SceneWidget::MouseWheel(QWheelEvent* wheel)
{
    if (!mCurrentTool)
        return;
    if (auto* place = dynamic_cast<PlaceEntityTool*>(mCurrentTool.get()))
    {
        const QPoint &num_degrees = wheel->angleDelta() / 8;
        const QPoint &num_steps = num_degrees / 15;
        // only consider the wheel scroll steps on the vertical axis.
        // if steps are positive the wheel is scrolled away from the user
        // and if steps are negative the wheel is scrolled towards the user.
        const int num_vertical_steps = num_steps.y();
        for (int i=0; i<std::abs(num_vertical_steps); ++i)
        {
            if (num_vertical_steps > 0)
                place->SelectNextEntity();
            else place->SelectPrevEntity();
        }
    }
}

bool SceneWidget::KeyPress(QKeyEvent* key)
{
    // handle key press events coming from the gfx widget

    if (mCurrentTool && mCurrentTool->KeyPress(key))
        return true;

    switch (key->key())
    {
        case Qt::Key_Delete:
            on_actionNodeDelete_triggered();
            break;
        case Qt::Key_Left:
            TranslateCurrentNode(-20.0f, 0.0f);
            break;
        case Qt::Key_Right:
            TranslateCurrentNode(20.0f, 0.0f);
            break;
        case Qt::Key_Up:
            TranslateCurrentNode(0.0f, -20.0f);
            break;
        case Qt::Key_Down:
            TranslateCurrentNode(0.0f, 20.0f);
            break;
        case Qt::Key_Escape:
            OnEscape();
            break;
        default:
            return false;
    }
    return true;
}

void SceneWidget::DisplayCurrentNodeProperties()
{
    SetValue(mUI.nodeID, QString(""));
    SetValue(mUI.nodeName, QString(""));
    SetValue(mUI.nodeIsVisible, true);
    SetValue(mUI.nodeTranslate, glm::vec2(0.0f, 0.0f));
    SetValue(mUI.nodeScale, glm::vec2(1.0f, 1.0f));
    SetValue(mUI.nodeRotation, 0.0f);
    SetValue(mUI.nodeEntity, -1);
    SetValue(mUI.nodeRenderLayer, 0);
    ClearList(mUI.nodeLink);
    SetValue(mUI.nodeLink, -1);

    SetEnabled(mUI.nodeProperties, false);
    SetEnabled(mUI.nodeTransform, false);

    if (const auto* node = GetCurrentNode())
    {
        const auto locked = node->TestFlag(game::EntityPlacement::Flags::LockedInEditor);
        SetEnabled(mUI.nodeProperties, true);
        SetEnabled(mUI.nodeTransform, !locked);

        const auto& translate = node->GetTranslation();
        const auto& scale = node->GetScale();
        SetValue(mUI.nodeID, node->GetId());
        SetValue(mUI.nodeName, node->GetName());
        SetValue(mUI.nodeEntity, ListItemId(node->GetEntityId()));
        SetValue(mUI.nodeRenderLayer, node->GetRenderLayer());
        SetValue(mUI.nodeIsVisible, node->TestFlag(game::EntityPlacement::Flags::VisibleInGame));
        SetValue(mUI.nodeTranslate, translate);
        SetValue(mUI.nodeScale, scale);
        SetValue(mUI.nodeRotation, qRadiansToDegrees(node->GetRotation()));

        int link_index = -1;
        if (const auto* parent = mState.scene->GetRenderTree().GetParent(node))
        {
            const auto& klass = parent->GetEntityClass();
            if (!klass)
                return;
            for (size_t i=0; i<klass->GetNumNodes(); ++i)
            {
                const auto& tree = klass->GetRenderTree();
                const auto& link = klass->GetNode(i);
                //if (tree.GetParent(&link) == nullptr)
                {
                    const auto name = app::FromUtf8(link.GetName());
                    const auto id   = app::FromUtf8(link.GetId());
                    QSignalBlocker s(mUI.nodeLink);
                    mUI.nodeLink->addItem(name, id);
                    if (link.GetId() == node->GetParentRenderTreeNodeId())
                        link_index = static_cast<int>(i);
                }
            }
            SetValue(mUI.nodeLink, link_index);
            SetEnabled(mUI.nodeLink, true);
        }
        else
        {
            SetEnabled(mUI.nodeLink, false);
        }
    }
}

void SceneWidget::DisplaySceneProperties()
{
    const auto vars = mState.scene->GetNumScriptVars();
    SetEnabled(mUI.btnEditScriptVar, vars > 0);
    SetEnabled(mUI.btnDeleteScriptVar, vars > 0);
    SetValue(mUI.name, mState.scene->GetName());
    SetValue(mUI.ID, mState.scene->GetId());
    SetValue(mUI.cmbScripts, ListItemId(mState.scene->GetScriptFileId()));
    SetValue(mUI.cmbTilemaps, ListItemId(mState.scene->GetTilemapId()));
    SetValue(mUI.cmbSpatialIndex, mState.scene->GetDynamicSpatialIndex());
    SetEnabled(mUI.btnEditScript, mState.scene->HasScriptFile());
    SetEnabled(mUI.btnEditMap, mState.scene->HasTilemap());

    mUI.spinLeftBoundary->ClearValue();
    mUI.spinRightBoundary->ClearValue();
    mUI.spinTopBoundary->ClearValue();
    mUI.spinBottomBoundary->ClearValue();

    const auto index = mState.scene->GetDynamicSpatialIndex();
    if (index == game::SceneClass::SpatialIndex::Disabled)
    {
        SetEnabled(mUI.spQuadMaxItems,  false);
        SetEnabled(mUI.spQuadMaxLevels, false);
        SetEnabled(mUI.spDenseGridCols, false);
        SetEnabled(mUI.spDenseGridRows, false);
    }
    else if (index == game::SceneClass::SpatialIndex::QuadTree)
    {
        SetEnabled(mUI.spQuadMaxItems,  true);
        SetEnabled(mUI.spQuadMaxLevels, true);
        SetEnabled(mUI.spDenseGridCols, false);
        SetEnabled(mUI.spDenseGridRows, false);
    }
    else if (index == game::SceneClass::SpatialIndex::DenseGrid)
    {
        SetEnabled(mUI.spQuadMaxItems,  false);
        SetEnabled(mUI.spQuadMaxLevels, false);
        SetEnabled(mUI.spDenseGridCols, true);
        SetEnabled(mUI.spDenseGridRows, true);
    }

    if (const auto* ptr = mState.scene->GetQuadTreeArgs())
    {
        SetValue(mUI.spQuadMaxLevels, ptr->max_levels);
        SetValue(mUI.spQuadMaxItems,  ptr->max_items);
    }

    if (const auto* ptr = mState.scene->GetDenseGridArgs())
    {
        SetValue(mUI.spDenseGridRows, ptr->num_rows);
        SetValue(mUI.spDenseGridCols, ptr->num_cols);
    }

    if (const auto* ptr = mState.scene->GetLeftBoundary())
    {
        SetValue(mUI.spinLeftBoundary, *ptr);
    }
    if (const auto* ptr = mState.scene->GetRightBoundary())
    {
        SetValue(mUI.spinRightBoundary, *ptr);
    }
    if (const auto* ptr = mState.scene->GetTopBoundary())
    {
        SetValue(mUI.spinTopBoundary, *ptr);
    }
    if (const auto* ptr = mState.scene->GetBottomBoundary())
    {
        SetValue(mUI.spinBottomBoundary, *ptr);
    }

    if (const auto* bloom = mState.scene->GetBloom())
    {
        SetValue(mUI.chkEnableBloom, true);

        SetValue(mUI.bloomThresholdSpin,  bloom->threshold);
        SetValue(mUI.bloomThresholdSlide, bloom->threshold);
        SetValue(mUI.bloomRSpin,          bloom->red);
        SetValue(mUI.bloomRSlide,         bloom->red);
        SetValue(mUI.bloomGSpin,          bloom->green);
        SetValue(mUI.bloomGSlide,         bloom->green);
        SetValue(mUI.bloomBSpin,          bloom->blue);
        SetValue(mUI.bloomBSlide,         bloom->blue);
        SetEnabled(mUI.bloomThresholdSpin,  true);
        SetEnabled(mUI.bloomThresholdSlide, true);
        SetEnabled(mUI.bloomRSpin,          true);
        SetEnabled(mUI.bloomRSlide,         true);
        SetEnabled(mUI.bloomGSpin,          true);
        SetEnabled(mUI.bloomGSlide,         true);
        SetEnabled(mUI.bloomBSpin,          true);
        SetEnabled(mUI.bloomBSlide,         true);
    }
    else
    {
        SetValue(mUI.chkEnableBloom, false);

        SetValue(mUI.bloomThresholdSpin,  mBloom.threshold);
        SetValue(mUI.bloomThresholdSlide, mBloom.threshold);
        SetValue(mUI.bloomRSpin,          mBloom.red);
        SetValue(mUI.bloomRSlide,         mBloom.red);
        SetValue(mUI.bloomGSpin,          mBloom.green);
        SetValue(mUI.bloomGSlide,         mBloom.green);
        SetValue(mUI.bloomBSpin,          mBloom.blue);
        SetValue(mUI.bloomBSlide,         mBloom.blue);
        SetEnabled(mUI.bloomThresholdSpin,  false);
        SetEnabled(mUI.bloomThresholdSlide, false);
        SetEnabled(mUI.bloomRSpin,          false);
        SetEnabled(mUI.bloomRSlide,         false);
        SetEnabled(mUI.bloomGSpin,          false);
        SetEnabled(mUI.bloomGSlide,         false);
        SetEnabled(mUI.bloomBSpin,          false);
        SetEnabled(mUI.bloomBSlide,         false);
    }

    if (const auto* fog = mState.scene->GetFog())
    {
        SetEnabled(mUI.fogColor,      true);
        SetEnabled(mUI.fogStartDepth, true);
        SetEnabled(mUI.fogEndDepth,   true);
        SetEnabled(mUI.fogDensity,    true);
        SetValue(mUI.cmbFogMode, fog->mode);
        SetValue(mUI.fogColor, fog->color);
        SetValue(mUI.fogStartDepth, fog->start_dist);
        SetValue(mUI.fogEndDepth, fog->end_dist);
        SetValue(mUI.fogDensity, fog->density / 5.0f * 100.0f);
    }
    else
    {
        SetEnabled(mUI.fogColor,      false);
        SetEnabled(mUI.fogStartDepth, false);
        SetEnabled(mUI.fogEndDepth,   false);
        SetEnabled(mUI.fogDensity,    false);

    }

    SetValue(mUI.cmbShading, mState.scene->GetShadingMode());
    SetValue(mUI.cmbProjection, mState.scene->GetProjection());
}

void SceneWidget::DisplayCurrentCameraLocation()
{
    // viewport shows the NOT the camera position
    // but the view *transform* which is the *INVERSE* of camera
    SetValue(mUI.translateX, -mState.camera_offset_x);
    SetValue(mUI.translateY, -mState.camera_offset_y);
}

void SceneWidget::UncheckPlacementActions()
{
    mUI.actionNodePlace->setChecked(false);
}

void SceneWidget::TranslateCurrentNode(float dx, float dy)
{
    if (auto* node = GetCurrentNode())
    {
        if (node->TestFlag(game::EntityPlacement::Flags::LockedInEditor))
        {
            NOTE("Unlock node to apply node transformations.");
            return;
        }

        auto pos = node->GetTranslation();
        pos.x += dx;
        pos.y += dy;
        node->SetTranslation(pos);
        SetValue(mUI.nodeTranslate, pos);
    }
}

void SceneWidget::TranslateCamera(float dx, float dy)
{
    mState.camera_offset_x += dx;
    mState.camera_offset_y += dy;
    DisplayCurrentCameraLocation();
}

void SceneWidget::ApplyNodeTransform()
{
    if (auto* node = GetCurrentNode())
    {
        if (node->TestFlag(game::EntityPlacement::Flags::LockedInEditor))
        {
            NOTE("Unlock node to appply node transformations.");
            return;
        }

        node->SetTranslation(GetValue(mUI.nodeTranslate));
        node->SetScale(GetValue(mUI.nodeScale));

        const double rotation = GetValue(mUI.nodeRotation);
        node->SetRotation(qDegreesToRadians(rotation));
    }
}

void SceneWidget::RebuildMenus()
{
    mEntities->clear();

    const auto& entities = mState.workspace->ListUserDefinedEntities();
    if (entities.empty())
    {
        SetEnabled(mEntities, false);
        return;
    }

    auto* action = mEntities->addAction("Any Entity");
    action->setIcon(QIcon("icons:entity.png"));
    action->setShortcut(QKeySequence(Qt::ControlModifier | Qt::Key_A));
    connect(action, &QAction::triggered, this, &SceneWidget::PlaceAnyEntity);
    mEntities->addSeparator();

    for (const auto& resource : entities)
    {
        auto* action = mEntities->addAction(resource.name);
        action->setData(resource.id);
        connect(action, &QAction::triggered, this, &SceneWidget::PlaceNewEntity);
    }
    SetEnabled(mEntities, true);
}

void SceneWidget::RebuildCombos()
{
    SetList(mUI.nodeEntity, mState.workspace->ListUserDefinedEntities());
    SetList(mUI.cmbScripts, mState.workspace->ListUserDefinedScripts());
    SetList(mUI.cmbTilemaps, mState.workspace->ListUserDefinedMaps());
    SetList(mUI.cmbUIOverlay, mState.workspace->ListUserDefinedUIs());
}

void SceneWidget::UpdateResourceReferences()
{
    for (size_t i=0; i<mState.scene->GetNumNodes(); ++i)
    {
        auto& node = mState.scene->GetPlacement(i);
        auto klass = mState.workspace->FindEntityClassById(node.GetEntityId());
        if (!klass)
        {
            WARN("Scene node refers to an entity that is no longer available. [node='%1']", node.GetName());
            node.ResetEntity();
            node.ResetEntityParams();
            continue;
        }
        // clear any script value that is no longer part of the entity class.
        node.ClearStaleScriptValues(*klass);
        // resolve the runtime entity klass object reference.
        node.SetEntity(klass);
    }
    mState.renderer.ClearPaintState();

    if (mState.scene->HasScriptFile())
    {
        const auto& scriptId = mState.scene->GetScriptFileId();
        if (!mState.workspace->IsValidScript(scriptId))
        {
            WARN("Scene script is no longer available. [script='%1']", scriptId);
            mState.scene->ResetScriptFile();
            SetEnabled(mUI.btnEditScript, false);
        }
    }
    if (mState.scene->HasTilemap())
    {
        const auto& mapId = mState.scene->GetTilemapId();
        if (!mState.workspace->IsValidTilemap(mapId))
        {
            WARN("Scene tilemap is no longer available. [map='%1']", mapId);
            mState.scene->ResetTilemap();
            SetEnabled(mUI.btnEditMap, false);
        }
    }

    if (!mUIOverlayState.id.empty())
    {
        if (!mState.workspace->IsValidUI(mUIOverlayState.id))
        {
            WARN("UI for scene overlay is no longer available. [id='%1']", mUIOverlayState.id);
            mUIOverlayState.ui.reset();
            mUIOverlayState.id.clear();
            SetValue(mUI.cmbUIOverlay, -1);
        }
    }
}

void SceneWidget::SetSpatialIndexParams()
{
    mState.scene->SetDynamicSpatialIndex(GetValue(mUI.cmbSpatialIndex));

    if (const auto* ptr = mState.scene->GetQuadTreeArgs())
    {
        auto args = *ptr;
        args.max_levels = GetValue(mUI.spQuadMaxLevels);
        args.max_items  = GetValue(mUI.spQuadMaxItems);
        mState.scene->SetDynamicSpatialIndexArgs(args);
    }
    if (const auto* ptr = mState.scene->GetDenseGridArgs())
    {
        auto args = *ptr;
        args.num_cols = GetValue(mUI.spDenseGridCols);
        args.num_rows = GetValue(mUI.spDenseGridRows);
        mState.scene->SetDynamicSpatialIndexArgs(args);
    }
}

void SceneWidget::SetSceneBoundary()
{
    mState.scene->ResetLeftBoundary();
    mState.scene->ResetRightBoundary();
    mState.scene->ResetTopBoundary();
    mState.scene->ResetBottomBoundary();

    if (const auto& left = mUI.spinLeftBoundary->GetValue())
        mState.scene->SetLeftBoundary(left.value());
    if (const auto& right = mUI.spinRightBoundary->GetValue())
        mState.scene->SetRightBoundary(right.value());
    if (const auto& top = mUI.spinTopBoundary->GetValue())
        mState.scene->SetTopBoundary(top.value());
    if (const auto& bottom = mUI.spinBottomBoundary->GetValue())
        mState.scene->SetBottomBoundary(bottom.value());
}

void SceneWidget::SetSceneFog()
{
    if (!mState.scene->GetFog())
    {
        game::SceneClass::BasicFogParams fog;
        fog.color = game::Color::DarkGray;
        mState.scene->SetFog(fog);
    }
    const float density = GetValue(mUI.fogDensity);

    auto* fog = mState.scene->GetFog();
    fog->mode = GetValue(mUI.cmbFogMode);
    fog->color = GetValue(mUI.fogColor);
    fog->end_dist = GetValue(mUI.fogEndDepth);
    fog->start_dist = GetValue(mUI.fogStartDepth);
    fog->density = density / 100.0f * 5.0f;
    DisplaySceneProperties();
}

void SceneWidget::FindNode(const game::EntityPlacement* node)
{
    const auto& entity_klass = node->GetEntityClass();
    if (!entity_klass)
        return;

    // camera x, y is in the view plane space
    // the goal here is to find camera x,y such that the center of the
    // entity node maps to the center of the window.

    // game plane -> window coord
    // window coord -> view plane

    const auto cam_temp = glm::vec2 {
        mState.camera_offset_x, mState.camera_offset_y
    };

    mState.camera_offset_x = 0;
    mState.camera_offset_y = 0;

    const auto& node_world_pos = mState.scene->MapCoordsFromNodeBox({0.0f, 0.0f}, node);
    const auto node_window_pos = MapWorldCoordinateToWindow(mUI, mState, node_world_pos, mState.scene->GetProjection());
    const auto node_view_pos = MapWindowCoordinateToViewPlane(mUI, mState, node_window_pos).ToVec2();

    mState.camera_offset_x = cam_temp.x;
    mState.camera_offset_y = cam_temp.y;
    mAnimator.Jump(mUI, mState, node_view_pos);
}

game::EntityPlacement* SceneWidget::SelectNode(const QPoint& click_point)
{
    const auto scene_projection = mState.scene->GetProjection();
    const glm::vec2 world_pos = MapWindowCoordinateToWorld(mUI, mState, click_point, scene_projection);

    std::vector<game::EntityPlacement*> hit_nodes;
    std::vector<glm::vec2> hit_positions;
    mState.scene->CoarseHitTest(world_pos, &hit_nodes, &hit_positions);
    if (hit_nodes.empty())
        return nullptr;

    // per pixel selection based on the idea that we re-render the
    // objects returned by the coarse hit test with different colors
    // and then read back the color of the pixel under the click point
    // and see which object/node the color maps back to.
    class DrawHook : public engine::SceneClassDrawHook
    {
    public:
        explicit DrawHook(const std::vector<game::EntityPlacement*>& hits) : mHits(hits)
        {
            for (unsigned i=0; i<hits.size(); ++i)
            {
                const unsigned rgb = i * 100 + 100;
                const unsigned r = (rgb >> 16) & 0xff;
                const unsigned g = (rgb >> 8)  & 0xff;
                const unsigned b = (rgb >> 0)  & 0xff;
                mColors.emplace_back(gfx::Color4f(r, g, b, 0xff));
            }
        }
        bool FilterEntity(const game::EntityPlacement& placement) override
        {
            // filter out nodes that are currently not visible.
            // probably don't want to select any of those.
            if (!placement.TestFlag(game::EntityPlacement::Flags::VisibleInEditor))
                return false;
            else if (placement.IsBroken())
                return false;

            for (const auto* n : mHits)
                if (n == &placement) return true;
            return false;
        }
        void BeginDrawEntity(const game::EntityPlacement& placement) override
        {
            for (size_t i=0; i<mHits.size(); ++i)
            {
                if (mHits[i] == &placement)
                {
                    mColorIndex = i;
                    return;
                }
            }
        }
        bool InspectPacket(const game::EntityPlacement& placement, engine::DrawPacket& draw) override
        {
            ASSERT(mColorIndex < mColors.size());
            draw.material = gfx::CreateMaterialInstance(gfx::CreateMaterialClassFromColor(mColors[mColorIndex]));
            return true;
        }

    private:
        const std::vector<game::EntityPlacement*>& mHits;
        std::vector<gfx::Color4f> mColors;
        std::size_t mColorIndex = 0;
    };

    auto* device = mUI.widget->GetDevice();

    const auto zoom   = (float)GetValue(mUI.zoom);
    const auto xs     = (float)GetValue(mUI.scaleX);
    const auto ys     = (float)GetValue(mUI.scaleY);
    const auto width  = mUI.widget->width();
    const auto height = mUI.widget->height();

    engine::Renderer::Camera camera;
    camera.position.x = mState.camera_offset_x;
    camera.position.y = mState.camera_offset_y;
    camera.rotation   = GetValue(mUI.rotation);
    camera.scale.x    = xs * zoom;
    camera.scale.y    = ys * zoom;
    camera.viewport   = game::FRect(-width*0.5f, -height*0.5f, width, height);
    mState.renderer.SetCamera(camera);

    engine::Renderer::Surface surface;
    surface.viewport = gfx::IRect(0, 0, width, height);
    surface.size     = gfx::USize(width, height);
    mState.renderer.SetSurface(surface);

    mState.renderer.SetLowLevelRendererHook(nullptr);
    mState.renderer.SetPacketFilter(nullptr);
    mState.renderer.SetProjection(scene_projection);

    DrawHook hook(hit_nodes);
    mState.renderer.CreateFrame(*mState.scene, nullptr, &hook);
    mState.renderer.DrawFrame(*device);

    {
        // for debugging.
        //auto bitmap = device.ReadColorBuffer(mUI.widget->width(), mUI.widget->height());
        //gfx::WritePNG(bitmap, "/tmp/click-test-debug.png");
    }

    const auto surface_width  = mUI.widget->width();
    const auto surface_height = mUI.widget->height();
    const auto& bitmap = device->ReadColorBuffer(click_point.x(), surface_height - click_point.y(), 1, 1);
    const auto& pixel  = bitmap.GetPixel(0, 0);
    for (unsigned i=0; i<hit_nodes.size(); ++i)
    {
        const unsigned rgb = i * 100 + 100;
        const unsigned r = (rgb >> 16) & 0xff;
        const unsigned g = (rgb >> 8) & 0xff;
        const unsigned b = (rgb >> 0) & 0xff;
        if ((pixel.r == r) && (pixel.g == g) && (pixel.b == b))
        {
            return hit_nodes[i];
        }
    }

    // // select the top most node.
    auto* hit = hit_nodes[0];
    auto  pos = hit_positions[0];
    int layer = hit->GetRenderLayer();
    for (size_t i=1; i<hit_nodes.size(); ++i)
    {
        if (hit_nodes[i]->TestFlag(game::EntityPlacement::Flags::VisibleInEditor) &&
            hit_nodes[i]->GetRenderLayer() >= layer)
        {
            hit = hit_nodes[i];
            pos = hit_positions[i];
            layer = hit->GetRenderLayer();
        }
    }
    if (!hit->TestFlag(game::EntityPlacement::Flags::VisibleInEditor))
        return nullptr;
    return hit;
}

game::EntityPlacement* SceneWidget::GetCurrentNode()
{
    TreeWidget::TreeItem* item = mUI.tree->GetSelectedItem();
    if (item == nullptr)
        return nullptr;
    else if (!item->GetUserData())
        return nullptr;
    return static_cast<game::EntityPlacement*>(item->GetUserData());
}

const game::EntityPlacement* SceneWidget::GetCurrentNode() const
{
    const TreeWidget::TreeItem* item = mUI.tree->GetSelectedItem();
    if (item == nullptr)
        return nullptr;
    else if (!item->GetUserData())
        return nullptr;
    return static_cast<const game::EntityPlacement*>(item->GetUserData());
}

void SceneWidget::PrintMousePos(gfx::Painter& painter) const
{
    // where's the mouse in the widget
    const auto& mickey = mUI.widget->mapFromGlobal(QCursor::pos());
    // can't use underMouse here because of the way the gfx widget
    // is constructed i.e. QWindow and Widget as container
    if (mickey.x() < 0 || mickey.y() < 0 ||
        mickey.x() > mUI.widget->width() || mickey.y() > mUI.widget->height())
        return;

    const auto width = mUI.widget->width();
    const auto height = mUI.widget->height();

    const auto perspective = mState.scene->GetProjection();
    const auto projection  = engine::Projection::Orthographic;
    const glm::mat4& view_to_clip  = gui::CreateProjectionMatrix(mUI, projection);
    const glm::mat4& world_to_view = gui::CreateViewMatrix(mUI, mState, perspective);

    const auto& world_pos = engine::MapFromWindowToWorldPlane(view_to_clip,
                                                              world_to_view,
                                                              glm::vec2{mickey.x(), mickey.y()},
                                                              glm::vec2{width, height});
    if (const auto* selected = GetCurrentNode())
    {
        const auto& model_to_world = mState.scene->FindEntityTransform(selected);
        const auto& world_to_model = glm::inverse(model_to_world);
        const auto& local_pos = world_to_model * world_pos;
        char hallelujah[128] = {};
        std::snprintf(hallelujah, sizeof(hallelujah),
                      "W: %.2f, %.2f  L: %.2f, %.2f",
                      world_pos.x, world_pos.y, local_pos.x, local_pos.y);
        ShowMessage(hallelujah, painter);
    }
    else
    {
        char hallelujah[128] = {};
        std::snprintf(hallelujah, sizeof(hallelujah), "W: %.2f, %.2f", world_pos.x, world_pos.y);
        ShowMessage(hallelujah, painter);
    }
}

QString GenerateSceneScriptSource(QString scene)
{
    scene = app::GenerateScriptVarName(scene);

    QString source(R"(
-- Scene '%1' script.
-- This script will be called for every instance of '%1' during gameplay.
-- You're free to delete functions you don't need.

-- Called when the scene begins play.
-- Map may be nil if the scene has no map set.
function BeginPlay(%1, map)
end

-- Called when the scene ends play.
-- Map may be nil if the scene has no map set.
function EndPlay(%1, map)
end

-- Called when a new entity has been spawned in the scene.
-- This function will be called before entity BeginPlay.
function SpawnEntity(%1, map, entity)
end

-- Called when an entity has been killed from the scene.
-- This function will be called before entity EndPlay.
function KillEntity(%1, map, entity)
end

-- Called on every low frequency game tick.
function Tick(%1, game_time, dt)
end

-- Called on every iteration of game loop.
function Update(%1, game_time, dt)
end

-- Physics collision callback on contact begin.
-- This is called when an entity node begins contact with another
-- entity node in the scene.
function OnBeginContact(%1, entity, entity_node, other, other_node)
end

-- Physics collision callback on end contact.
-- This is called when an entity node ends contact with another
-- entity node in the scene.
function OnEndContact(%1, entity, entity_node, other, other_node)
end

-- Called on keyboard key down events.
function OnKeyDown(%1, symbol, modifier_bits)
end

-- Called on keyboard key up events.
function OnKeyUp(%1, symbol, modifier_bits)
end

-- Called on mouse button press events.
function OnMousePress(%1, mouse)
end

-- Called on mouse button release events.
function OnMouseRelease(%1, mouse)
end

-- Called on mouse move events.
function OnMouseMove(%1, mouse)
end

-- Called on game events.
function OnGameEvent(%1, event)
end

-- Called on entity timer events.
function OnEntityTimer(%1, entity, timer, jitter)
end

-- Called on posted entity events.
function OnEntityEvent(%1, entity, event)
end

-- Called on UI open event.
function OnUIOpen(%1, ui)
end

-- Called on UI close event.
function OnUIClose(%1, ui, result)
end

--Called on UI action event.
function OnUIAction(%1, ui, action)
end
    )");

    return source.replace("%1", scene);
}

} // bui
