// Copyright (C) 2020-2025 Sami Väisänen
// Copyright (C) 2020-2025 Ensisoft http://www.ensisoft.com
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

#include "polygonwidget.h"

#include "warnpush.h"
#  include <QMessageBox>
#  include <QAbstractTableModel>
#  include <base64/base64.h>
#include "warnpop.h"

#include <cmath>
#include <algorithm>

#include "base/math.h"
#include "base/geometry.h"
#include "base/utility.h"
#include "data/json.h"
#include "engine/camera.h"
#include "graphics/device_algo.h"
#include "graphics/framebuffer.h"
#include "graphics/material.h"
#include "graphics/material_class.h"
#include "graphics/material_instance.h"
#include "graphics/drawable.h"
#include "graphics/drawing.h"
#include "graphics/transform.h"
#include "graphics/painter.h"
#include "graphics/paint_context.h"
#include "graphics/utility.h"
#include "graphics/linebatch.h"
#include "graphics/simple_shape.h"
#include "graphics/shader_programs.h"
#include "graphics/polygon_mesh.h"
#include "graphics/guidegrid.h"
#include "graphics/texture.h"
#include "graphics/device.h"
#include "graphics/vertex_algo.h"
#include "graphics/triangle_iterator.h"
#include "graphics/debug_drawable.h"
#include "editor/app/eventlog.h"
#include "editor/app/format.h"
#include "editor/app/resource-uri.h"
#include "editor/gui/polygonwidget.h"
#include "editor/gui/utility.h"
#include "editor/gui/settings.h"
#include "editor/gui/dlgtextedit.h"
#include "editor/gui/drawing.h"
#include "editor/gui/gfxmenu.h"

namespace {

constexpr auto Margin = 20; // pixels

QPoint ClosestPoint(const QPoint& point, const QPoint& a, const QPoint& b)
{
    const auto distance_to_a = math::Distance(point, a);
    const auto distance_to_b = math::Distance(point, b);
    if (distance_to_a <= distance_to_b)
        return a;
    return b;
}

template<typename VertexType>
std::vector<VertexType> MakeVerts2D(const std::vector<QPoint>& points, float width, float height)
{
    std::vector<VertexType> vertices;
    for (const auto& p : points)
    {
        VertexType vertex;
        vertex.aPosition.x = p.x() / width;
        vertex.aPosition.y = p.y() / height * -1.0;
        vertex.aTexCoord.x = p.x() / width;
        vertex.aTexCoord.y = p.y() / height;
        vertices.push_back(vertex);
    }
    return vertices;
}

bool IsPerceptualMeshType(gui::ShapeWidget::MeshType type)
{
    using MeshType = gui::ShapeWidget::MeshType;
    return type == MeshType::Dimetric2DRenderMesh ||
           type == MeshType::Isometric2DRenderMesh ||
           type == MeshType::Oblique60Deg2DRenderMesh;
}

// The icons for the "orient normal" menu items show the on-screen direction of the
// vector in the axonometric (dimetric/isometric) views. Other mesh types don't have icons (yet).
QIcon GetOrientNormalIcon(gui::ShapeWidget::MeshType type, const QString& axis)
{
    using MeshType = gui::ShapeWidget::MeshType;
    if (type != MeshType::Dimetric2DRenderMesh && type != MeshType::Isometric2DRenderMesh)
        return QIcon();
    return QIcon(QString("icons:orient_normal_%1.png").arg(axis));
}

engine::GameView GetPerceptualGameView(gui::ShapeWidget::MeshType type)
{
    using MeshType = gui::ShapeWidget::MeshType;
    if (type == MeshType::Dimetric2DRenderMesh)
        return engine::GameView::EnumValue::Dimetric;
    else if (type == MeshType::Isometric2DRenderMesh)
        return engine::GameView::EnumValue::Isometric;
    else if (type == MeshType::Oblique60Deg2DRenderMesh)
        return engine::GameView::EnumValue::Oblique60;
    BUG("Mesh type doesn't have a game view.");
    return engine::GameView::EnumValue::AxisAligned;
}

bool FindAxonometricTextureSize(const gfx::Material& material, gfx::Device& device,
    unsigned* texture_width, unsigned* texture_height)
{
    const auto* material_class = material.GetClass();
    if (!material_class)
        return false;

    if (material_class->GetNumTextureMaps() != 1)
        return false;

    const auto* texture_map = material_class->GetTextureMap(0);
    if (texture_map->GetNumTextures() != 1)
        return false;

    const auto* tile_texture_src = texture_map->GetTextureSource(0);
    const auto& tile_texture_gpu_id = tile_texture_src->GetGpuId();
    const auto* dimetric_tile_texture = device.FindTexture(tile_texture_gpu_id);
    if (!dimetric_tile_texture)
        return false;

    const auto whole_texture_width = dimetric_tile_texture->GetWidth();
    const auto whole_texture_height = dimetric_tile_texture->GetHeight();

    const auto& tile_rect = texture_map->GetTextureRect(0);
    *texture_width = tile_rect.GetWidth() * whole_texture_width;
    *texture_height = tile_rect.GetHeight() * whole_texture_height;
    return true;
}

gfx::Texture* RenderDimetricGuide(const std::string& gpu_id, gfx::Device& device,
    unsigned texture_width, unsigned texture_height)
{
    // expect the texture height to be an even multiple of the texture width.
    // the base case for isometric tiles is that tiles have a regular size
    // such as 64x64 px, but it's possible to have tiles that have tall objects
    // such as "walls", "trees" etc and the rendered image is then taller
    // for example 256x512 px.
    if (texture_height % texture_width)
        return nullptr;

    auto* texture = device.FindTexture(gpu_id);
    if (!texture)
    {
        texture = device.MakeTexture(gpu_id);
        texture->SetName("Dimetric Guide");
    }
    if (texture->GetWidth() != texture_width || texture->GetHeight() != texture_height)
        texture->Allocate(texture_width, texture_height, gfx::Texture::Format::sRGBA);

    auto* fbo = device.FindFramebuffer("PolygonWidgetFBO");
    if (!fbo)
    {
        fbo = device.MakeFramebuffer("PolygonWidgetFBO");
        gfx::Framebuffer::Config conf;
        conf.width  = 0; // irrelevant since using texture target
        conf.height = 0; // irrelevant since using texture target.
        conf.format = gfx::Framebuffer::Format::ColorRGBA8;
        conf.msaa   = gfx::Framebuffer::MSAA::Enabled;
        fbo->SetConfig(conf);
    }
    fbo->SetColorTarget(texture);
    device.ClearColor(gfx::Color::Transparent, fbo);

    gfx::Painter tile_painter;
    tile_painter.SetFramebuffer(fbo);
    tile_painter.SetDevice(&device);
    tile_painter.SetSurfaceSize(texture_width, texture_height);
    tile_painter.SetPixelRatio({1.0f, 1.0f});
    if (texture_height > texture_width)
    {
        tile_painter.SetViewport(0, static_cast<int>(texture_height) - static_cast<int>(texture_width),
                                 texture_width, texture_width);
        tile_painter.SetProjectionMatrix(engine::CreateProjectionMatrix(engine::Projection::Orthographic, texture_width, texture_width));
    }
    else
    {
        tile_painter.SetViewport(0, 0, texture_width, texture_height);
        tile_painter.SetProjectionMatrix(engine::CreateProjectionMatrix(engine::Projection::Orthographic, texture_width, texture_height));
    }
    tile_painter.SetViewMatrix(engine::CreateModelViewMatrix(engine::GameView::Dimetric, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f));

    // solve the size of the tile based on the Pythagoras theorem
    // a² + b² = c²
    // we know that the tile is a square so each side is equal length
    // thus we have
    //      2a² = c²
    //       a² = c² / 2
    // sqrt(a²) = sqrt(c²)/sqrt(2)
    //        a = c/sqrt(2.0)
    //
    // we can figure out the hypotenuse for this equation by projecting
    // a point from our scene space visible edge to the tile plane and
    // doubling that distance.

    const auto scene_edge_point = static_cast<float>(texture_width) / 2.0f;
    const auto tile_edge_point = engine::MapFromViewPlaneToGamePlane(glm::vec4 { scene_edge_point, 0.0f, 0.0f, 0.0f}, engine::GameView::Dimetric);
    const auto tile_hypotenuse = glm::length(tile_edge_point) * 2.0f;
    const auto tile_size= tile_hypotenuse / std::sqrt(2.0);

    gfx::Transform tile;
    tile.Scale(tile_size, tile_size);
    tile.MoveTo(0.0f, 0.0f);
    tile_painter.Draw(gfx::Rectangle(gfx::Rectangle::Style::Solid), tile, gfx::CreateMaterialFromImage(res::Checkerboard));

    gfx::Texture* result = nullptr;
    fbo->Resolve(&result);

    gfx::algo::FlipTexture("PolygonWidgetGpuId", result, &device, gfx::algo::FlipDirection::Horizontal);

    result->GenerateMips();
    return result;
}

} // namespace

namespace gui
{

std::string TranslateEnum(ShapeWidget::MeshType type)
{
    if (type == ShapeWidget::MeshType::Simple2DRenderMesh)
        return "2D Render Mesh";
    else if (type == ShapeWidget::MeshType::Simple2DShardEffectMesh)
        return "2D Shard Effect Mesh";
    else if (type == ShapeWidget::MeshType::Dimetric2DRenderMesh)
        return "2.5D Dimetric Render Mesh";
    else if (type == ShapeWidget::MeshType::Isometric2DRenderMesh)
        return "2.5D Isometric Render Mesh";
    else if (type == ShapeWidget::MeshType::Oblique60Deg2DRenderMesh)
        return "2.5D Oblique 60° Render Mesh";
    else BUG("Unhandled translation");
    return "???";
}

class ShapeWidget::VertexDataTable : public QAbstractTableModel {
public:
    explicit VertexDataTable(gfx::tool::IPolygonBuilder& builder, gfx::PolygonMeshClass& polygon)
      : mBuilder(builder), mPolygon(polygon)
    {}
    Qt::ItemFlags flags(const QModelIndex& index) const override
    {
        const auto row = static_cast<unsigned>(index.row());
        const auto col = static_cast<unsigned>(index.column());

        if (col == 0)
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled;

        const auto attribute_column = col - 1;
        const auto& field = headerData(attribute_column, Qt::Orientation::Horizontal, Qt::DisplayRole);
        if (field.toString() == "aShardIndex")
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled;

        return Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable;
    }

    static bool SetVertexData(const gfx::VertexLayout& layout,
                       const gfx::VertexLayout::Attribute& attribute,
                       const QVariant& variant,
                       void* vertex, unsigned vector_index)
    {
        using DataType = gfx::VertexLayout::Attribute::DataType;

        if (attribute.num_vector_components == 1)
        {
            ASSERT(attribute.type == DataType::UnsignedInt);
            // todo:
        }
        else if (attribute.num_vector_components == 2)
        {
            ASSERT(attribute.type == DataType::Float);

            bool success = false;
            const float value = variant.toFloat(&success);
            if (!success)
                return false;

            auto* vec2 = gfx::VertexLayout::GetVertexAttributePtr<gfx::Vec2>(attribute, vertex);
            if (vector_index == 0)
                vec2->x = value;
            else if (vector_index == 1)
                vec2->y = value;
            else BUG("Vector index out of bounds.");
            return true;
        }
        else if (attribute.num_vector_components == 3)
        {
            ASSERT(attribute.type == DataType::Float);

            bool success = false;
            const float value = variant.toFloat(&success);
            if (!success)
                return false;

            auto* vec3 = gfx::VertexLayout::GetVertexAttributePtr<gfx::Vec3>(attribute, vertex);
            if (vector_index == 0)
                vec3->x = value;
            else if (vector_index == 1)
                vec3->y = value;
            else if (vector_index == 2)
            {
                if (attribute.name == "aLocalOffset" || attribute.name == "aWorldNormal")
                    vec3->z = value * -1.0f;
                else vec3->z = value;
            }
            else BUG("Vector index out of bounds.");
            return true;
        }
        else if (attribute.num_vector_components == 4)
        {
            ASSERT(attribute.type == DataType::Float);

            bool success = false;
            const float value = variant.toFloat(&success);
            if (!success)
                return false;

            auto* vec4 = gfx::VertexLayout::GetVertexAttributePtr<gfx::Vec4>(attribute, vertex);
            if (vector_index == 0)
                vec4->x = value;
            else if (vector_index == 1)
                vec4->y = value;
            else if (vector_index == 2)
                vec4->z = value;
            else if (vector_index == 3)
                vec4->w = value;
            else BUG("Vector index out of bounds.");
            return true;
        }
        else BUG("Unhandled number of vector components.");
        return false;
    }

    bool setData(const QModelIndex& index, const QVariant& variant, int role) override
    {
        const auto row = static_cast<unsigned>(index.row());
        const auto col = static_cast<unsigned>(index.column());

        if (col == 0)
            return false;

        const auto attribute_column = col - 1;

        const auto* layout = mPolygon.GetVertexLayout();
        if (!layout)
            return false;

        if (mBuilder.TestVertexFlag(row, gfx::VertexFlags::Locked))
        {
            NOTE("Unlock vertex to modify data.");
            return false;
        }

        void* vertex = mBuilder.GetVertexPtr(row);

        unsigned count = 0;
        for (const auto& attr : layout->attributes)
        {
            for (unsigned i=0; i<attr.num_vector_components; ++i)
            {
                if (count == attribute_column)
                {
                    if (SetVertexData(*layout, attr, variant, vertex, i))
                    {
                        emit dataChanged(this->index(row, 0), this->index(row, 4));
                        return true;
                    }
                    return false;
                }
                ++count;
            }
        }
        return false;
    }

    static QVariant GetVertexData(const gfx::VertexLayout& layout,
                                  const gfx::VertexLayout::Attribute& attribute, const void* vertex,
                                  unsigned vector_index)
    {
        using DataType = gfx::VertexLayout::Attribute::DataType;

        if (attribute.num_vector_components == 1)
        {
            ASSERT(attribute.type == DataType::UnsignedInt);
            const auto* value = gfx::VertexLayout::GetVertexAttributePtr<uint32_t>(attribute, vertex);
            return QString::number(*value);
        }
        else if (attribute.num_vector_components == 2)
        {
            ASSERT(attribute.type == DataType::Float);
            const auto* vec2 = gfx::VertexLayout::GetVertexAttributePtr<gfx::Vec2>(attribute, vertex);
            if (vector_index == 0)
                return QString::number(vec2->x, 'f', 2);
            else if (vector_index == 1)
                return QString::number(vec2->y, 'f', 2);
            else BUG("Vector index out of bounds.");
        }
        else if (attribute.num_vector_components == 3)
        {
            ASSERT(attribute.type == DataType::Float);
            const auto* vec3 = gfx::VertexLayout::GetVertexAttributePtr<gfx::Vec3>(attribute, vertex);
            if (vector_index == 0)
                return QString::number(vec3->x, 'f', 2);
            else if (vector_index == 1)
                return QString::number(vec3->y, 'f', 2);
            else if (vector_index == 2)
            {
                if (attribute.name == "aLocalOffset" || attribute.name == "aWorldNormal")
                    return QString::number(vec3->z * -1.0f, 'f', 2);
                return QString::number(vec3->z, 'f', 2);
            }
            else BUG("Vector index out of bounds.");
        }
        else if (attribute.num_vector_components == 4)
        {
            ASSERT(attribute.type == DataType::Float);
            const auto* vec4 = gfx::VertexLayout::GetVertexAttributePtr<gfx::Vec4>(attribute, vertex);
            if (vector_index == 0)
                return QString::number(vec4->x, 'f', 2);
            else if (vector_index == 1)
                return QString::number(vec4->y, 'f', 2);
            else if (vector_index == 2)
                return QString::number(vec4->z, 'f', 2);
            else if  (vector_index == 3)
                return QString::number(vec4->w, 'f', 2);
            else BUG("Vector index out of bounds.");
        }
        else BUG("Unhandled number of vector components.");
        return {};
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (role != Qt::DisplayRole)
            return {};

        const auto row = static_cast<unsigned>(index.row());
        const auto col = static_cast<unsigned>(index.column());
        if (col == 0)
        {
            QString bit_string;
            bit_string += "       "; // 7 spaces for 7 bits

            if (mBuilder.TestVertexFlag(row, gfx::VertexFlags::Locked))
                return bit_string += "L";
            else bit_string += "-";

            return bit_string;
        }

        const auto attribute_column = col - 1;

        const auto* layout = mPolygon.GetVertexLayout();
        if (layout == nullptr)
            return {};

        const void* vertex = mBuilder.GetVertexPtr(row);

        unsigned count = 0;
        for (const auto& attr : layout->attributes)
        {
            for (unsigned i=0; i<attr.num_vector_components; ++i)
            {
                if (count == attribute_column)
                    return GetVertexData(*layout, attr, vertex, i);
                ++count;
            }
        }
        return {};
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if ((role != Qt::DisplayRole) || (orientation != Qt::Horizontal))
            return {};

        if (section == 0)
            return "Flags";

        const auto attribute_column = --section;

        const auto* layout = mPolygon.GetVertexLayout();
        if (layout == nullptr)
            return {};

        static const char* vector_suffix[] = {
            "X", "Y", "Z", "W"
        };
        unsigned index = 0;

        for (const auto& attr : layout->attributes)
        {
            if (attr.num_vector_components == 1)
            {
                if (index == attribute_column)
                    return app::FromLatin(attr.name);
                ++index;
            }
            else
            {
                for (unsigned i=0; i<attr.num_vector_components; ++i)
                {
                    if (index == attribute_column)
                        return app::FromLatin(attr.name + " " + vector_suffix[i]);
                    ++index;
                }
            }
        }
        return {};
    }
    int rowCount(const QModelIndex&) const override
    {
        return static_cast<int>(mBuilder.GetVertexCount());
    }
    int columnCount(const QModelIndex&) const override
    {
        unsigned count = 0;

        const auto* layout = mPolygon.GetVertexLayout();
        if (!layout)
            return 0;

        for (const auto& attr : layout->attributes)
        {
            count += attr.num_vector_components;
        }
        return static_cast<int>(count) + 1; // +1 for flags
    }

    void RefreshVertex(size_t vertex_index)
    {
        const auto row = static_cast<int>(vertex_index);
        emit dataChanged(this->index(row, 0), this->index(row, 4));
    }

    template<typename VertexType>
    void UpdateVertex(const VertexType& vertex, size_t vertex_index)
    {
        const auto row = static_cast<int>(vertex_index);

        const auto* layout = mPolygon.GetVertexLayout();
        ASSERT(*layout == gfx::GetVertexLayout<VertexType>());

        mBuilder.UpdateVertex(&vertex, vertex_index);

        emit dataChanged(this->index(row, 0), this->index(row, 4));
    }

    template<typename VertexType>
    void InsertVertex(const VertexType& vertex, size_t vertex_index, size_t cmd_index)
    {
        const auto first_index = static_cast<int>(vertex_index);
        const auto last_index = static_cast<int>(vertex_index);

        const auto* layout = mPolygon.GetVertexLayout();
        ASSERT(*layout == gfx::GetVertexLayout<VertexType>());

        beginInsertRows(QModelIndex(), first_index, last_index);
        mBuilder.InsertVertex(&vertex, cmd_index, vertex_index);
        endInsertRows();
    }

    template<typename VertexType>
    void AddVertices(const std::vector<VertexType>& vertices)
    {
        const auto first_index = mBuilder.GetVertexCount();
        const auto last_index = first_index + vertices.size() - 1;

        const auto* layout = mPolygon.GetVertexLayout();
        ASSERT(*layout == gfx::GetVertexLayout<VertexType>());

        beginInsertRows(QModelIndex(),
            static_cast<int>(first_index), static_cast<int>(last_index));

        for (const auto& vertex : vertices)
        {
            mBuilder.AppendVertex(&vertex);
        }

        endInsertRows();
    }
    void EraseVertex(size_t index)
    {
        beginRemoveRows(QModelIndex(), static_cast<int>(index), static_cast<int>(index));
        mBuilder.EraseVertex(index);
        endRemoveRows();
    }
    void EraseSurface(size_t index)
    {
        const auto cmd = mBuilder.GetDrawCommand(index);
        const auto vertex_start_index = cmd.offset;
        const auto vertex_end_index = cmd.offset + cmd.count - 1;
        beginRemoveRows(QModelIndex(), static_cast<int>(vertex_start_index), static_cast<int>(vertex_end_index));
        mBuilder.EraseCommand(index);
        endRemoveRows();
    }

    void Reset()
    {
        beginResetModel();
        endResetModel();
    }

    void ClearAndReset()
    {
        beginResetModel();
        mBuilder.ClearVertices();
        mBuilder.ClearDrawCommands();
        endResetModel();
    }
private:
    gfx::tool::IPolygonBuilder& mBuilder;
    gfx::PolygonMeshClass& mPolygon;
};

class ShapeWidget::MouseTool
{
public:
    struct ViewState {
        GridDensity grid = GridDensity::Grid10x10;
        bool snap_to_grid = false;
        bool snap_to_vertex = false;
        float width  = 0;
        float height = 0;
    };

    virtual ~MouseTool() = default;
    virtual void MousePress(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view)  {}
    virtual void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) {}
    virtual bool MouseRelease(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) { return true; }
    virtual void CompleteTool(const ViewState& view) {};
    virtual void DrawTool(gfx::Painter& painter, const ViewState& view) const {}
    virtual void DrawHelp(gfx::Painter& painter) const {};
    virtual void PrintHelp(std::vector<std::string>& msgs) const {};
    virtual void Update(float dt) {};
    // Returns true if the tool handled the key.
    virtual bool KeyPress(int key) { return false; }
    // Get the position that the tool is currently working on (the vertex being moved or
    // the point being placed) in the pixels of the main edit view. Used for the zoom view.
    virtual std::optional<glm::vec2> GetZoomFocus(const ViewState& view) const { return std::nullopt; }

    // Helpers for the axonometric tile space tools.
    // Clamp a point to the tile box.
    static glm::vec3 Clamp(const glm::vec3& value)
    {
        return glm::vec3 { math::clamp(0.0f, 1.0f, value.x),
                           math::clamp(0.0f, 1.0f, value.y),
                           math::clamp(-2.0f, 0.0f, value.z) };
    }
    static glm::vec2 Project(const AxonometricProjectionData& projection, const glm::vec3& point)
    {
        return projection.origin + point.x * projection.ex + point.y * projection.ey + point.z * projection.ez;
    }
    // map a pixel to a point in the tile XY plane at the given height.
    static glm::vec2 UnprojectToPlane(const AxonometricProjectionData& projection, const glm::vec2& pixel, float z)
    {
        const auto d = pixel - projection.origin - z * projection.ez;
        const auto det = projection.ex.x * projection.ey.y - projection.ex.y * projection.ey.x;
        if (std::abs(det) < 1e-6f)
            return glm::vec2 {0.0f, 0.0f};
        return glm::vec2 { (d.x * projection.ey.y - d.y * projection.ey.x) / det,
                           (d.y * projection.ex.x - d.x * projection.ex.y) / det };
    }
    // Compute the 2D position (as stored in the vertex aPosition) from the 3D tile coordinate.
    static glm::vec2 ProjectToVertexPosition(const AxonometricProjectionData& projection, const glm::vec3& point, const ViewState& view)
    {
        const auto pixel = Project(projection, point);
        return glm::vec2 { pixel.x / view.width, -pixel.y / view.height };
    }
};

class ShapeWidget::MoveAxonometricLightTool : public MouseTool {
public:
    explicit MoveAxonometricLightTool(State& state)
        : mState(state)
    {}
    void MousePress(const QMouseEvent *mickey, const QPoint &pos, const ViewState &view) override
    {
        mHeightMapping = MapToTileHeight(ToVec2(pos));
    }
    void MouseMove(const QMouseEvent *mickey, const QPoint &pos, const ViewState &view) override
    {
        if (mickey->modifiers() & Qt::ShiftModifier)
        {
            const auto height = MapToTileHeight(ToVec2(pos));
            const auto height_delta = height - mHeightMapping;
            mState.axonometric_light_position.z += height_delta;
            if (mState.axonometric_light_position.z > 0.0f)
                mState.axonometric_light_position.z = 0.0f;
            if (mState.axonometric_light_position.z < -2.0f)
                mState.axonometric_light_position.z = -2.0f;
            mHeightMapping = height;
        }
        else
        {
            const auto tile_position = MapToTileBase(ToVec2(pos));
            mState.axonometric_light_position.x = tile_position.x;
            mState.axonometric_light_position.y = tile_position.y;
        }
    }
    void DrawTool(gfx::Painter& painter, const ViewState& view) const override
    {
        const auto& data = mState.axonometric_light_pixel_data.value();
        gfx::DebugDrawLine(painter, data.tile_point_top_pixel_position,
            data.tile_point_right_pixel_position, gfx::Color::Red, 2.0f);
        gfx::DebugDrawLine(painter, data.tile_point_top_pixel_position,
            data.tile_point_left_pixel_position, gfx::Color::Green, 2.0f);
    }
    void PrintHelp(std::vector<std::string>& msg) const override
    {
        msg.emplace_back("Drag to move light in the X,Y plane. Press 'Shift' to adjust height.");
        msg.emplace_back("Or use mouse wheel and 'x', 'y' and 'z' keys to adjust light x,y,z coordinate.");
    }
private:
    float MapToTileHeight(const glm::vec2& screen_pos) const
    {
        const auto& value = mState.axonometric_light_pixel_data.value();
        const auto vertical_height = value.tile_point_top_floor_pixel_position.y() -
                value.tile_point_top_up_pixel_position.y();
        const auto ypos = screen_pos.y - value.tile_point_top_up_pixel_position.y();

        return (ypos / vertical_height) * 2.0;
    }

    glm::vec2 MapToTileBase(const glm::vec2& screen_pos) const
    {
        // essentially we take our screen space edge vectors and
        // create a 2x2 matrix M(which is invertible, determinant is not zero)
        // and multiply the screen space position (relative to the
        // tile origin) by the inverse of M
        const auto& data = mState.axonometric_light_pixel_data.value();

        // Screen-space positions of three tile corners
        const glm::vec2 P00 = data.tile_point_top_pixel_position;   // tile (0,0)
        const glm::vec2 P10 = data.tile_point_right_pixel_position; // tile (1,0)
        const glm::vec2 P01 = data.tile_point_left_pixel_position;  // tile (0,1)

        // Edge vectors in screen space
        const glm::vec2 E1 = P10 - P00; // direction of tile's +x axis
        const glm::vec2 E2 = P01 - P00; // direction of tile's +y axis

        // Components
        const float e1x = E1.x;
        const float e1y = E1.y;
        const float e2x = E2.x;
        const float e2y = E2.y;

        // screen point
        const auto P = screen_pos;
        const glm::vec2 d = P - P00;
        float dx = d.x;
        float dy = d.y;

        // Determinant is the signed area of the parallelogram spanned by E1 and E2
        // det = 0 → the vectors are collinear → the tile has no area → no unique solution
        // |det| large → well-conditioned (good numerics)
        // Sign just tells you orientation (clockwise vs counter-clockwise)
        const float det = e1x * e2y - e1y * e2x;

        const float x = (dx * e2y - dy * e2x) / det;
        const float y = (dy * e1x - dx * e1y) / det;
        return glm::vec2 {
            math::clamp(0.0f, 1.0f, x),
            math::clamp(0.0f, 1.0f, y)
        };
    }

private:
    State& mState;
private:
    float mHeightMapping = 0.0f;
};

template<typename VertexType>
class ShapeWidget::MoveVertex2DTool : public MouseTool {
public:
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    explicit MoveVertex2DTool(State& state, size_t vertex_index)
      : mState(state)
      , mVertexIndex(vertex_index)
    {}
    void MousePress(const QMouseEvent* mickey, const QPoint& pos, const ViewState&) override
    {
        mCurrentPoint = pos;
    }
    void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        if (builder->TestVertexFlag(mVertexIndex, gfx::VertexFlags::Locked))
        {
            NOTE("Unlock vertex to move vertex.");
            return;
        }

        const auto ctrl = mickey->modifiers() & Qt::ControlModifier;
        const auto shift = mickey->modifiers() & Qt::ShiftModifier;

        bool snap_to_grid = view.snap_to_grid;
        bool snap_to_vertex = view.snap_to_vertex;
        if (ctrl)
            snap_to_grid = !snap_to_grid;
        if (shift)
            snap_to_vertex = !snap_to_vertex;

        auto vertex = builder->GetVertex(mVertexIndex);

        auto SetMotionDelta = [&vertex, &pos, this, &view]() {
            const auto dx = static_cast<float>(mCurrentPoint.x() - pos.x());
            const auto dy = static_cast<float>(mCurrentPoint.y() - pos.y());
            vertex.aPosition.x -= (dx / view.width);
            vertex.aPosition.y += (dy / view.height);
            mCurrentPoint = pos;
        };
        auto SetSnapPoint = [&vertex, this, &view](const QPoint& point) {
            const float x = static_cast<float>(point.x());
            const float y = static_cast<float>(point.y());
            vertex.aPosition.x = x / view.width;
            vertex.aPosition.y = y / -view.height;
            mCurrentPoint = point;
        };

        if (snap_to_grid && snap_to_vertex)
        {
            const auto vertex_snap_point = SnapToVertex(pos, view);
            const auto grid_snap_point = SnapToGrid(pos, view);
            if (grid_snap_point && vertex_snap_point)
            {
                const auto closest_snap_point = ClosestPoint(pos, grid_snap_point.value(), vertex_snap_point.value());
                SetSnapPoint(closest_snap_point);
            }
            else if (grid_snap_point)
            {
                SetSnapPoint(grid_snap_point.value());
            }
            else if (vertex_snap_point)
            {
                SetSnapPoint(vertex_snap_point.value());
            }
            else
            {
                SetMotionDelta();
            }
        }
        else if (snap_to_grid)
        {
            if (const auto grid_snap_point = SnapToGrid(pos, view))
            {
                SetSnapPoint(grid_snap_point.value());
            }
            else
            {
                SetMotionDelta();
            }
        }
        else if (snap_to_vertex)
        {
            if (const auto vertex_snap_point = SnapToVertex(pos, view))
            {
                SetSnapPoint(vertex_snap_point.value());
            }
            else
            {
                SetMotionDelta();
            }
        }
        else
        {
            SetMotionDelta();
        }
        vertex.aTexCoord.x =  vertex.aPosition.x;
        vertex.aTexCoord.y = -vertex.aPosition.y;
        mState.table->UpdateVertex(vertex, mVertexIndex);
    }
    bool MouseRelease(const QMouseEvent *mickey, const QPoint &pos, const ViewState &view) override
    {
        return true;
    }
    std::optional<glm::vec2> GetZoomFocus(const ViewState& view) const override
    {
        const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
        const auto& vertex = builder->GetVertex(mVertexIndex);
        return glm::vec2 { vertex.aPosition.x * view.width, -vertex.aPosition.y * view.height };
    }
    void PrintHelp(std::vector<std::string>& msg) const override
    {
        msg.emplace_back("Drag to move vertex in the 2D render plane. Press 'Ctrl' to toggle grid snap.");
    }
    void Update(float dt) override
    {
        const auto accumulation = 3.0f * dt;
        mState.vertex_alpha -= accumulation;
        if (mState.vertex_alpha < 0.2f)
            mState.vertex_alpha = 0.2f;
    }
private:
    std::optional<QPoint> SnapToVertex(const QPoint& pos, const ViewState& view) const noexcept
    {
        const auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        const auto vertex_count = builder->GetVertexCount();
        if (!vertex_count)
            return std::nullopt;

        auto distance_threshold = 10.0f;

        constexpr size_t invalid_index = 0xffffffff;
        const auto draw_cmd_index = builder->FindDrawCommand(mVertexIndex);

        size_t index = invalid_index;
        for (size_t i=0; i<vertex_count; ++i)
        {
            // never consider snapping vertex to itself.
            if (i == mVertexIndex)
                continue;
            // never consider snapping the vertex to other vertices
            // in the same surface, i.e. to any vertex that is in the same
            // draw command
            const auto cmd_index = builder->FindDrawCommand(i);
            if (cmd_index == draw_cmd_index)
                continue;

            const auto& vertex = builder->GetVertex(i);
            const auto vertex_xpos = vertex.aPosition.x * view.width;
            const auto vertex_ypos = vertex.aPosition.y * view.height * -1.0f;
            const auto distance_to_point = math::Distance(pos, QPoint(vertex_xpos, vertex_ypos));
            if (distance_to_point < distance_threshold)
            {
                index = i;
                distance_threshold = distance_to_point;
            }
        }
        if (index == invalid_index)
            return std::nullopt;

        const auto& vertex = builder->GetVertex(index);
        const auto xpos = vertex.aPosition.x * view.width;
        const auto ypos = vertex.aPosition.y * view.height * -1.0f;
        return QPoint(xpos, ypos);
    }

    std::optional<QPoint> SnapToGrid(const QPoint& pos, const ViewState& view) const noexcept
    {
        const auto num_cells = static_cast<float>(view.grid);
        const auto cell_width = view.width / num_cells;
        const auto cell_height = view.height / num_cells;
        const auto x = std::round(pos.x() / cell_width) * cell_width;
        const auto y = std::round(pos.y() / cell_height) * cell_height;

        const QPoint snap_point(x, y);
        if (math::DistanceIsLessOrEqual(snap_point, pos, 10.0f))
            return snap_point;

        return std::nullopt;
    }
private:
    ShapeWidget::State& mState;
    QPoint mCurrentPoint;
    const size_t mVertexIndex;
};

template<typename VertexType>
class ShapeWidget::MoveSurface2DTool : public MouseTool {
public:
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    explicit MoveSurface2DTool(State& state, size_t cmd_index)
        : mState(state)
        , mCmdIndex(cmd_index)
    {}
    void MousePress(const QMouseEvent* mickey, const QPoint& pos, const ViewState&) override
    {
        mCurrentPoint = pos;
    }
    void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());

        const auto& cmd = builder->GetDrawCommand(mCmdIndex);

        const auto dx = static_cast<float>(mCurrentPoint.x() - pos.x());
        const auto dy = static_cast<float>(mCurrentPoint.y() - pos.y());
        const auto ddx = dx / view.width;
        const auto ddy = dy / view.height;

        mCurrentPoint = pos;

        for (size_t i=0; i<cmd.count; ++i)
        {
            const auto vertex_index = cmd.offset + i;
            if (builder->TestVertexFlag(vertex_index, gfx::VertexFlags::Locked))
                continue;

            auto vertex = builder->GetVertex(vertex_index);
            vertex.aPosition.x -= ddx;
            vertex.aPosition.y += ddy;
            if (vertex.aPosition.x > 1.0f || vertex.aPosition.x < 0.0f)
                return;
            if (vertex.aPosition.y < -1.0f || vertex.aPosition.y > 0.0f)
                return;
        }

        for (size_t i=0; i<cmd.count; ++i)
        {
            const auto vertex_index = cmd.offset + i;
            if (builder->TestVertexFlag(vertex_index, gfx::VertexFlags::Locked))
                continue;

            auto vertex = builder->GetVertex(vertex_index);
            vertex.aPosition.x -= ddx;
            vertex.aPosition.y += ddy;
            vertex.aTexCoord.x =  vertex.aPosition.x;
            vertex.aTexCoord.y = -vertex.aPosition.y;
            mState.table->UpdateVertex(vertex, vertex_index);
        }
    }
    bool MouseRelease(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        return true;
    }
    void Update(float dt) override
    {
        const auto accumulation = 3.0f * dt;
        mState.vertex_alpha -= accumulation;
        if (mState.vertex_alpha < 0.2f)
            mState.vertex_alpha = 0.2f;
    }
private:
    ShapeWidget::State& mState;
    const size_t mCmdIndex = 0;
    QPoint mCurrentPoint;
};

template<typename VertexType>
class ShapeWidget::MapAxonometric25DVertexTool : public MouseTool {
public:
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    // Move the vertex in the 3D tile space. The 2D position of the vertex
    // is always the projection of the 3D coordinate.
    MapAxonometric25DVertexTool(State& state, size_t vertex_index)
        : mState(state)
        , mVertexIndex(vertex_index)
    {}
    void MousePress(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();
        const auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        const auto& vertex = builder->GetVertex(mVertexIndex);
        const auto point = glm::vec3 { vertex.aLocalOffset.x, vertex.aLocalOffset.y, vertex.aLocalOffset.z };
        // keep the grip offset so that the vertex doesn't jump under the cursor.
        mGrip = Project(projection, point) - ToVec2(pos);
        mLastPixel = ToVec2(pos);
    }

    void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();

        auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        if (builder->TestVertexFlag(mVertexIndex, gfx::VertexFlags::Locked))
        {
            NOTE("Unlock vertex to move vertex.");
            return;
        }

        auto vertex = builder->GetVertex(mVertexIndex);
        auto point = glm::vec3 { vertex.aLocalOffset.x, vertex.aLocalOffset.y, vertex.aLocalOffset.z };

        const auto pixel = ToVec2(pos);
        if (mickey->modifiers() & Qt::ShiftModifier)
        {
            if (std::abs(projection.ez.y) > 1e-6f)
                point.z += (pixel.y - mLastPixel.y) / projection.ez.y;
        }
        else
        {
            const auto xy = UnprojectToPlane(projection, pixel + mGrip, point.z);
            point.x = xy.x;
            point.y = xy.y;
        }
        mLastPixel = pixel;
        point = Clamp(point);

        vertex.aLocalOffset.x = point.x;
        vertex.aLocalOffset.y = point.y;
        vertex.aLocalOffset.z = point.z;

        const auto position = ProjectToVertexPosition(projection, point, view);
        vertex.aPosition.x = position.x;
        vertex.aPosition.y = position.y;
        vertex.aTexCoord.x =  position.x;
        vertex.aTexCoord.y = -position.y;
        mState.table->UpdateVertex(vertex, mVertexIndex);
    }

    bool MouseRelease(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        return true;
    }
    void DrawTool(gfx::Painter& painter, const ViewState& view) const override
    {
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();
        const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
        const auto& vertex = builder->GetVertex(mVertexIndex);
        // the Z axis indicator through the vertex from the tile floor to the top.
        gfx::DebugDrawLine(painter,
            ToGfx(Project(projection, glm::vec3 { vertex.aLocalOffset.x, vertex.aLocalOffset.y,  0.0f })),
            ToGfx(Project(projection, glm::vec3 { vertex.aLocalOffset.x, vertex.aLocalOffset.y, -2.0f })),
            gfx::Color::Blue, 2.0f);
    }
    std::optional<glm::vec2> GetZoomFocus(const ViewState& view) const override
    {
        const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
        const auto& vertex = builder->GetVertex(mVertexIndex);
        return glm::vec2 { vertex.aPosition.x * view.width, -vertex.aPosition.y * view.height };
    }
    void PrintHelp(std::vector<std::string>& msg) const override
    {
        msg.push_back("Drag to move the vertex in the X,Y plane. Press 'Shift' to adjust the height (Z).");
    }
    void Update(float dt) override
    {
        const auto accumulation = 3.0f * dt;
        mState.vertex_alpha -= accumulation;
        if (mState.vertex_alpha < 0.2f)
            mState.vertex_alpha = 0.2f;
    }
private:
    ShapeWidget::State& mState;
    const size_t mVertexIndex = 0;
    glm::vec2 mGrip = {0.0f, 0.0f};
    glm::vec2 mLastPixel = {0.0f, 0.0f};
};

class ShapeWidget::MoveSurface3DTool : public MouseTool {
public:
    using BuilderType = gfx::tool::PolygonBuilder<gfx::Perceptual3DVertex>;

    MoveSurface3DTool(State& state, size_t cmd_index)
        : mState(state)
        , mCmdIndex(cmd_index)
    {}
    void MousePress(const QMouseEvent* mickey, const QPoint& pos, const ViewState&) override
    {
        mLastPixel = glm::vec2 { pos.x(), pos.y() };
    }
    void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();
        const auto pixel = glm::vec2 { pos.x(), pos.y() };
        // the projection is affine, the same pixel delta is the same XY delta at any height.
        const auto delta = UnprojectToPlane(projection, pixel, 0.0f) - UnprojectToPlane(projection, mLastPixel, 0.0f);
        mLastPixel = pixel;

        auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        const auto& cmd = builder->GetDrawCommand(mCmdIndex);

        // don't move the surface outside the tile box.
        for (size_t i=0; i<cmd.count; ++i)
        {
            const auto index = cmd.offset + i;
            if (builder->TestVertexFlag(index, gfx::VertexFlags::Locked))
                continue;
            const auto& vertex = builder->GetVertex(index);
            const auto x = vertex.aLocalOffset.x + delta.x;
            const auto y = vertex.aLocalOffset.y + delta.y;
            if (x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f)
                return;
        }
        for (size_t i=0; i<cmd.count; ++i)
        {
            const auto index = cmd.offset + i;
            if (builder->TestVertexFlag(index, gfx::VertexFlags::Locked))
                continue;
            auto vertex = builder->GetVertex(index);
            vertex.aLocalOffset.x += delta.x;
            vertex.aLocalOffset.y += delta.y;
            const auto position = ProjectToVertexPosition(projection,
                glm::vec3 { vertex.aLocalOffset.x, vertex.aLocalOffset.y, vertex.aLocalOffset.z }, view);
            vertex.aPosition.x = position.x;
            vertex.aPosition.y = position.y;
            vertex.aTexCoord.x =  position.x;
            vertex.aTexCoord.y = -position.y;
            mState.table->UpdateVertex(vertex, index);
        }
    }
    bool MouseRelease(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        return true;
    }
    void PrintHelp(std::vector<std::string>& msg) const override
    {
        msg.emplace_back("Drag to move the surface in the X,Y plane.");
    }
    void Update(float dt) override
    {
        mState.vertex_alpha -= 3.0f * dt;
        if (mState.vertex_alpha < 0.2f)
            mState.vertex_alpha = 0.2f;
    }
private:
    ShapeWidget::State& mState;
    const size_t mCmdIndex = 0;
    glm::vec2 mLastPixel = {0.0f, 0.0f};
};

template<typename VertexType>
class ShapeWidget::AddVertex2DTriangleTool : public MouseTool {
public:
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;
    using TriangleMode = ShapeWidget::TriangleMode;

    explicit AddVertex2DTriangleTool(State& state, TriangleMode mode)
        : mMode(mode)
        , mState(state)
    {
        mState.vertex_alpha = 0.2f;
    }
    void CompleteTool(const ViewState& view) override
    {
        auto vertices = MakeVerts2D<VertexType>(mPoints, view.width, view.height);

        // the points that were snapped to an existing vertex are exactly on
        // top of that vertex. Copy the data from the vertex so that this holds
        // true also for the 3D data (when it exists) and not just for the 2D position.
        for (size_t i=0; i<vertices.size(); ++i)
        {
            if (!mSnapSources[i].has_value())
                continue;
            const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
            const auto& other = builder->GetVertex(mSnapSources[i].value());
            auto& vertex = vertices[i];
            vertex.aPosition = other.aPosition;
            vertex.aTexCoord.x =  vertex.aPosition.x;
            vertex.aTexCoord.y = -vertex.aPosition.y;
            if constexpr (std::is_same<VertexType, gfx::Perceptual3DVertex>::value)
            {
                vertex.aLocalOffset = other.aLocalOffset;
            }
        }
        mSnapSources.clear();

        if constexpr (std::is_same<VertexType, gfx::ShardVertex2D>::value)
        {
            const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
            const auto vertex_count = builder->GetVertexCount();

            if (vertex_count)
            {
                uint32_t shard_index = 0;
                for (size_t i=0; i<builder->GetVertexCount(); ++i)
                {
                    const auto& shard_vertex = builder->GetVertex(i);
                    shard_index = std::max(shard_index, shard_vertex.aShardIndex);
                }
                for (auto& v : vertices)
                {
                    v.aShardIndex = shard_index + 1;
                }
            }
        }

        gfx::Geometry::DrawCommand cmd;
        cmd.type   = GetTriangleMode();
        cmd.count  = mPoints.size();
        cmd.offset = mState.builder->GetVertexCount();

        mState.table->AddVertices(std::move(vertices));
        mState.builder->AddDrawCommand(cmd);
        mPoints.clear();
    }

    void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState&) override
    {
        mCurrentPoint = pos;
    }
    bool MouseRelease(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        const auto ctrl = mickey->modifiers() & Qt::ControlModifier;
        const auto shift = mickey->modifiers() & Qt::ShiftModifier;

        bool snap_to_grid = view.snap_to_grid;
        bool snap_to_vertex = view.snap_to_vertex;
        if (ctrl)
            snap_to_grid = !snap_to_grid;
        if (shift)
            snap_to_vertex = !snap_to_vertex;

        // the point to add and the existing vertex (if any) that the point snapped to.
        QPoint point = pos;
        std::optional<size_t> snap_source;

        if (snap_to_grid && snap_to_vertex)
        {
            const auto grid_snap_point = SnapToGrid(pos, view);
            const auto vertex_snap = FindVertexSnap(pos, view);
            if (grid_snap_point && vertex_snap)
            {
                point = ClosestPoint(pos, grid_snap_point.value(), vertex_snap->point);
                if (point == vertex_snap->point)
                    snap_source = vertex_snap->index;
            }
            else if (grid_snap_point)
            {
                point = grid_snap_point.value();
            }
            else if (vertex_snap)
            {
                point = vertex_snap->point;
                snap_source = vertex_snap->index;
            }
        }
        else if (snap_to_grid)
        {
            point = SnapToGrid(pos, view).value_or(pos);
        }
        else if (snap_to_vertex)
        {
            if (const auto vertex_snap = FindVertexSnap(pos, view))
            {
                point = vertex_snap->point;
                snap_source = vertex_snap->index;
            }
        }
        mPoints.push_back(point);
        mSnapSources.push_back(snap_source);

        return false;
    }
    void DrawTool(gfx::Painter& painter, const ViewState& view) const override
    {
        if (!mPoints.empty())
        {
            const QPoint& a = mPoints.back();
            const QPoint& b = mCurrentPoint;
            gfx::DebugDrawLine(painter, ToGfx(a), ToGfx(b), gfx::Color::HotPink, 2.0f);
        }

        std::vector<QPoint> points = mPoints;
        points.push_back(mCurrentPoint);

        gfx::Transform  transform;
        transform.Resize(view.width, view.height);

        gfx::Geometry::DrawCommand cmd;
        cmd.type   = GetTriangleMode();
        cmd.offset = 0;
        cmd.count  = points.size();

        BuilderType builder;
        builder.AddVertices(MakeVerts2D<VertexType>(points, view.width, view.height));
        builder.AddDrawCommand(cmd);

        gfx::PolygonMeshClass current(mState.polygon->GetId() + "_2");
        builder.BuildPoly(current);
        current.SetStatic(false);
        current.SetDoubleSided(mState.builder->IsDoubleSided());

        const auto alpha = 0.87f;
        static gfx::MaterialClass color(gfx::MaterialClass::Type::Color);
        color.SetUniform<gfx::kBaseColor>(gfx::Color4f(gfx::Color::LightGray, alpha));
        color.SetSurfaceType(gfx::MaterialClass::SurfaceType::Transparent);

        gfx::Painter::MinimalDrawState state;
        state.line_width = 1.0f;
        state.culling = gfx::Painter::Culling::Back;
        if (current.IsDoubleSided())
            state.culling = gfx::Painter::Culling::None;

        painter.Draw(gfx::PolygonMeshInstance(current), transform,
            gfx::MaterialInstance(color), state);
    }

    void PrintHelp(std::vector<std::string>& msg) const override
    {
        if (mPoints.empty())
            msg.emplace_back("Click to place first vertex.");
        else msg.emplace_back("Move mouse and click to place a vertex.");
    }
private:
    std::optional<QPoint> SnapToGrid(const QPoint& pos, const ViewState& view) const
    {
        const auto num_cells = static_cast<float>(view.grid);
        const auto cell_width = view.width / num_cells;
        const auto cell_height = view.height / num_cells;
        const auto x = std::round(pos.x() / cell_width) * cell_width;
        const auto y = std::round(pos.y() / cell_height) * cell_height;

        const QPoint snap_point(x, y);
        if (math::DistanceIsLessOrEqual(snap_point, pos, 10.0f))
            return snap_point;

        return std::nullopt;
    }
    struct VertexSnap {
        // the snap point in pixels
        QPoint point;
        // index of the existing vertex that the point snapped to.
        size_t index = 0;
    };
    std::optional<VertexSnap> FindVertexSnap(const QPoint& pos, const ViewState& view) const
    {
        const auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        const auto vertex_count = builder->GetVertexCount();
        if (!vertex_count)
            return std::nullopt;

        auto distance_threshold = 10.0f;

        constexpr size_t invalid_index = 0xffffffff;

        size_t index = invalid_index;
        for (size_t i=0; i<vertex_count; ++i)
        {
            const auto& vertex = builder->GetVertex(i);
            const auto vertex_xpos = vertex.aPosition.x * view.width;
            const auto vertex_ypos = vertex.aPosition.y * view.height * -1.0f;
            const auto distance_to_point = math::Distance(pos, QPoint(vertex_xpos, vertex_ypos));
            if (distance_to_point < distance_threshold)
            {
                index = i;
                distance_threshold = distance_to_point;
            }
        }
        if (index == invalid_index)
            return std::nullopt;

        const auto& vertex = builder->GetVertex(index);
        const auto xpos = vertex.aPosition.x * view.width;
        const auto ypos = vertex.aPosition.y * view.height * -1.0f;
        return VertexSnap { QPoint(xpos, ypos), index };
    }

    gfx::Geometry::DrawType GetTriangleMode() const
    {
        if (mMode == TriangleMode::TriangleFan)
            return gfx::Geometry::DrawType::TriangleFan;
        else if (mMode == TriangleMode::TriangleStrip)
            return gfx::Geometry::DrawType::TriangleStrip;
        BUG("Bug on triangle mode.");
    }
private:
    const TriangleMode mMode;
    ShapeWidget::State& mState;
    std::vector<QPoint> mPoints;
    // for each point the existing vertex that the point was snapped to (if any)
    std::vector<std::optional<size_t>> mSnapSources;
    QPoint mCurrentPoint;
};

// Create a new surface by placing points in the perceptual 3D (tile) space.
// The mouse moves the point on the XY plane (at the current height) and
// holding shift changes the height (Z). The 2D position of each point is the
// 3D position projected to the 2D plane so the 2D and 3D data always match.
// When the tool is completed the points are triangulated into a single surface.
class ShapeWidget::AddSurface3DTool : public MouseTool {
public:
    using VertexType = gfx::Perceptual3DVertex;
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    explicit AddSurface3DTool(State& state)
        : mState(state)
    {
        mState.vertex_alpha = 0.2f;
    }

    bool KeyPress(int key) override
    {
        int axis = -1;
        if (key == Qt::Key_X)
            axis = 0;
        else if (key == Qt::Key_Y)
            axis = 1;
        else if (key == Qt::Key_Z)
            axis = 2;
        if (axis == -1)
            return false;
        // the locked axis keeps the value that it has at the time of locking.
        mLocked[axis] = !mLocked[axis];
        return true;
    }

    void MouseMove(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();
        const auto pixel = ToVec2(pos);

        if (!AnyAxisLocked() && (mickey->modifiers() & Qt::ShiftModifier))
        {
            // adjust the height. The point follows the mouse vertically.
            if (mHaveHover && std::abs(projection.ez.y) > 0.001f)
                mRaw.z += (pixel.y - mLastPixel.y) / projection.ez.y;
        }
        else
        {
            mRaw = SolveForPixel(pixel, mRaw);
        }
        mRaw = Clamp(mRaw);
        mLastPixel = pixel;
        mHaveHover = true;

        // the hover position moves smoothly. The snapping only applies to the points that are set.
        mCurrent = mRaw;
    }

    bool MouseRelease(const QMouseEvent* mickey, const QPoint& pos, const ViewState& view) override
    {
        if (mickey->button() != Qt::LeftButton || !mHaveHover)
            return false;
        const auto point = SnapPoint(mCurrent, view);
        // ignore a click on the previous point.
        if (!mPoints.empty() && mPoints.back() == point)
            return false;
        mPoints.push_back(point);
        return false;
    }

    void CompleteTool(const ViewState& view) override
    {
        if (mPoints.empty())
            return;
        if (mPoints.size() < 3)
        {
            NOTE("A surface needs at least 3 points.");
            return;
        }
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();

        // the 2D positions are the projected 3D positions. Position is in the normalized
        // space where Y grows up.
        std::vector<glm::vec2> positions;
        for (const auto& point : mPoints)
        {
            const auto pixel = Project(projection, point);
            positions.push_back(glm::vec2 { pixel.x / view.width, -pixel.y / view.height });
        }

        // triangulate in the 2D space. The triangles are counter-clockwise
        // which is what the renderer expects.
        std::vector<uint32_t> indices;
        if (!base::TriangulatePolygon(positions, indices))
        {
            NOTE("Failed to triangulate the surface. Check that the points form a simple polygon in order.");
            return;
        }

        // compute the surface normal from the triangles. (the tile space is uniformly scaled
        // so the normal can be computed from the normalized coordinates.)
        glm::vec3 normal(0.0f);
        for (size_t i=0; i<indices.size(); i+=3)
        {
            const auto& p0 = mPoints[indices[i+0]];
            const auto& p1 = mPoints[indices[i+1]];
            const auto& p2 = mPoints[indices[i+2]];
            normal += glm::cross(p1 - p0, p2 - p0);
        }
        if (glm::length(normal) < 1e-6f)
        {
            NOTE("The surface has no area in the 3D space.");
            return;
        }
        normal = glm::normalize(normal);
        // the surface that is visible faces the viewer.
        if (glm::dot(normal, projection.toward_viewer) < 0.0f)
            normal = -normal;

        // warn about non-planar surfaces.
        for (const auto& point : mPoints)
        {
            if (std::abs(glm::dot(point - mPoints[0], normal)) > 0.01f)
            {
                NOTE("The surface points are not on the same plane. The surface normal is an average.");
                break;
            }
        }

        std::vector<VertexType> vertices;
        for (const auto index : indices)
        {
            VertexType vertex;
            vertex.aPosition     = gfx::ToVec(positions[index]);
            vertex.aTexCoord     = gfx::ToVec(positions[index].x, -positions[index].y);
            vertex.aLocalOffset  = gfx::ToVec(mPoints[index]);
            vertex.aWorldNormal  = gfx::ToVec(normal);
            vertices.push_back(vertex);
        }

        gfx::Geometry::DrawCommand cmd;
        cmd.type   = gfx::Geometry::DrawType::Triangles;
        cmd.count  = vertices.size();
        cmd.offset = mState.builder->GetVertexCount();

        mState.table->AddVertices(std::move(vertices));
        mState.builder->AddDrawCommand(cmd);
        mPoints.clear();
    }

    void DrawTool(gfx::Painter& painter, const ViewState& view) const override
    {
        if (!mState.axonometric_projection)
            return;
        const auto& projection = mState.axonometric_projection.value();

        auto DrawPoint = [&painter](const glm::vec2& pixel, gfx::Color color) {
            gfx::Transform model;
            model.Resize(15.0f, 15.0f);
            model.MoveTo(pixel.x, pixel.y);
            model.Translate(-7.5f, -7.5f);
            painter.Draw(gfx::Circle(), model, gfx::CreateMaterialFromColor(color));
        };

        // the outline of the surface so far.
        for (size_t i=0; i<mPoints.size(); ++i)
        {
            const auto pixel = Project(projection, mPoints[i]);
            if (i > 0)
                gfx::DebugDrawLine(painter, ToGfx(Project(projection, mPoints[i-1])), ToGfx(pixel), gfx::Color::Green, 2.0f);
            DrawPoint(pixel, gfx::Color::HotPink);
        }
        if (!mHaveHover)
            return;

        const auto hover = Project(projection, mCurrent);
        if (!mPoints.empty())
        {
            gfx::DebugDrawLine(painter, ToGfx(Project(projection, mPoints.back())), ToGfx(hover), gfx::Color::Green, 1.0f);
            if (mPoints.size() > 1)
                gfx::DebugDrawLine(painter, ToGfx(hover), ToGfx(Project(projection, mPoints.front())), gfx::Color::DarkGreen, 1.0f);
        }
        // guide lines along the X, Y and Z axis through the hover point.
        // (same as in the vertex mapping tool). A locked axis is drawn with a different color.
        const auto ColorOf = [this](int axis, gfx::Color color) {
            return mLocked[axis] ? gfx::Color::Gold : color;
        };
        const auto WidthOf = [this](int axis) { return mLocked[axis] ? 4.0f : 2.0f; };
        gfx::DebugDrawLine(painter, ToGfx(Project(projection, glm::vec3 { 0.0f, mCurrent.y, mCurrent.z })),
                           ToGfx(Project(projection, glm::vec3 { 1.0f, mCurrent.y, mCurrent.z })), ColorOf(0, gfx::Color::Red), WidthOf(0));
        gfx::DebugDrawLine(painter, ToGfx(Project(projection, glm::vec3 { mCurrent.x, 0.0f, mCurrent.z })),
                           ToGfx(Project(projection, glm::vec3 { mCurrent.x, 1.0f, mCurrent.z })), ColorOf(1, gfx::Color::Green), WidthOf(1));
        gfx::DebugDrawLine(painter, ToGfx(Project(projection, glm::vec3 { mCurrent.x, mCurrent.y, 0.0f })),
                           ToGfx(Project(projection, glm::vec3 { mCurrent.x, mCurrent.y, -2.0f })), ColorOf(2, gfx::Color::Blue), WidthOf(2));
        DrawPoint(hover, gfx::Color::HotPink);
    }

    std::optional<glm::vec2> GetZoomFocus(const ViewState& view) const override
    {
        if (!mHaveHover || !mState.axonometric_projection)
            return std::nullopt;
        // the position where the point would be set (with the snapping applied.)
        return Project(mState.axonometric_projection.value(), SnapPoint(mCurrent, view));
    }
    void PrintHelp(std::vector<std::string>& msg) const override
    {
        msg.emplace_back("Click to place a point on the XY plane. Press 'Shift' to adjust the height.");
        msg.emplace_back("Place the surface outline points in order and press 'Esc' to create the surface.");
        msg.emplace_back("Press 'x', 'y' or 'z' to lock/unlock an axis.");
        if (AnyAxisLocked())
        {
            std::string locked;
            if (mLocked[0]) locked += "X ";
            if (mLocked[1]) locked += "Y ";
            if (mLocked[2]) locked += "Z ";
            msg.emplace_back(base::FormatString("Locked axis: %1", locked));
        }
        if (mHaveHover)
            msg.emplace_back(base::FormatString("Position X=%1 Y=%2 Z=%3", mCurrent.x, mCurrent.y, mCurrent.z));
    }
private:
    bool AnyAxisLocked() const
    { return mLocked[0] || mLocked[1] || mLocked[2]; }

    // Find the point that projects to the pixel when the fixed axes keep the values
    // of the reference point. The fixed axes are the locked axes or if none are locked,
    // the height (Z) i.e. the point is on the XY plane at the height of the reference.
    glm::vec3 SolveForPixel(const glm::vec2& pixel, const glm::vec3& reference) const
    {
        const auto& projection = mState.axonometric_projection.value();
        const glm::vec2 axes[3] = { projection.ex, projection.ey, projection.ez };

        bool fixed[3] = { mLocked[0], mLocked[1], mLocked[2] };
        if (!AnyAxisLocked())
            fixed[2] = true;

        auto point = reference;
        auto d = pixel - projection.origin;
        int free_axes[3];
        int num_free = 0;
        for (int i=0; i<3; ++i)
        {
            if (fixed[i])
                d -= reference[i] * axes[i];
            else free_axes[num_free++] = i;
        }
        if (num_free == 2)
        {
            const auto& a = axes[free_axes[0]];
            const auto& b = axes[free_axes[1]];
            const auto det = a.x * b.y - a.y * b.x;
            // the axes are parallel on screen, can't solve.
            if (std::abs(det) < 1e-6f)
                return point;
            point[free_axes[0]] = (d.x * b.y - d.y * b.x) / det;
            point[free_axes[1]] = (d.y * a.x - d.x * a.y) / det;
        }
        else if (num_free == 1)
        {
            const auto& a = axes[free_axes[0]];
            const auto len = glm::dot(a, a);
            if (len < 1e-6f)
                return point;
            point[free_axes[0]] = glm::dot(d, a) / len;
        }
        return point;
    }

    // snap the point that is about to be set to the grid and/or to existing vertices.
    glm::vec3 SnapPoint(glm::vec3 point, const ViewState& view) const
    {
        const auto& projection = mState.axonometric_projection.value();
        if (view.snap_to_grid)
        {
            // the grid is the 2D grid that is visible in the view so snap in the 2D space,
            // but only when the point is close to a grid intersection. Then map the snapped
            // 2D position back to the tile plane at the height of the point.
            const auto num_cells = static_cast<float>(view.grid);
            const auto cell = glm::vec2 { view.width / num_cells, view.height / num_cells };
            const auto pixel = Project(projection, point);
            const auto node = glm::vec2 { std::round(pixel.x / cell.x) * cell.x,
                                          std::round(pixel.y / cell.y) * cell.y };
            if (glm::distance(pixel, node) <= 10.0f)
            {
                point = Clamp(SolveForPixel(node, point));
            }
        }
        if (view.snap_to_vertex)
        {
            // snap to the 3D position of an existing vertex when it's close in the 2D projection.
            const auto here = Project(projection, point);
            float closest = 10.0f;
            glm::vec3 snapped = point;
            const auto snap = [&](const glm::vec3& candidate) {
                // the locked axes must stay where they are.
                for (int i=0; i<3; ++i)
                {
                    if (mLocked[i] && std::abs(candidate[i] - point[i]) > 0.001f)
                        return;
                }
                const auto distance = glm::distance(here, Project(projection, candidate));
                if (distance < closest)
                {
                    closest = distance;
                    snapped = candidate;
                }
            };
            const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
            for (size_t i=0; i<builder->GetVertexCount(); ++i)
                snap(gfx::ToVec(builder->GetVertex(i).aLocalOffset));
            for (const auto& other : mPoints)
                snap(other);
            point = snapped;
        }
        return point;
    }

private:
    ShapeWidget::State& mState;
    // the points of the surface in the normalized tile space.
    std::vector<glm::vec3> mPoints;
    // the mouse position in the tile space
    glm::vec3 mRaw = {0.5f, 0.5f, 0.0f};
    // the current (hover) position
    glm::vec3 mCurrent = {0.5f, 0.5f, 0.0f};
    glm::vec2 mLastPixel = {0.0f, 0.0f};
    bool mHaveHover = false;
    // axis lock state for X, Y and Z.
    bool mLocked[3] = {false, false, false};
};

ShapeWidget::ShapeWidget(app::Workspace* workspace)
{
    DEBUG("Create PolygonWidget");

    mState.workspace = workspace;
    mState.polygon = std::make_shared<gfx::PolygonMeshClass>();

    mUI.setupUi(this);
    mUI.widget->onPaintScene   = std::bind(&ShapeWidget::PaintScene, this, std::placeholders::_1, std::placeholders::_2);
    mUI.widget->onKeyPress     = std::bind(&ShapeWidget::OnKeyPressEvent, this, std::placeholders::_1);
    mUI.widget->onKeyRelease   = std::bind(&ShapeWidget::OnKeyReleaseEvent, this, std::placeholders::_1);
    mUI.widget->onMousePress   = std::bind(&ShapeWidget::OnMousePress,this, std::placeholders::_1);
    mUI.widget->onMouseRelease = std::bind(&ShapeWidget::OnMouseRelease, this, std::placeholders::_1);
    mUI.widget->onMouseMove    = std::bind(&ShapeWidget::OnMouseMove, this, std::placeholders::_1);
    mUI.widget->onMouseWheel   = std::bind(&ShapeWidget::OnMouseWheel, this, std::placeholders::_1);
    mUI.widget->onMouseDoubleClick = std::bind(&ShapeWidget::OnMouseDoubleClick,this, std::placeholders::_1);

    mUI.widget->SetCursorColor(gfx::Color::HotPink, GfxWidget::CursorShape::CrossHair);
    mUI.widget->SetCursorColor(gfx::Color::HotPink, GfxWidget::CursorShape::ArrowCursor);

    auto* menu = new QMenu(this);
    menu->addAction(mUI.actionCustomizeShader);
    menu->addAction(mUI.actionShowShader);
    mUI.btnAddShader->setMenu(menu);

    mHamburger = new QMenu(this);
    mHamburger->setIcon(QIcon("icons:hamburger.png"));
    mHamburger->addAction(mUI.chkSnapToGrid);
    mHamburger->addAction(mUI.chkSnapToVertex);
    mHamburger->addAction(mUI.chkShowGrid);
    mHamburger->addAction(mUI.chkShowNormals);
    mHamburger->addAction(mUI.chkShowVertices);
    mHamburger->addAction(mUI.chkShowSurfaces);
    mHamburger->addAction(mUI.chkShowBlueprint);
    mHamburger->addAction(mUI.chkIsometricGuide);

    connect(mUI.btnHamburger, &QPushButton::clicked, this, [this]() {
        QPoint point;
        point.setX(0);
        point.setY(mUI.btnHamburger->width());
        mHamburger->popup(mUI.btnHamburger->mapToGlobal(point));
    });

    SetList(mUI.blueprints, workspace->ListUserDefinedMaterials());
    SetEnabled(mUI.actionPause, false);
    SetEnabled(mUI.actionStop, false);
    SetValue(mUI.chkShowNormals,   true);
    SetValue(mUI.chkShowBlueprint, true);
    SetValue(mUI.chkShowVertices,  true);
    SetValue(mUI.chkShowSurfaces,  true);
    SetValue(mUI.name, QString("My Shape"));
    SetValue(mUI.ID, mState.polygon->GetId());
    SetValue(mUI.chkStaticInstance, mState.polygon->IsStatic());
    SetValue(mUI.chkDoubleSided, mState.polygon->IsDoubleSided());
    SetValue(mUI.shaderFile, "Built-in Shader");
    setWindowTitle(GetValue(mUI.name));
    setFocusPolicy(Qt::StrongFocus);

    PopulateFromEnum<GridDensity>(mUI.cmbGrid);
    PopulateFromEnum<MeshType>(mUI.cmbMeshType);
    SetValue(mUI.cmbGrid, GridDensity::Grid20x20);
    SetValue(mUI.cmbMeshType, MeshType::Simple2DRenderMesh);
    SetValue(mUI.chkIsometricGuide, true);
    SetValue(mUI.chkSnapToVertex, true);
    SetValue(mUI.chkSnapToGrid, true);

    mState.polygon->SetName(GetValue(mUI.name));
    mState.polygon->SetStatic(GetValue(mUI.chkStaticInstance));
    mState.polygon->SetDoubleSided(GetValue(mUI.chkDoubleSided));
    SetMeshType(MeshType::Simple2DRenderMesh);
    CreateMeshBuilder();
    mOriginalHash = mState.polygon->GetHash();

    SetEnabled(mUI.btnResetShader, mState.polygon->HasShaderSrc());
    SetEnabled(mUI.actionClear, mState.polygon->HasInlineData());
}

ShapeWidget::ShapeWidget(app::Workspace* workspace, const app::Resource& resource) : ShapeWidget(workspace)
{
    DEBUG("Editing shape '%1'", resource.GetName());

    *mState.polygon = *resource.GetContent<gfx::PolygonMeshClass>();
    mOriginalHash = mState.polygon->GetHash();

    CreateMeshBuilder();
    mState.builder->InitFrom(*mState.polygon);

    QString material;
    GetProperty(resource, "material", &material);
    GetUserProperty(resource, "grid",           mUI.cmbGrid);
    GetUserProperty(resource, "snap_to_grid",   mUI.chkSnapToGrid);
    GetUserProperty(resource, "snap_to_vertex", mUI.chkSnapToVertex);
    GetUserProperty(resource, "show_grid",      mUI.chkShowGrid);
    GetUserProperty(resource, "show_normals",   mUI.chkShowNormals);
    GetUserProperty(resource, "show_vertices",  mUI.chkShowVertices);
    GetUserProperty(resource, "show_surfaces",  mUI.chkShowSurfaces);
    GetUserProperty(resource, "show_blueprint", mUI.chkShowBlueprint);
    GetUserProperty(resource, "show_isometric_guide", mUI.chkIsometricGuide);
    GetUserProperty(resource, "widget",         mUI.widget);
    GetUserProperty(resource, "splitter",       mUI.splitter);
    GetUserProperty(resource, "kRandom",        mUI.kRandom);
    unsigned main_view_value = 0;
    GetUserProperty(resource, "main_view", &main_view_value);
    if (main_view_value == static_cast<unsigned>(ViewType::EditView))
        mMainView = ViewType::EditView;
    else if (main_view_value == static_cast<unsigned>(ViewType::LitView))
        mMainView = ViewType::LitView;

    SetValue(mUI.name, resource.GetName());
    SetValue(mUI.ID, mState.polygon->GetId());
    SetValue(mUI.chkStaticInstance, mState.polygon->IsStatic());
    SetValue(mUI.chkDoubleSided, mState.polygon->IsDoubleSided());
    SetValue(mUI.shaderFile, mState.polygon->HasShaderSrc() ? "Customized Shader" : "Built-in Shader");
    SetValue(mUI.blueprints, ListItemId(material));
    SetValue(mUI.cmbMeshType, GetMeshType());
    SetEnabled(mUI.btnResetShader, mState.polygon->HasShaderSrc());
    SetEnabled(mUI.actionClear, mState.polygon->HasInlineData());

    if (!material.isEmpty())
    {
        if (mState.workspace->IsValidMaterial(material))
        {
            auto klass = mState.workspace->FindMaterialClassById(app::ToUtf8(material));
            mBlueprint = gfx::CreateMaterialInstance(klass);
        }
        else
        {
            WARN("Material '%1' is no longer available.", material);
            SetValue(mUI.blueprints, -1);
        }
    }
}

ShapeWidget::~ShapeWidget()
{
    DEBUG("Destroy PolygonWidget");
}

QString ShapeWidget::GetId() const
{
    return GetValue(mUI.ID);
}

void ShapeWidget::InitializeSettings(const UISettings& settings)
{
    SetValue(mUI.cmbGrid,          settings.grid);
    SetValue(mUI.chkSnapToGrid,    settings.snap_to_grid);
    SetValue(mUI.chkShowGrid,      settings.show_grid);
    SetValue(mUI.chkSnapToVertex,  true);
    SetValue(mUI.chkShowNormals,    true);
    SetValue(mUI.chkShowBlueprint,  true);
    SetValue(mUI.chkShowVertices,   true);
    SetValue(mUI.chkShowSurfaces,   true);
    SetValue(mUI.chkIsometricGuide, true);
 }

void ShapeWidget::InitializeContent()
{
    QTimer::singleShot(10, this, []() {
        QList<int> sizes {98, 100};
        //mUI.splitter->setSizes(sizes);
    });
}

void ShapeWidget::SetViewerMode()
{
    SetVisible(mUI.baseProperties,    false);
    SetVisible(mUI.lblHelp,           false);
    SetVisible(mUI.blueprints,        false);
    SetVisible(mUI.btnHamburger,      false);
    SetVisible(mUI.btnResetBlueprint, false);
    SetVisible(mUI.lblRandom,         false);
    SetVisible(mUI.kRandom,           false);
}

void ShapeWidget::AddActions(QToolBar& bar)
{
    bar.addAction(mUI.actionPlay);
    bar.addAction(mUI.actionPause);
    bar.addSeparator();
    bar.addAction(mUI.actionStop);
    bar.addSeparator();
    bar.addAction(mUI.actionSave);
    bar.addSeparator();
    bar.addAction(mUI.actionNewTriangleFan);
    bar.addAction(mUI.actionNewTriangleStrip);
    bar.addAction(mUI.actionNewSurface3D);
    bar.addSeparator();
    bar.addAction(mUI.actionClear);
}
void ShapeWidget::AddActions(QMenu& menu)
{
    menu.addAction(mUI.actionPlay);
    menu.addAction(mUI.actionPause);
    menu.addSeparator();
    menu.addAction(mUI.actionStop);
    menu.addSeparator();
    menu.addAction(mUI.actionSave);
    menu.addSeparator();
    menu.addAction(mUI.actionNewTriangleFan);
    menu.addAction(mUI.actionNewTriangleStrip);
    menu.addAction(mUI.actionNewSurface3D);
    menu.addSeparator();
    menu.addAction(mUI.actionClear);
}

bool ShapeWidget::SaveState(Settings& settings) const
{
    data::JsonObject json;

    mState.builder->BuildPoly(*const_cast<gfx::PolygonMeshClass*>(mState.polygon.get()));
    mState.polygon->IntoJson(json);

    settings.SetValue("Polygon", "content", json);
    settings.SetValue("Polygon", "material", (QString)GetItemId(mUI.blueprints));
    settings.SetValue("Polygon", "hash", mOriginalHash);
    settings.SetValue("Polygon", "main_view", mMainView);
    settings.SaveWidget("Polygon", mUI.name);
    settings.SaveWidget("Polygon", mUI.chkShowGrid);
    settings.SaveWidget("Polygon", mUI.chkSnapToGrid);
    settings.SaveWidget("Polygon", mUI.chkSnapToVertex);
    settings.SaveWidget("Polygon", mUI.chkShowNormals);
    settings.SaveWidget("Polygon", mUI.chkShowVertices);
    settings.SaveWidget("Polygon", mUI.chkShowSurfaces);
    settings.SaveWidget("Polygon", mUI.chkShowBlueprint);
    settings.SaveWidget("Polygon", mUI.chkIsometricGuide);
    settings.SaveWidget("Polygon", mUI.cmbGrid);
    settings.SaveWidget("Polygon", mUI.widget);
    settings.SaveWidget("Polygon", mUI.splitter);
    settings.SaveWidget("Polygon", mUI.kRandom);
    return true;
}
bool ShapeWidget::LoadState(const Settings& settings)
{
    QString material;
    data::JsonObject json;
    settings.GetValue("Polygon", "content", &json);
    settings.GetValue("Polygon", "material", &material);
    settings.GetValue("Polygon", "hash", &mOriginalHash);
    settings.GetValue("Polygon", "main_view", &mMainView);
    settings.LoadWidget("Polygon", mUI.name);
    settings.LoadWidget("Polygon", mUI.chkShowGrid);
    settings.LoadWidget("Polygon", mUI.chkSnapToGrid);
    settings.LoadWidget("Polygon", mUI.chkSnapToVertex);
    settings.LoadWidget("Polygon", mUI.chkShowNormals);
    settings.LoadWidget("Polygon", mUI.chkShowVertices);
    settings.LoadWidget("Polygon", mUI.chkShowSurfaces);
    settings.LoadWidget("Polygon", mUI.chkShowBlueprint);
    settings.LoadWidget("Polygon", mUI.chkIsometricGuide);
    settings.LoadWidget("Polygon", mUI.cmbGrid);
    settings.LoadWidget("Polygon", mUI.widget);
    settings.LoadWidget("Polygon", mUI.splitter);
    settings.LoadWidget("Polygon", mUI.kRandom);

    if (!mState.polygon->FromJson(json))
        WARN("Failed to restore polygon shape state.");

    SetValue(mUI.ID, mState.polygon->GetId());
    SetValue(mUI.chkStaticInstance, mState.polygon->IsStatic());
    SetValue(mUI.chkDoubleSided, mState.polygon->IsDoubleSided());
    SetValue(mUI.blueprints, ListItemId(material));
    SetValue(mUI.shaderFile, mState.polygon->HasShaderSrc() ? "Customized Shader" : "Built-in Shader");
    SetValue(mUI.cmbMeshType, GetMeshType());
    SetEnabled(mUI.btnResetShader, mState.polygon->HasShaderSrc());
    SetEnabled(mUI.actionClear, mState.polygon->HasInlineData());

    CreateMeshBuilder();
    mState.builder->InitFrom(*mState.polygon);

    on_blueprints_currentIndexChanged(0);
    return true;
}

bool ShapeWidget::CanTakeAction(Actions action, const Clipboard* clipboard) const
{
    switch (action)
    {
        case Actions::CanCut:
        case Actions::CanCopy:
        case Actions::CanPaste:
            return false;
        case Actions::CanReloadTextures:
        case Actions::CanReloadShaders:
        case Actions::CanScreenshot:
            return true;
        case Actions::CanZoomIn:
        case Actions::CanZoomOut:
            return false;
        case Actions::CanUndo:
            return false;
    }
    return false;
}

QImage ShapeWidget::TakeScreenshot() const
{
    return mUI.widget->TakeScreenshot();
}

void ShapeWidget::ReloadShaders()
{
    mUI.widget->ReloadShaders();
}
void ShapeWidget::ReloadTextures()
{
    mUI.widget->ReloadTextures();
}
void ShapeWidget::Shutdown()
{
    mUI.widget->Dispose();
}
void ShapeWidget::Render()
{
    mUI.widget->TriggerPaint();
}

void ShapeWidget::Update(double secs)
{
    if (mPaused || !mPlaying)
        return;

    mTime += secs;

    if (mBlueprint)
    {
        mBlueprint->SetRuntime(mTime);
    }
}

void ShapeWidget::Save()
{
    on_actionSave_triggered();
}

bool ShapeWidget::HasUnsavedChanges() const
{
    auto clone = mState.polygon->Copy();
    auto* poly = dynamic_cast<gfx::PolygonMeshClass*>(clone.get());

    mState.builder->BuildPoly(*poly);
    poly->SetStatic(GetValue(mUI.chkStaticInstance));
    poly->SetDoubleSided(GetValue(mUI.chkDoubleSided));
    poly->SetName(GetValue(mUI.name));

    if (mOriginalHash == poly->GetHash())
        return false;
    return true;
}

bool ShapeWidget::GetStats(Stats* stats) const
{
    stats->time  = mTime;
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

void ShapeWidget::SetState(MainWidget::State state)
{
    if (state == MainWidget::State::Play)
        on_actionPlay_triggered();
    else if (state == MainWidget::State::Pause)
        on_actionPause_triggered();
    else if (state == MainWidget::State::Stop)
        on_actionStop_triggered();
    else BUG("Missing state handling.");
}

void ShapeWidget::on_widgetColor_colorChanged(const QColor& color)
{
    mUI.widget->SetClearColor(ToGfx(color));
}

void ShapeWidget::on_actionPlay_triggered()
{
    if (mPaused)
    {
        mPaused = false;
        mUI.actionPause->setEnabled(true);
    }
    else
    {
        mUI.actionPlay->setEnabled(false);
        mUI.actionPause->setEnabled(true);
        mUI.actionStop->setEnabled(true);
        mTime   = 0.0f;
        mPaused = false;
        mPlaying = true;
    }
}
void ShapeWidget::on_actionPause_triggered()
{
    mPaused = true;
    mUI.actionPlay->setEnabled(true);
    mUI.actionPause->setEnabled(false);
}
void ShapeWidget::on_actionStop_triggered()
{
    mUI.actionStop->setEnabled(false);
    mUI.actionPause->setEnabled(false);
    mUI.actionPlay->setEnabled(true);
    mPaused = false;
    mPlaying = false;
    mTime = 0.0;
    if (mBlueprint)
    {
        mBlueprint->SetRuntime(0.0);
    }
}

void ShapeWidget::on_actionSave_triggered()
{
    if (!MustHaveInput(mUI.name))
        return;

    mState.builder->BuildPoly(*mState.polygon);
    mState.polygon->SetName(GetValue(mUI.name));
    mState.polygon->SetStatic(GetValue(mUI.chkStaticInstance));
    mState.polygon->SetDoubleSided(GetValue(mUI.chkDoubleSided));

    app::CustomShapeResource resource(mState.polygon, GetValue(mUI.name));
    SetProperty(resource, "material", (QString)GetItemId(mUI.blueprints));
    SetUserProperty(resource, "grid",           mUI.cmbGrid);
    SetUserProperty(resource, "snap_to_grid",   mUI.chkSnapToGrid);
    SetUserProperty(resource, "snap_to_vertex", mUI.chkSnapToVertex);
    SetUserProperty(resource, "show_grid",      mUI.chkShowGrid);
    SetUserProperty(resource, "show_normals",   mUI.chkShowNormals);
    SetUserProperty(resource, "show_vertices",  mUI.chkShowVertices);
    SetUserProperty(resource, "show_surfaces",  mUI.chkShowSurfaces);
    SetUserProperty(resource, "show_blueprint", mUI.chkShowBlueprint);
    SetUserProperty(resource, "show_isometric_guide", mUI.chkIsometricGuide);
    SetUserProperty(resource, "widget",         mUI.widget);
    SetUserProperty(resource, "splitter",       mUI.splitter);
    SetUserProperty(resource, "kRandom",        mUI.kRandom);
    SetUserProperty(resource, "main_view", static_cast<unsigned>(mMainView));

    mState.workspace->SaveResource(resource);
    mOriginalHash = mState.polygon->GetHash();
}

void ShapeWidget::on_actionNewTriangleFan_triggered()
{
    StartTriangleTool(TriangleMode::TriangleFan);
    SetValue(mUI.actionNewTriangleFan, true);
    SetValue(mUI.actionNewTriangleStrip, false);
    SetValue(mUI.actionNewSurface3D, false);
}

void ShapeWidget::on_actionNewTriangleStrip_triggered()
{
    StartTriangleTool(TriangleMode::TriangleStrip);
    SetValue(mUI.actionNewTriangleFan, false);
    SetValue(mUI.actionNewTriangleStrip, true);
    SetValue(mUI.actionNewSurface3D, false);
}

void ShapeWidget::on_actionNewSurface3D_triggered()
{
    StartSurface3DTool();
    SetValue(mUI.actionNewTriangleFan, false);
    SetValue(mUI.actionNewTriangleStrip, false);
    SetValue(mUI.actionNewSurface3D, true);
}

void ShapeWidget::on_actionShowShader_triggered()
{
    auto* device = mUI.widget->GetDevice();

    const auto& source = mState.polygon->GetShader(false, false, *device);

    DlgTextEdit dlg(this);
    dlg.SetText(source.GetSource(), "GLSL");
    dlg.SetReadOnly(true);
    dlg.SetTitle("Shader Source");
    dlg.LoadGeometry(mState.workspace, "polygon-shader-source-dialog-geometry");
    dlg.execFU();
    dlg.SaveGeometry(mState.workspace, "polygon-shader-source-dialog-geometry");
}

void ShapeWidget::on_actionCustomizeShader_triggered()
{
    if (mShaderEditor)
    {
        mShaderEditor->activateWindow();
        return;
    }

    mCustomizedSource = mState.polygon->GetShaderSrc();
    if (!mState.polygon->HasShaderSrc())
    {
        mState.polygon->SetShaderSrc(R"(
// this is your custom vertex transform function.
// you can modify the incoming vertex data here as want.
void CustomVertexTransform(inout VertexData vs) {

   // your code here

})");
    }

    mShaderEditor = new DlgTextEdit(this);
    mShaderEditor->LoadGeometry(mState.workspace, "polygon-shader-editor-geometry");
    mShaderEditor->SetText(mState.polygon->GetShaderSrc(), "GLSL");
    mShaderEditor->SetTitle("Shader Source");
    mShaderEditor->EnableSaveApply();
    mShaderEditor->showFU();
    mShaderEditor->finished = [this](int ret) {
        if (ret == QDialog::Rejected)
            mState.polygon->SetShaderSrc(mCustomizedSource);
        else if (ret == QDialog::Accepted)
            mState.polygon->SetShaderSrc(mShaderEditor->GetText());
        mShaderEditor->SaveGeometry(mState.workspace, "polygon-shader-editor-geometry");
        mShaderEditor->deleteLater();
        mShaderEditor = nullptr;

        SetValue(mUI.shaderFile, mState.polygon->HasShaderSrc() ? "Customized Shader" : "Built-in Shader");
        SetEnabled(mUI.btnResetShader, mState.polygon->HasShaderSrc());
    };
    mShaderEditor->applyFunction = [this]() {
        mState.polygon->SetShaderSrc(mShaderEditor->GetText());
    };
}

void ShapeWidget::on_actionClear_triggered()
{
    if (mState.builder->GetVertexCount() == 0 &&
        mState.builder->GetCommandCount() == 0)
        return;

    QMessageBox msg(this);
    msg.setIcon(QMessageBox::Icon::Question);
    msg.setText("Are you sure you want to clear all vertices?");
    msg.setStandardButtons(QMessageBox::StandardButton::Yes | QMessageBox::StandardButton::No);
    if (msg.exec() == QMessageBox::StandardButton::No)
        return;

    mState.table->ClearAndReset();
    SetEnabled(mUI.actionClear, false);
    mSelectedCommand = InvalidIndex;
    mSelectedVertex = InvalidIndex;
}

void ShapeWidget::on_blueprints_currentIndexChanged(int)
{
    mBlueprint.reset();
    if (mUI.blueprints->currentIndex() == -1)
        return;

    auto klass = mState.workspace->GetMaterialClassById(GetItemId(mUI.blueprints));
    mBlueprint = gfx::CreateMaterialInstance(klass);
}

void ShapeWidget::on_btnResetShader_clicked()
{
    mState.polygon->SetShaderSrc(std::string{});
    SetValue(mUI.shaderFile, "Built-In Shader");
    SetEnabled(mUI.btnResetShader, false);
}

void ShapeWidget::on_btnResetBlueprint_clicked()
{
    SetValue(mUI.blueprints, -1);
    mBlueprint.reset();
}

void ShapeWidget::on_chkStaticInstance_stateChanged(int)
{
    mState.builder->SetStatic(GetValue(mUI.chkStaticInstance));
}
void ShapeWidget::on_chkDoubleSided_stateChanged(int)
{
    mState.builder->SetDoubleSided(GetValue(mUI.chkDoubleSided));
}

void ShapeWidget::on_cmbMeshType_currentIndexChanged(int)
{
    const MeshType new_mesh_type = GetValue(mUI.cmbMeshType);
    const MeshType mesh_type = GetMeshType();
    if (new_mesh_type == mesh_type)
        return;

    // these are vertex layout compatible so we can
    // just change the type without having to delete
    // any of the actual data.
    if (IsPerceptualMeshType(mesh_type) && IsPerceptualMeshType(new_mesh_type))
    {
        if (new_mesh_type == MeshType::Dimetric2DRenderMesh)
            mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Dimetric2DRenderMesh);
        else if (new_mesh_type == MeshType::Isometric2DRenderMesh)
            mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Isometric2DRenderMesh);
        else if (new_mesh_type == MeshType::Oblique60Deg2DRenderMesh)
            mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Oblique60Deg2DRenderMesh);
        else BUG("Bug on mesh type change.");
        return;
    }

    if (mState.polygon->GetVertexCount() || mState.builder->GetVertexCount())
    {
        QMessageBox msg(this);
        msg.setIcon(QMessageBox::Icon::Question);
        msg.setText("Changing the mesh type will reset all vertex data.\n"
            "Are you sure you want to continue?");
        msg.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
        if (msg.exec() == QMessageBox::No)
        {
            SetValue(mUI.cmbMeshType, GetMeshType());
            return;
        }
    }
    SetMeshType(new_mesh_type);
    CreateMeshBuilder();
    mMainView = ViewType::EditView;
    mSelectedVertex = InvalidIndex;
    mSelectedCommand = InvalidIndex;
}

void ShapeWidget::on_tableView_customContextMenuRequested(const QPoint& point)
{
    QMenu menu(this);
    QMenu orient_normal("Orient Vertex Normal");

    const bool have_vertex_selection = mSelectedVertex != InvalidIndex;
    const bool have_surface_selection = mSelectedCommand != InvalidIndex;
    const auto mesh_type = GetMeshType();

    if (IsPerceptualMeshType(mesh_type))
    {
        auto* set_normal_positive_x = orient_normal.addAction(GetOrientNormalIcon(mesh_type, "pos_x"), "Orient normal to +X");
        auto* set_normal_negative_x = orient_normal.addAction(GetOrientNormalIcon(mesh_type, "neg_x"), "Orient normal to -X");
        auto* set_normal_positive_y = orient_normal.addAction(GetOrientNormalIcon(mesh_type, "pos_y"), "Orient normal to +Y");
        auto* set_normal_negative_y = orient_normal.addAction(GetOrientNormalIcon(mesh_type, "neg_y"), "Orient normal to -Y");
        auto* set_normal_positive_z = orient_normal.addAction(GetOrientNormalIcon(mesh_type, "pos_z"), "Orient normal to +Z");
        auto* set_normal_negative_z = orient_normal.addAction(GetOrientNormalIcon(mesh_type, "neg_z"), "Orient normal to -Z");
        SetEnabled(set_normal_positive_x, have_vertex_selection);
        SetEnabled(set_normal_negative_x, have_vertex_selection);
        SetEnabled(set_normal_positive_y, have_vertex_selection);
        SetEnabled(set_normal_negative_y, have_vertex_selection);
        SetEnabled(set_normal_positive_z, have_vertex_selection);
        SetEnabled(set_normal_negative_z, have_vertex_selection);

        connect(set_normal_positive_x, &QAction::triggered, this, [this]() {
            SetSelectedVertexNormal({1.0f, 0.0f, 0.0f});
        });
        connect(set_normal_negative_x, &QAction::triggered, this, [this]() {
            SetSelectedVertexNormal({-1.0f, 0.0f, 0.0f});
        });
        connect(set_normal_positive_y, &QAction::triggered, this, [this]() {
            SetSelectedVertexNormal({0.0f, 1.0f, 0.0f});
        });
        connect(set_normal_negative_y, &QAction::triggered, this, [this]() {
            SetSelectedVertexNormal({0.0f, -1.0f, 0.0f});
        });
        // z axel handedness is swapped between reality and what user sees.
        connect(set_normal_positive_z, &QAction::triggered, this, [this]() {
            SetSelectedVertexNormal({0.0f, 0.0f, -1.0f});
        });
        connect(set_normal_negative_z, &QAction::triggered, this, [this]() {
            SetSelectedVertexNormal({0.0f, 0.0f, 1.0f});
        });
        menu.addMenu(&orient_normal);
    }
    if (have_vertex_selection)
    {
        const auto locked = mState.builder->TestVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked);
        if (locked)
        {
            auto* unlock = menu.addAction("Unlock Vertex");
            connect(unlock, &QAction::triggered, this, [this]() {
                mState.builder->SetVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked, false);
                mState.table->RefreshVertex(mSelectedVertex);
                NOTE("Unlock vertex %1", mSelectedVertex);
            });
        }
        else
        {
            auto* lock = menu.addAction("Lock Vertex");
            lock->setIcon(QIcon("icons:lock.png"));
            connect(lock, &QAction::triggered, this, [this]() {
                mState.builder->SetVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked, true);
                mState.table->RefreshVertex(mSelectedVertex);
                NOTE("Lock vertex %1", mSelectedVertex);
            });
        }
    }
    auto* delete_vertex = menu.addAction("Delete Vertex");
    delete_vertex->setIcon(QIcon("icons:delete.png"));
    delete_vertex->setEnabled(have_vertex_selection);
    connect(delete_vertex, &QAction::triggered, this, [this]() {
        mSelectedVertex = InvalidIndex;
        ClearSelection(mUI.tableView);
        if (mState.builder->GetVertexCount() == 0)
            SetEnabled(mUI.actionClear, false);
    });

    menu.exec(QCursor::pos());
}

void ShapeWidget::OnAddResource(const app::Resource* resource)
{
    if (resource->GetType() != app::Resource::Type::Material)
        return;

    SetList(mUI.blueprints, mState.workspace->ListUserDefinedMaterials());
}

void ShapeWidget::OnRemoveResource(const app::Resource* resource)
{
    if (resource->GetType() != app::Resource::Type::Material)
        return;

    SetList(mUI.blueprints, mState.workspace->ListUserDefinedMaterials());
    if (mBlueprint && mBlueprint->GetClassId() == resource->GetIdUtf8())
        mBlueprint.reset();
}

bool ShapeWidget::OnEscape()
{
    if (mMouseTool)
    {
        const auto& rect = GetMainRenderRect();
        MouseTool::ViewState view;
        view.width = rect.width();
        view.height = rect.height();
        view.snap_to_grid = GetValue(mUI.chkSnapToGrid);
        view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
        view.grid = GetValue(mUI.cmbGrid);
        mMouseTool->CompleteTool(view);
        mMouseTool.reset();

        mUI.actionNewTriangleFan->setChecked(false);
        mUI.actionNewTriangleStrip->setChecked(false);
        mUI.actionNewSurface3D->setChecked(false);
        mUI.actionClear->setEnabled(true);

        mState.vertex_alpha = 1.0f;
    }
    else if (mSelectedCommand != InvalidIndex)
    {
        mSelectedCommand = InvalidIndex;
    }
    else if (mSelectedVertex != InvalidIndex)
    {
        mSelectedVertex = InvalidIndex;
        ClearSelection(mUI.tableView);
    }
    else return false;

    return true;
}

void ShapeWidget::PaintScene(gfx::Painter& painter, double secs)
{
    mMessages.clear();

    if (mMouseTool)
    {
        mMouseTool->Update(secs);
    }

    auto* device = painter.GetDevice();

    // hack hack if we have the main window preview window displaying this
    // same custom shape then we have a competition of hash values used
    // to compare the polygon data content against the content in the GPU
    // buffer. And the competition is between the class object stored in
    // the workspace that has the same Class ID but different content hash
    // and *this* polygon class instance here that is a copy but maps to
    // the same class ID but with different hash (because it has different
    // content when it's being edited).
    // so hack around this problem by adding a suffix here.
    auto poly = std::make_shared<gfx::PolygonMeshClass>(mState.polygon->GetId() + "_1");
    poly->SetMeshType(mState.polygon->GetMeshType());
    poly->SetShaderSrc(mState.polygon->GetShaderSrc());
    poly->SetName(mState.polygon->GetName());
    mState.builder->BuildPoly(*poly);

    // set to true since we're constructing this polygon on every frame
    // without this we'll eat all the static vertex/index buffers. argh!
    poly->SetDynamic(true);

    poly->SetDoubleSided(GetValue(mUI.chkDoubleSided));

    const auto mesh_type = GetMeshType();
    if (IsPerceptualMeshType(mesh_type))
    {
        mAxonometricTextureWidth  = 1024;
        mAxonometricTextureHeight = 1024;
        if (mBlueprint)
        {
            unsigned texture_width  = 0;
            unsigned texture_height = 0;
            if (FindAxonometricTextureSize(*mBlueprint, *device, &texture_width, &texture_height))
            {
                const auto aspect = static_cast<float>(texture_width)/static_cast<float>(texture_height);
                mAxonometricTextureWidth  = mAxonometricTextureWidth * aspect;
            }
        }

        // solve the size of the tile based on the Pythagoras theorem
        // a² + b² = c²
        // we know that the tile is a square so each side is equal length
        // thus we have
        //      2a² = c²
        //       a² = c² / 2
        // sqrt(a²) = sqrt(c²)/sqrt(2)
        //        a = c/sqrt(2.0)
        //
        // we can figure out the hypotenuse for this equation by projecting
        // a point from our scene space visible edge to the tile plane and
        // doubling that distance.

        const auto game_view = GetPerceptualGameView(mesh_type);
        const auto scene_edge_point = static_cast<float>(mAxonometricTextureWidth) / 2.0f;
        const auto tile_edge_point = engine::MapFromViewPlaneToGamePlane(glm::vec4 { scene_edge_point, 0.0f, 0.0f, 0.0f}, game_view);
        const auto tile_hypotenuse = glm::length(tile_edge_point) * 2.0f;
        // in the oblique view the tile plane isn't rotated around the Z axis so the
        // width of the rendered tile image is the width of the tile (no diagonal).
        const auto tile_size = mesh_type == MeshType::Oblique60Deg2DRenderMesh
                                   ? static_cast<float>(tile_hypotenuse)
                                   : static_cast<float>(tile_hypotenuse / std::sqrt(2.0));
        mAxonometricTileBaseSize = glm::vec3 { tile_size, tile_size, tile_size };

        PaintLitAxonometricScene(GetViewRect(ViewType::LitView), poly, device);
        Paint3DAxonometricScene(GetViewRect(ViewType::Axo3DView), poly, device);
    }

    poly->SetMeshType(gfx::PolygonMeshClass::MeshType::Simple2DRenderMesh);

    PaintEditScene(GetViewRect(ViewType::EditView), poly, device);
    PaintZoomScene(GetZoomRenderRect(), device);

    if (mMessages.empty() && mMouseTool)
    {
        mMouseTool->DrawHelp(painter);
    }
    else
    {
        gfx::FPoint point;
        point.Translate(Margin, Margin);
        for (const auto& msg : mMessages)
        {
            ShowMessage(msg, point, painter);
            point.Translate(0.0f, 25.0f);
        }
    }
}

void ShapeWidget::PaintEditScene(const QRect& rect, const PolygonClassHandle& polygon, gfx::Device* device)
{
    const float width   = rect.width();
    const float height  = rect.height();
    const float xoffset = rect.x();
    const float yoffset = rect.y();
    const auto mesh_type = GetMeshType();
    SetValue(mUI.widgetColor, mUI.widget->GetCurrentClearColor());

    gfx::Painter painter;
    painter.SetDevice(device);
    painter.SetSurfaceSize(mUI.widget->width(), mUI.widget->height());
    painter.SetViewport(xoffset, yoffset, width, height);
    painter.SetProjectionMatrix(gfx::MakeOrthographicProjection(width, height));

    mState.axonometric_vertex_pixel_data.reset();
    mState.axonometric_projection.reset();
    // the 2.5D meshes are built with the 3D surface tool only.
    SetEnabled(mUI.actionNewSurface3D, IsPerceptualMeshType(mesh_type));
    SetEnabled(mUI.actionNewTriangleFan, !IsPerceptualMeshType(mesh_type));
    SetEnabled(mUI.actionNewTriangleStrip, !IsPerceptualMeshType(mesh_type));

    if (IsPerceptualMeshType(mesh_type))
    {
        gfx::Painter tile_painter;
        tile_painter.SetDevice(device);
        tile_painter.SetSurfaceSize(mUI.widget->width(), mUI.widget->height());
        tile_painter.SetViewport(xoffset, yoffset, width, height);
        ConfigureTilePainter(tile_painter);

        auto checkerboard = gfx::CreateMaterialFromImage(res::Checkerboard);
        const auto tile_base_size = mAxonometricTileBaseSize;
        const auto tile_size = tile_base_size.x;

        const bool show_guide = GetValue(mUI.chkIsometricGuide);

        // ground reference
        if (show_guide)
        {
            gfx::Transform tile;
            tile.Resize(tile_base_size);
            tile.MoveTo(-tile_size, -tile_size);
            tile_painter.Draw(gfx::Rectangle(), tile, checkerboard);
        }

        // right back reference
        if (show_guide)
        {
            gfx::Transform tile;
            tile.Resize(tile_base_size);
            tile.MoveTo(-tile_size, -tile_size);
            tile.Push();
                tile.RotateAroundX(gfx::FDegrees(-90.0f));

            checkerboard.SetUniform("kBaseColor", gfx::Color::Red);
            tile_painter.Draw(gfx::Rectangle(), tile, checkerboard, gfx::Painter::Culling::None);
        }

        // left back reference. (edge-on and not visible in the oblique view)
        if (show_guide && mesh_type != MeshType::Oblique60Deg2DRenderMesh)
        {
            gfx::Transform tile;
            tile.Resize(tile_base_size);
            tile.MoveTo(-tile_size, -tile_size);
            tile.Push();
                tile.RotateAroundY(gfx::FDegrees(90.0f));

            checkerboard.SetUniform("kBaseColor", gfx::Color::Green);
            tile_painter.Draw(gfx::Rectangle(), tile, checkerboard, gfx::Painter::Culling::None);
        }

        // unit cube that should completely obscure the tile floor and the back walls.
        if (false)
        {
            gfx::Transform tile;
            tile.Resize(tile_base_size);
            tile.MoveTo(-tile_size, -tile_size);

            checkerboard.SetUniform("kBaseColor", gfx::Color::White);
            tile_painter.Draw(gfx::Cube(), tile, checkerboard);
        }

        // the projection from the tile 3D space to the pixels in the edit view.
        {
            const auto& projection_matrix_3d = tile_painter.GetProjMatrix();
            const auto& view_matrix_3d = tile_painter.GetViewMatrix();
            auto FromTileToPixel = [&](float x, float y, float z) {
                const auto clip = projection_matrix_3d * view_matrix_3d * glm::vec4 {
                    -tile_base_size.x + x * tile_base_size.x,
                    -tile_base_size.y + y * tile_base_size.y,
                                        z * tile_base_size.z, 1.0f };
                return glm::vec2 { (clip.x + 1.0f) * width * 0.5f,
                                    height - (clip.y + 1.0f) * height * 0.5f };
            };
            AxonometricProjectionData data;
            data.origin = FromTileToPixel(0.0f, 0.0f, 0.0f);
            data.ex = FromTileToPixel(1.0f, 0.0f, 0.0f) - data.origin;
            data.ey = FromTileToPixel(0.0f, 1.0f, 0.0f) - data.origin;
            data.ez = FromTileToPixel(0.0f, 0.0f, 1.0f) - data.origin;
            // the third row of the rotation in the view matrix is the view space Z axis
            // (towards the viewer) in the tile space.
            data.toward_viewer = glm::normalize(glm::vec3 { view_matrix_3d[0][2], view_matrix_3d[1][2], view_matrix_3d[2][2] });
            mState.axonometric_projection = data;
        }

        // putting this computation here since conveniently we have the matrices
        // available here for doing the mathy stuff.
        if (mSelectedVertex != InvalidIndex)
        {
            using BuilderType = gfx::tool::PolygonBuilder<gfx::Perceptual3DVertex>;
            const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
            const auto& vertex = builder->GetVertex(mSelectedVertex);

            const auto& projection_matrix_2d = painter.GetProjMatrix();
            const auto& projection_matrix_3d = tile_painter.GetProjMatrix();
            const auto& view_matrix_3d = tile_painter.GetViewMatrix();

            auto FromTileToClip = [&projection_matrix_3d, &view_matrix_3d, &tile_base_size](float x, float y, float z) {
                return projection_matrix_3d * view_matrix_3d * glm::vec4 {
                -tile_base_size.x + x * tile_base_size.x,
                -tile_base_size.y + y * tile_base_size.y,
                                    z * tile_base_size.z, 1.0f };
            };
            auto FromClipToWindow = [width, height](const glm::vec4& point) {
                return QPoint((point.x + 1.0) * width * 0.5,
                                height - ((point.y + 1.0) * height * 0.5));
            };

            const auto vertex_2d_clip_space = projection_matrix_2d * glm::vec4 {
                width * vertex.aPosition.x, height * -vertex.aPosition.y, 0.0f, 1.0f };

            const auto vertex_3d_clip_space = FromTileToClip(vertex.aLocalOffset.x, vertex.aLocalOffset.y, vertex.aLocalOffset.z);

            //DEBUG("%1 vs %2", vertex_2d_clip_space, vertex_3d_clip_space);
            // now both vertices are in clip space, map to pixel distances.
            const auto horizontal_distance_pixels = std::abs(vertex_2d_clip_space.x - vertex_3d_clip_space.x) * width * 0.5;
            const auto vertical_distance_pixels = std::abs(vertex_2d_clip_space.y - vertex_3d_clip_space.y) * width * 0.5;
            const auto pixel_distance = std::sqrt(horizontal_distance_pixels*horizontal_distance_pixels +
                                                  vertical_distance_pixels*vertical_distance_pixels);
            AxonometricVertexPixelData data;
            data.pixel_distance = pixel_distance;
            data.pixel_position = FromClipToWindow(vertex_3d_clip_space);
            data.tile_point_left_pixel_position   = FromClipToWindow(FromTileToClip(0.0f, 1.0f, vertex.aLocalOffset.z));
            data.tile_point_top_pixel_position    = FromClipToWindow(FromTileToClip(0.0f, 0.0f, vertex.aLocalOffset.z));
            data.tile_point_right_pixel_position  = FromClipToWindow(FromTileToClip(1.0f, 0.0f, vertex.aLocalOffset.z));
            data.tile_point_bottom_pixel_position = FromClipToWindow(FromTileToClip(1.0f, 1.0f, vertex.aLocalOffset.z));
            data.tile_point_top_floor_pixel_position = FromClipToWindow(FromTileToClip(vertex.aLocalOffset.x, vertex.aLocalOffset.y,  0.0f));
            data.tile_point_top_up_pixel_position    = FromClipToWindow(FromTileToClip(vertex.aLocalOffset.x, vertex.aLocalOffset.y, -2.0f));
            mState.axonometric_vertex_pixel_data = data;
            //DEBUG("Pixel distance between points = %1", static_cast<int>(pixel_distance));
        }
    }

    // if we have some blueprint then use it on the background.
    if (GetValue(mUI.chkShowBlueprint) && mBlueprint)
    {
        gfx::Transform model;
        model.Resize(width, height);
        painter.Draw(gfx::Rectangle(), model, *mBlueprint);
    }

    if (GetValue(mUI.chkShowGrid))
    {
        const auto grid = (GridDensity)GetValue(mUI.cmbGrid);
        const auto num_cell_lines = static_cast<unsigned>(grid) - 1;

        gfx::Transform view;
        view.Resize(width-2.0f, height-2.0f);
        view.Translate(1.0f, 1.0f);
        painter.Draw(gfx::Grid(num_cell_lines, num_cell_lines), view,
                     gfx::CreateMaterialFromColor(gfx::Color::LightGray));
    }
    else
    {
        gfx::Transform view;
        view.Resize(width-2.0f, height-2.0f);
        view.Translate(1.0f, 1.0f);
        painter.Draw(gfx::Rectangle(gfx::SimpleShapeStyle::Outline), view,
                     gfx::CreateMaterialFromColor(gfx::Color::LightGray));
    }
    if (mMainView != ViewType::EditView)
    {
        const auto mouse_pos_widget = mUI.widget->mapFromGlobal(QCursor::pos());
        if (rect.contains(mouse_pos_widget))
        {
            gfx::Transform view;
            view.Resize(width, height);
            painter.Draw(gfx::Rectangle(gfx::SimpleShapeStyle::Outline), view,
                         gfx::CreateMaterialFromColor(gfx::Color::Green));
        }
    }

    // draw the polygon we're working on
    if (GetValue(mUI.chkShowSurfaces) && mMainView == ViewType::EditView)
    {
        const auto alpha = 0.87f * mState.vertex_alpha;
        static gfx::MaterialClass color(gfx::MaterialClass::Type::Color);
        color.SetUniform<gfx::kBaseColor>(gfx::Color4f(gfx::Color::LightGray, alpha));
        color.SetSurfaceType(gfx::MaterialClass::SurfaceType::Transparent);

        gfx::PolygonMeshInstance instance(polygon);
        instance.SetTime(mTime);
        instance.SetRandomValue(GetValue(mUI.kRandom));

        gfx::Transform view;
        view.Resize(width, height);

        gfx::Painter::MinimalDrawState state;
        state.line_width = 1.0f;
        state.culling = gfx::Painter::Culling::Back;
        if (instance.IsDoubleSided())
            state.culling = gfx::Painter::Culling::None;

        if (alpha > 0.0f)
            painter.Draw(instance, view, gfx::MaterialInstance(color), state);

        if (mSelectedCommand != InvalidIndex)
        {
            if (mState.vertex_alpha == 1.0f)
                color.SetUniform<gfx::kBaseColor>(gfx::Color4f(gfx::Color::DarkGreen, 0.3f));
            else color.SetUniform<gfx::kBaseColor>(gfx::Color4f(gfx::Color::DarkGreen, 1.0f));

            instance.SetSubMeshKey(mSelectedCommand);
            painter.Draw(instance, view, gfx::MaterialInstance(color), state);
        }
        if (mSelectedVertex != InvalidIndex)
        {
            if (mState.vertex_alpha == 1.0f)
                color.SetUniform<gfx::kBaseColor>(gfx::Color4f(gfx::Color::DarkGreen, 0.3f));
            else color.SetUniform<gfx::kBaseColor>(gfx::Color4f(gfx::Color::DarkGreen, 1.0f));

            const auto draw_cmd_index = mState.builder->FindDrawCommand(mSelectedVertex);
            instance.SetSubMeshKey(draw_cmd_index);
            painter.Draw(instance, view, gfx::MaterialInstance(color), state);
        }
    }

    // visualize the vertices.
    if (GetValue(mUI.chkShowVertices) && mMainView == ViewType::EditView)
    {
        if (mesh_type == MeshType::Simple2DRenderMesh)
            PaintVertices2D<gfx::Vertex2D>(painter);
        else if (mesh_type == MeshType::Simple2DShardEffectMesh)
            PaintVertices2D<gfx::ShardVertex2D>(painter);
        else if (IsPerceptualMeshType(mesh_type))
            PaintVertices25D<gfx::Perceptual3DVertex>(painter);
        else BUG("Missing mesh type handling.");
    }

    if (mMainView == ViewType::EditView)
    {
        // visualize the current triangle
        if (mMouseTool)
        {
            MouseTool::ViewState view;
            view.width = width;
            view.height = height;
            view.snap_to_grid = GetValue(mUI.chkSnapToGrid);
            view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
            view.grid = GetValue(mUI.cmbGrid);
            mMouseTool->DrawTool(painter, view);
            mMouseTool->PrintHelp(mMessages);
        }

        if (!mMouseTool)
        {
            if (mSelectedVertex != InvalidIndex)
            {
                if (IsPerceptualMeshType(GetMeshType()))
                {
                    mMessages.emplace_back("Click and drag vertex to move it in the 3D tile space. Hold 'Shift' to adjust height.");
                    mMessages.emplace_back("Scroll mouse wheel and press 'x', 'y' and 'z' keys to adjust perceptual 3D coordinate.");
                }
                else mMessages.emplace_back("Click and drag vertex to adjust 2D position.");
            }
            else if (mSelectedCommand != InvalidIndex)
            {
                mMessages.emplace_back("Click and drag to move selected surface.");
            }
            else
            {
                mMessages.emplace_back("Click on a vertex to select a vertex.");
                mMessages.emplace_back("Click on a surface to select a surface.");
            }
        }

        if (mState.axonometric_vertex_pixel_data)
        {
            const auto& data = mState.axonometric_vertex_pixel_data.value();
            const auto px_diff = static_cast<int>(data.pixel_distance);
            mMessages.emplace_back(base::FormatString("Point difference %1 px %2", px_diff, px_diff == 0 ? "POINT SET" : ""));
        }
    }

    if (mShaderEditor)
        mShaderEditor->ClearError();

    PaintViewRect(rect, "Edit", device);
}

void ShapeWidget::PaintLitAxonometricScene(const QRect& rect, const PolygonClassHandle& poly, gfx::Device* device)
{
    gfx::PaintContext pc;

    const auto widget_width  = mUI.widget->width();
    const auto widget_height = mUI.widget->height();
    const auto view_width = static_cast<float>(rect.width());
    const auto view_height = static_cast<float>(rect.height());
    const auto xoffset = static_cast<float>(rect.x());
    const auto yoffset = static_cast<float>(rect.y());
    const auto width = static_cast<float>(rect.width());
    const auto height = static_cast<float>(rect.height());

    gfx::Painter painter;
    painter.SetDevice(device);
    painter.SetViewport(rect.x(), rect.y(), rect.width(), rect.height());
    painter.SetSurfaceSize(widget_width, widget_height);
    painter.SetPixelRatio({1.0f, 1.0f});
    painter.SetProjectionMatrix(gfx::MakeOrthographicProjection(0, view_width, 0.0f, view_height, -1000.0f, 1000.0f));

    const auto tile_base_size = mAxonometricTileBaseSize;


    if (true)
    {
        gfx::Painter tile_painter;
        tile_painter.SetDevice(device);
        tile_painter.SetSurfaceSize(mUI.widget->width(), mUI.widget->height());
        tile_painter.SetViewport(xoffset, yoffset, width, height);
        ConfigureTilePainter(tile_painter);

        auto checkerboard = gfx::CreateMaterialFromImage(res::Checkerboard);
        const auto tile_size = tile_base_size.x;

        gfx::Transform floor;
        floor.Resize(tile_base_size);
        floor.MoveTo(-tile_size, -tile_size);
        tile_painter.Draw(gfx::Rectangle(), floor, checkerboard);

        const auto& projection_matrix_3d = tile_painter.GetProjMatrix();
        const auto& view_matrix_3d = tile_painter.GetViewMatrix();

        auto FromTileToClip = [&projection_matrix_3d, &view_matrix_3d, &tile_base_size](float x, float y, float z) {
            return projection_matrix_3d * view_matrix_3d * glm::vec4 {
                -tile_base_size.x + x * tile_base_size.x,
                -tile_base_size.y + y * tile_base_size.y,
                                    z * tile_base_size.z, 1.0f };
        };
        auto FromClipToWindow = [width, height](const glm::vec4& point) {
            return QPoint((point.x + 1.0) * width * 0.5,
                            height - ((point.y + 1.0) * height * 0.5));
        };
        const auto& light_position = mState.axonometric_light_position;
        AxonometricLightPixelData data;
        data.tile_point_left_pixel_position   = FromClipToWindow(FromTileToClip(0.0f, 1.0f, light_position.z));
        data.tile_point_top_pixel_position    = FromClipToWindow(FromTileToClip(0.0f, 0.0f, light_position.z));
        data.tile_point_right_pixel_position  = FromClipToWindow(FromTileToClip(1.0f, 0.0f, light_position.z));
        data.tile_point_bottom_pixel_position = FromClipToWindow(FromTileToClip(1.0f, 1.0f, light_position.z));
        data.tile_point_top_floor_pixel_position = FromClipToWindow(FromTileToClip(light_position.x, light_position.y,  0.0f));
        data.tile_point_top_up_pixel_position    = FromClipToWindow(FromTileToClip(light_position.x, light_position.y, -2.0f));
        mState.axonometric_light_pixel_data = data;
    }

    gfx::Transform axonometric_model_to_view;
    axonometric_model_to_view.Resize(tile_base_size);

    gfx::PolygonMeshInstance instance(poly);
    gfx::PolygonMeshInstance::Perceptual3DGeometry draw_geometry;
    draw_geometry.axonometric_model_view = axonometric_model_to_view;
    draw_geometry.enable_perceptual_3D_override = false;

    gfx::BasicLightProgram lit_program;
    if (mLightType != LightType::None)
    {
        gfx::BasicLightProgram::Light light;
        if (mLightType == LightType::Point)
            light.type = gfx::BasicLightProgram::LightType::Point;
        else if (mLightType == LightType::Spot)
            light.type = gfx::BasicLightProgram::LightType::Spot;
        else if (mLightType == LightType::Directional)
            light.type = gfx::BasicLightProgram::LightType::Directional;
        else BUG("Missing light type.");

        light.view_position  = mState.axonometric_light_position * tile_base_size;
        light.view_direction = mState.axonometric_light_direction;
        light.ambient_color = gfx::Color4f(gfx::Color::White) * 0.5f;
        light.diffuse_color = gfx::Color4f(gfx::Color::White) * 1.0f;
        light.specular_color = gfx::Color4f(gfx::Color::White) * 1.0f;
        light.quadratic_attenuation = 0.00005;
        light.spot_half_angle = gfx::FDegrees(35.0f);
        lit_program.AddLight(light);
    }
    // todo: this isn't correct. we should find the camera
    // position here such that the camera looks at the object
    // at the correct axonometric angle.
    lit_program.SetCameraCenter(200.0f, 200.0f, -200.0f);

    gfx::Painter::DrawState state;
    state.depth_test = gfx::Painter::DepthTest::Disabled;
    state.culling    = gfx::Painter::Culling::Back;
    state.line_width = 4.0f;

    gfx::Transform render_model_to_view;
    render_model_to_view.Resize(view_width, view_height);
    if (mBlueprint)
    {
        painter.Draw(instance, render_model_to_view, *mBlueprint, state, lit_program,
            instance.CreatePerceptualDraw(draw_geometry));
    }
    else
    {
        painter.Draw(instance, render_model_to_view, gfx::CreateMaterialFromColor(gfx::Color::DarkGray), state, lit_program,
            instance.CreatePerceptualDraw(draw_geometry));
    }

    if (mMainView == ViewType::LitView)
    {
        gfx::Painter tile_painter;
        tile_painter.SetDevice(painter.GetDevice());
        tile_painter.SetViewport(painter.GetViewport());
        tile_painter.SetSurfaceSize(painter.GetSurfaceSize());
        ConfigureTilePainter(tile_painter);

        if (mLightType == LightType::Point || mLightType == LightType::Spot)
        {
            const auto light_position = mState.axonometric_light_position * tile_base_size;

            gfx::FlatShadedColorProgram flat_program;
            gfx::Transform transform;
            transform.Resize(40.0f, 40.0f, 40.0f);
            transform.Translate(-tile_base_size.x, -tile_base_size.y);
            transform.Translate(light_position);
            tile_painter.Draw(gfx::Sphere(), transform, gfx::CreateMaterialFromColor(gfx::Color::White), state, flat_program);
        }
        if (!mMouseTool)
        {
            mMessages.emplace_back("Click and drag to adjust the perceptual light 3D position.");
            mMessages.emplace_back("Press 'p' for point light, 's' for spot light and 'd' for directional light.");
            mMessages.emplace_back(base::FormatString("Current light = %1", mLightType));
        }
    }

    if (mMouseTool && mMainView == ViewType::LitView)
    {
        MouseTool::ViewState view;
        view.grid   = GetValue(mUI.cmbGrid);
        view.snap_to_grid   = GetValue(mUI.chkSnapToGrid);
        view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
        view.width  = width;
        view.height = height;
        mMouseTool->DrawTool(painter, view);
        mMouseTool->PrintHelp(mMessages);
    }

    PaintViewRect(rect, "Axonometric Lit", device);
}

void ShapeWidget::Paint3DAxonometricScene(const QRect& rect, const PolygonClassHandle& polygon, gfx::Device* device) const
{
    gfx::PaintContext pc;

    const auto xoffset = static_cast<float>(rect.x());
    const auto yoffset = static_cast<float>(rect.y());
    const auto width = static_cast<float>(rect.width());
    const auto height = static_cast<float>(rect.height());

    const auto tile_base_size = mAxonometricTileBaseSize;

    gfx::Painter tile_painter;
    tile_painter.SetDevice(device);
    tile_painter.SetSurfaceSize(mUI.widget->width(), mUI.widget->height());
    tile_painter.SetViewport(xoffset, yoffset, width, height);
    ConfigureTilePainter(tile_painter);

    auto checkerboard = gfx::CreateMaterialFromImage(res::Checkerboard);
    const auto tile_size = tile_base_size.x;

    gfx::Painter::DrawState state;
    state.depth_test = gfx::Painter::DepthTest::LessOrEQual;
    state.culling    = gfx::Painter::Culling::Back;

    gfx::FlatShadedColorProgram flat_program;

    gfx::Transform model;
    model.Resize(tile_base_size);
    model.MoveTo(-tile_size, -tile_size);
    tile_painter.Draw(gfx::Rectangle(), model, checkerboard, state, flat_program);

    gfx::PolygonMeshInstance instance(polygon);
    gfx::PolygonMeshInstance::Perceptual3DGeometry draw_geometry;
    draw_geometry.enable_perceptual_3D_override  = true;

    if (mWireframe)
    {
        tile_painter.Draw(gfx::WireframePtr(&instance), model,
            gfx::CreateMaterialFromColor(gfx::Color::DarkGray), state, flat_program,
            instance.CreatePerceptualDraw(draw_geometry));
    }
    else
    {
        tile_painter.Draw(instance, model,
            gfx::CreateMaterialFromColor(gfx::Color::DarkGray), state, flat_program,
            instance.CreatePerceptualDraw(draw_geometry));
    }

    if (mMainView == ViewType::Axo3DView)
    {
        mMessages.emplace_back("Press 'w' to toggle wireframe.");

        if (mMouseTool)
        {
            MouseTool::ViewState view;
            view.grid   = GetValue(mUI.cmbGrid);
            view.snap_to_grid   = GetValue(mUI.chkSnapToGrid);
            view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
            view.width  = width;
            view.height = height;
            //mMouseTool->DrawTool(painter, view);
            mMouseTool->PrintHelp(mMessages);
        }
    }

    PaintViewRect(rect, "Axonometric 3D", device);
}

void ShapeWidget::PaintZoomScene(const QRect& rect, gfx::Device* device) const
{
    // the zoom view is shown when a tool is moving a vertex or setting a point.
    if (!mMouseTool || mMainView != ViewType::EditView)
        return;

    const auto main_rect = GetMainRenderRect();
    MouseTool::ViewState view;
    view.width  = main_rect.width();
    view.height = main_rect.height();
    view.grid   = GetValue(mUI.cmbGrid);
    view.snap_to_grid   = GetValue(mUI.chkSnapToGrid);
    view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);

    const auto focus_value = mMouseTool->GetZoomFocus(view);
    if (!focus_value)
        return;
    const auto focus = focus_value.value();

    // how many times the edit view is magnified.
    constexpr auto Zoom = 4.0f;

    const auto size = static_cast<float>(rect.width());
    const auto half = size * 0.5f;

    gfx::Painter painter;
    painter.SetDevice(device);
    painter.SetViewport(rect.x(), rect.y(), rect.width(), rect.height());
    painter.SetSurfaceSize(mUI.widget->width(), mUI.widget->height());
    painter.SetPixelRatio({1.0f, 1.0f});
    painter.SetProjectionMatrix(gfx::MakeOrthographicProjection(0, size, 0.0f, size, -1000.0f, 1000.0f));

    {
        gfx::Transform model;
        model.Resize(size, size);
        painter.Draw(gfx::Rectangle(), model, gfx::CreateMaterialFromColor(gfx::Color4f(gfx::Color::Black, 1.0f)));
    }

    // the tile material, the same that is in the edit view but magnified so that
    // the focus point is in the center.
    if (GetValue(mUI.chkShowBlueprint) && mBlueprint)
    {
        gfx::Transform model;
        model.Resize(main_rect.width() * Zoom, main_rect.height() * Zoom);
        model.MoveTo(half - focus.x * Zoom, half - focus.y * Zoom);
        painter.Draw(gfx::Rectangle(), model, *mBlueprint);
    }

    // the precise position indicator. The crosshair lines and a box that is
    // exactly one pixel of the edit view.
    gfx::DebugDrawLine(painter, gfx::FPoint(0.0f, half), gfx::FPoint(size, half), gfx::Color::HotPink, 1.0f);
    gfx::DebugDrawLine(painter, gfx::FPoint(half, 0.0f), gfx::FPoint(half, size), gfx::Color::HotPink, 1.0f);
    {
        gfx::Transform model;
        model.Resize(Zoom, Zoom);
        model.MoveTo(half - Zoom * 0.5f, half - Zoom * 0.5f);
        painter.Draw(gfx::Rectangle(gfx::SimpleShapeStyle::Outline), model,
                     gfx::CreateMaterialFromColor(gfx::Color::Yellow));
    }

    // the position in the normalized 2D tile coordinates.
    gfx::FRect text;
    text.Move(5.0f, size - 20.0f);
    text.Resize(size - 5.0f, 15.0f);
    gfx::DrawTextRect(painter,
        base::FormatString("X=%1 Y=%2", focus.x / view.width, focus.y / view.height),
        "app://fonts/OpenSans-Regular.ttf", 12, text, gfx::Color::White,
        gfx::TextAlign::AlignLeft | gfx::TextAlign::AlignVCenter);

    PaintViewRect(rect, base::FormatString("Zoom %1x", static_cast<int>(Zoom)), device);
}

void ShapeWidget::PaintViewRect(const QRect& rect, const app::AnyString& name, gfx::Device* device) const
{
    const auto widget_width  = mUI.widget->width();
    const auto widget_height = mUI.widget->height();
    const auto view_width = static_cast<float>(rect.width());
    const auto view_height = static_cast<float>(rect.height());

    gfx::Painter painter;
    painter.SetDevice(device);
    painter.SetViewport(rect.x(), rect.y(), rect.width(), rect.height());
    painter.SetSurfaceSize(widget_width, widget_height);
    painter.SetPixelRatio({1.0f, 1.0f});
    painter.SetProjectionMatrix(gfx::MakeOrthographicProjection(0, view_width, 0.0f, view_height, -1000.0f, 1000.0f));

    gfx::Transform model;
    // a little tweak for OpenGL on windows that would not otherwise rasterize
    // the bottom and right edges
    model.Resize(view_width-2.0f, view_height-2.0f);
    model.Translate(1.0f, 1.0f);
    const auto mouse_pos_widget = mUI.widget->mapFromGlobal(QCursor::pos());
    const auto outline_color = rect.contains(mouse_pos_widget) ? gfx::Color::Green : gfx::Color::DarkGray;
    painter.Draw(gfx::Rectangle(gfx::SimpleShapeStyle::Outline), model,
                 gfx::CreateMaterialFromColor(outline_color));

    gfx::FRect text;
    text.Move(5.0f, 5.0f);
    text.Resize(rect.width() - 5.0f, 10.0f);
    gfx::DrawTextRect(painter, name, "app://fonts/OpenSans-Regular.ttf", 14, text,
        gfx::Color::DarkGray, gfx::TextAlign::AlignLeft | gfx::TextAlign::AlignVCenter);
}

void ShapeWidget::OnMousePress(QMouseEvent* mickey)
{
    const auto& rect = GetMainRenderRect();

    const bool shift = mickey->modifiers() & Qt::ShiftModifier;
    const bool ctrl = mickey->modifiers() & Qt::ControlModifier;
    const auto btn = mickey->button();
    const auto mesh_type = GetMeshType();

    if (rect.contains(mickey->pos()))
    {
        const float width  = rect.width();
        const float height = rect.height();
        const float xoffset = rect.x();
        const float yoffset = rect.y();
        const auto& point = mickey->pos() - QPoint(xoffset, yoffset);

        if (mMainView == ViewType::EditView)
        {
            if (btn == Qt::MouseButton::LeftButton && !mMouseTool)
            {
                // try secondary picking.
                if (!mMouseTool)
                {
                    // first pick vertex.
                    auto pick_mode = PickMode::Sticky;
                    if (shift)
                        pick_mode = PickMode::Cycling;

                    if (mesh_type == MeshType::Simple2DRenderMesh)
                        PickVertex2D<gfx::Vertex2D>(point, width, height, pick_mode);
                    else if (mesh_type == MeshType::Simple2DShardEffectMesh)
                        PickVertex2D<gfx::ShardVertex2D>(point, width, height, pick_mode);
                    else if (IsPerceptualMeshType(mesh_type))
                        PickVertex2D<gfx::Perceptual3DVertex>(point, width, height, pick_mode);
                    else BUG("Unhandled mesh type.");

                    // if we didn't pick any vertex then try picking a surface.
                    if (mSelectedVertex == InvalidIndex)
                    {
                        if (mesh_type == MeshType::Simple2DRenderMesh)
                            PickSurface2D<gfx::Vertex2D>(point, width, height);
                        else if (mesh_type == MeshType::Simple2DShardEffectMesh)
                            PickSurface2D<gfx::ShardVertex2D>(point, width, height);
                        else if (IsPerceptualMeshType(mesh_type))
                            PickSurface2D<gfx::Perceptual3DVertex>(point, width, height);
                        else BUG("Unhandled mesh type.");
                    }
                }
            }
        }
        else if (mMainView == ViewType::LitView && btn == Qt::MouseButton::LeftButton)
        {
            if (IsPerceptualMeshType(mesh_type))
            {
                if (mLightType == LightType::Point || mLightType == LightType::Spot)
                    mMouseTool = std::make_unique<MoveAxonometricLightTool>(mState);
            }
        }

        if (mMouseTool)
        {
            MouseTool::ViewState view;
            view.grid   = GetValue(mUI.cmbGrid);
            view.snap_to_grid   = GetValue(mUI.chkSnapToGrid);
            view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
            view.width  = width;
            view.height = height;
            mMouseTool->MousePress(mickey, point, view);
        }
    }
    else
    {
        if (IsPerceptualMeshType(mesh_type))
        {
            const auto& lit = GetLitRenderRect();
            const auto& v3d = GetAxo3DRenderRect();
            if (lit.contains(mickey->pos()))
            {
                if (mMainView == ViewType::LitView)
                    mMainView = ViewType::EditView;
                else mMainView = ViewType::LitView;
            }
            else if (v3d.contains(mickey->pos()))
            {
                if (mMainView == ViewType::Axo3DView)
                    mMainView = ViewType::EditView;
                else mMainView = ViewType::Axo3DView;
            }
        }
    }
}

void ShapeWidget::OnMouseRelease(QMouseEvent* mickey)
{
    const auto& rect = GetMainRenderRect();
    const float xoffset = rect.x();
    const float yoffset = rect.y();
    const float width  = rect.width();
    const float height = rect.height();
    const auto& point = mickey->pos() - QPoint(xoffset, yoffset);
    const auto btn = mickey->button();

    const auto mesh_type = GetMeshType();

    if (!mMouseTool && btn == Qt::MouseButton::RightButton)
    {
        if (mMainView == ViewType::Axo3DView)
        {
            GfxMenu menu;
            menu.AddAction("Toggle Wireframe", [this]() { mWireframe = !mWireframe; });
            mUI.widget->OpenContextMenu(mickey->pos(), std::move(menu));
        }
        else if (mMainView == ViewType::LitView)
        {
            GfxMenu menu;

            GfxMenu light_type_menu;
            light_type_menu.SetText("Light Type");
            light_type_menu.SetIcon(QIcon("icons:light.png"));
            light_type_menu.AddAction("Point",       [this]() { mLightType = LightType::Point;  });
            light_type_menu.AddAction("Spot",        [this]() { mLightType = LightType::Spot; });
            light_type_menu.AddAction("Directional", [this]() { mLightType = LightType::Directional; });
            light_type_menu.AddAction("Off",         [this]() { mLightType = LightType::None; });
            menu.AddSubMenu(std::move(light_type_menu));

            GfxMenu light_dir_menu;
            light_dir_menu.SetText("Light Direction");
            light_dir_menu.SetIcon(QIcon("icons:vector.png"));
            light_dir_menu.AddAction("Left",     [this]() { mState.axonometric_light_direction = glm::vec3 {-1.0f,  0.0f,  0.0f}; });
            light_dir_menu.AddAction("Right",    [this]() { mState.axonometric_light_direction = glm::vec3 { 1.0f,  0.0f,  0.0f}; });
            light_dir_menu.AddAction("Up",       [this]() { mState.axonometric_light_direction = glm::vec3 { 0.0f,  0.0f, -1.0f}; });
            light_dir_menu.AddAction("Down",     [this]() { mState.axonometric_light_direction = glm::vec3 { 0.0f,  0.0f,  1.0f}; });
            light_dir_menu.AddAction("Forward",  [this]() { mState.axonometric_light_direction = glm::vec3 { 0.0f,  1.0f,  0.0f}; });
            light_dir_menu.AddAction("Backward", [this]() { mState.axonometric_light_direction = glm::vec3 { 0.0f, -1.0f,  0.0f}; });
            menu.AddSubMenu(std::move(light_dir_menu));

            menu.AddAction("Reset Light Position", QIcon("icons:reset.png"), [this]() {
                mState.axonometric_light_position = glm::vec3 {0.5f, 0.5f, -0.5f };
            });
            menu.AddAction("Reset Light Direction", QIcon("icons:reset.png"), [this]() {
               mState.axonometric_light_direction = glm::vec3 { 0.0f, 0.0f, 1.0f };
            });
            mUI.widget->OpenContextMenu(mickey->pos(), std::move(menu));
        }
        else if (mMainView == ViewType::EditView)
        {
            const auto have_selected_vertex = mSelectedVertex != InvalidIndex;
            const auto have_selected_surface = mSelectedCommand != InvalidIndex;

            GfxMenu menu;

            if (have_selected_surface)
            {
                if (IsPerceptualMeshType(mesh_type))
                {
                    GfxMenu orient_surface_menu;
                    orient_surface_menu.SetEnabled(have_selected_surface);
                    orient_surface_menu.SetText("Orient Surface Normal");
                    orient_surface_menu.AddAction("Orient normal to +X", GetOrientNormalIcon(mesh_type, "pos_x"), [this]() {
                        SetSelectedSurfaceNormal({1.0f, 0.0f, 0.0f});
                    })->setEnabled(have_selected_surface);
                    orient_surface_menu.AddAction("Orient normal to -X", GetOrientNormalIcon(mesh_type, "neg_x"), [this]() {
                        SetSelectedSurfaceNormal({-1.0f, 0.0f, 0.0f});
                    })->setEnabled(have_selected_surface);
                    orient_surface_menu.AddAction("Orient normal to +Y", GetOrientNormalIcon(mesh_type, "pos_y"), [this]() {
                        SetSelectedSurfaceNormal({0.0f, 1.0f, 0.0f});
                    })->setEnabled(have_selected_surface);
                    orient_surface_menu.AddAction("Orient normal to -Y", GetOrientNormalIcon(mesh_type, "neg_y"), [this]() {
                        SetSelectedSurfaceNormal({0.0f, -1.0f, 0.0f});
                    })->setEnabled(have_selected_surface);
                    orient_surface_menu.AddAction("Orient normal to +Z", GetOrientNormalIcon(mesh_type, "pos_z"), [this]() {
                        SetSelectedSurfaceNormal({0.0f, 0.0f, -1.0f});
                    })->setEnabled(have_selected_surface);
                    orient_surface_menu.AddAction("Orient normal to -Z", GetOrientNormalIcon(mesh_type, "neg_z"), [this]() {
                        SetSelectedSurfaceNormal({0.0f, 0.0f, 1.0f});
                    })->setEnabled(have_selected_surface);
                    menu.AddSubMenu(std::move(orient_surface_menu));

                    menu.AddAction("Compute Surface Normal", [this]() {
                        ComputeSelectedSurfaceNormal();
                    });

                    menu.AddAction("Flip Surface Normal", [this]() {
                        FlipSelectedSurfaceNormal();
                    });

                } // axonometric mesh

                menu.AddAction("Lock Surface Vertices", [this]() {
                    const auto cmd = mState.builder->GetDrawCommand(mSelectedCommand);
                    for (size_t i=0; i<cmd.count; ++i) {
                        const auto vertex_index = cmd.offset + i;
                        mState.builder->SetVertexFlag(vertex_index, gfx::VertexFlags::Locked, true);
                        mState.table->RefreshVertex(vertex_index);
                    }
                });

                menu.AddAction("Unlock Surface Vertices", [this]() {
                    const auto cmd = mState.builder->GetDrawCommand(mSelectedCommand);
                    for (size_t i=0; i<cmd.count; ++i) {
                        const auto vertex_index = cmd.offset + i;
                        mState.builder->SetVertexFlag(vertex_index, gfx::VertexFlags::Locked, false);
                        mState.table->RefreshVertex(vertex_index);
                    }
                });

                menu.AddAction("Delete Surface", QIcon("icons:delete.png"), [this]() {
                    mState.table->EraseSurface(mSelectedCommand);
                    mSelectedCommand = InvalidIndex;
                    mSelectedVertex = InvalidIndex;
                    ClearSelection(mUI.tableView);

                    if (mState.builder->GetVertexCount() == 0)
                        SetEnabled(mUI.actionClear, false);
                });
            }
            else if (have_selected_vertex)
            {
                if (IsPerceptualMeshType(mesh_type))
                {
                    GfxMenu orient_vertex_menu;
                    orient_vertex_menu.SetEnabled(have_selected_vertex);
                    orient_vertex_menu.SetText("Orient Vertex Normal");
                    orient_vertex_menu.AddAction("Orient normal to +X", GetOrientNormalIcon(mesh_type, "pos_x"), [this]() {
                        SetSelectedVertexNormal({1.0f, 0.0f, 0.0f});
                    })->setEnabled(have_selected_vertex);
                    orient_vertex_menu.AddAction("Orient normal to -X", GetOrientNormalIcon(mesh_type, "neg_x"), [this]() {
                        SetSelectedVertexNormal({-1.0f, 0.0f, 0.0f});
                    })->setEnabled(have_selected_vertex);
                    orient_vertex_menu.AddAction("Orient normal to +Y", GetOrientNormalIcon(mesh_type, "pos_y"), [this]() {
                        SetSelectedVertexNormal({0.0f, 1.0f, 0.0f});
                    })->setEnabled(have_selected_vertex);
                    orient_vertex_menu.AddAction("Orient normal to -Y", GetOrientNormalIcon(mesh_type, "neg_y"), [this]() {
                        SetSelectedVertexNormal({0.0f, -1.0f, 0.0f});
                    })->setEnabled(have_selected_vertex);
                    orient_vertex_menu.AddAction("Orient normal to +Z", GetOrientNormalIcon(mesh_type, "pos_z"), [this]() {
                        SetSelectedVertexNormal({0.0f, 0.0f, -1.0f});
                    })->setEnabled(have_selected_vertex);
                    orient_vertex_menu.AddAction("Orient normal to -Z", GetOrientNormalIcon(mesh_type, "neg_z"), [this]() {
                        SetSelectedVertexNormal({0.0f, 0.0f, 1.0f});
                    })->setEnabled(have_selected_vertex);
                    menu.AddSubMenu(std::move(orient_vertex_menu));
                }

                menu.AddAction("Insert Vertex Before", [this]() {
                    InsertVertex(InsertionPoint::Before);
                })->setEnabled(CanInsertVertex());
                menu.AddAction("Insert Vertex After", [this]() {
                    InsertVertex(InsertionPoint::After);
                })->setEnabled(CanInsertVertex());

                const auto locked = mState.builder->TestVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked);
                if (locked)
                {
                    menu.AddAction("Unlock Vertex", [this]() {
                        mState.builder->SetVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked, false);
                        mState.table->RefreshVertex(mSelectedVertex);
                        NOTE("Unlock vertex %1", mSelectedVertex);
                    });
                }
                else
                {
                    menu.AddAction("Lock Vertex", QIcon("icons:lock.png"), [this]() {
                        mState.builder->SetVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked, true);
                        mState.table->RefreshVertex(mSelectedVertex);
                        NOTE("Lock vertex %1", mSelectedVertex);
                    });
                }

                menu.AddAction("Delete Vertex", QIcon("icons:delete.png"), [this]() {
                    mState.table->EraseVertex(mSelectedVertex);
                    mSelectedVertex = InvalidIndex;
                    ClearSelection(mUI.tableView);
                    if (mState.builder->GetVertexCount() == 0)
                        SetEnabled(mUI.actionClear, false);
                });
            }
            else
            {
                if (IsPerceptualMeshType(mesh_type))
                {
                    menu.AddAction("Start New 3D Surface", QIcon("icons32:cube.png"), [this]() {
                        QTimer::singleShot(0, this, &ShapeWidget::on_actionNewSurface3D_triggered);
                    });
                }
                else
                {
                    menu.AddAction("Start New Triangle Fan", QIcon("icons32:triangle_fan.png"), [this]() {
                        QTimer::singleShot(0, this, &ShapeWidget::on_actionNewTriangleFan_triggered);
                    });
                    menu.AddAction("Start New Triangle Strip", QIcon("icons32:triangle_fan.png"), [this]() {
                        QTimer::singleShot(0, this, &ShapeWidget::on_actionNewTriangleStrip_triggered);
                    });
                }
                menu.AddSeparator();
                menu.AddAction("Clear Vertices", QIcon("icons:clear.png"), [this]() {
                    on_actionClear_triggered();
                });
            }

            menu.AddSeparator();

            GfxMenu view_menu;
            view_menu.SetText("View");
            view_menu.SetIcon(mHamburger->icon());
            view_menu.AddActions(mHamburger->actions());

            GfxMenu grid_menu;
            grid_menu.SetText("Grid");
            grid_menu.SetIcon(QIcon("icons32:guidegrid.png"));
            grid_menu.AddAction("10x10",   [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid10x10); });
            grid_menu.AddAction("20x20",   [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid20x20); });
            grid_menu.AddAction("50x50",   [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid50x50); });
            grid_menu.AddAction("100x100", [this]() { SetValue(mUI.cmbGrid, GridDensity::Grid100x100); });

            menu.AddSubMenu(std::move(view_menu));
            menu.AddSeparator();
            menu.AddSubMenu(std::move(grid_menu));
            mUI.widget->OpenContextMenu(mickey->pos(), std::move(menu));
        }
    }

    if (mMouseTool)
    {
        MouseTool::ViewState view;
        view.grid   = GetValue(mUI.cmbGrid);
        view.snap_to_grid   = GetValue(mUI.chkSnapToGrid);
        view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
        view.width  = width;
        view.height = height;
        if (mMouseTool->MouseRelease(mickey, point, view))
        {
            mMouseTool.reset();
            mState.vertex_alpha = 1.0f;
        }
    }
}

void ShapeWidget::OnMouseMove(QMouseEvent* mickey)
{
    const auto& rect = GetMainRenderRect();
    const float xoffset = rect.x();
    const float yoffset = rect.y();
    const float width  = rect.width();
    const float height = rect.height();
    const auto& point = mickey->pos() - QPoint(xoffset, yoffset);

    if (mMouseTool)
    {
        MouseTool::ViewState view;
        view.grid   = GetValue(mUI.cmbGrid);
        view.snap_to_grid   = GetValue(mUI.chkSnapToGrid);
        view.snap_to_vertex = GetValue(mUI.chkSnapToVertex);
        view.width  = width;
        view.height = height;
        mMouseTool->MouseMove(mickey, point, view);
    }
    else
    {
        const auto mesh_type = GetMeshType();
        if (mesh_type == MeshType::Simple2DRenderMesh)
            HoverVertex2D<gfx::Vertex2D>(point, width, height);
        else if (mesh_type == MeshType::Simple2DShardEffectMesh)
            HoverVertex2D<gfx::ShardVertex2D>(point, width, height);
        else if (IsPerceptualMeshType(mesh_type))
            HoverVertex2D<gfx::Perceptual3DVertex>(point, width, height);
        else BUG("Unhandled mesh type.");
    }
}

void ShapeWidget::OnMouseDoubleClick(QMouseEvent* mickey)
{

}

void ShapeWidget::OnMouseWheel(QWheelEvent* wheel)
{
    const auto mesh_type = GetMeshType();

    if (mMainView == ViewType::EditView)
    {
        const auto ctrl = wheel->modifiers() & Qt::ControlModifier;
        if (ctrl)
        {
            constexpr GridDensity grid_density_index[] = {
                GridDensity::Grid10x10,
                GridDensity::Grid20x20,
                GridDensity::Grid50x50,
                GridDensity::Grid100x100
            };
            const GridDensity grid_density = GetValue(mUI.cmbGrid);

            int grid_index = 0;
            for (grid_index=0; grid_index<4; ++grid_index)
            {
                if (grid_density_index[grid_index] == grid_density)
                    break;
            }

            const QPoint& num_degrees = wheel->angleDelta() / 8;
            const QPoint& num_steps = num_degrees / 15;

            const auto step = num_steps.y() < 0 ? 1 : -1;
            grid_index = grid_index + step;
            if (grid_index < 0)
                grid_index = 3;
            else if (grid_index == 4)
                grid_index = 0;

            SetValue(mUI.cmbGrid, grid_density_index[grid_index]);
        }
    }

    if (IsPerceptualMeshType(mesh_type))
    {
        if (mMainView == ViewType::EditView)
            return ScrollAxonometricVertex<gfx::Perceptual3DVertex>(wheel);
        else if (mMainView == ViewType::LitView)
            return ScrollAxonometricLight(wheel);
    }
}

bool ShapeWidget::OnKeyPressEvent(QKeyEvent* key)
{
    auto SetLight = [this](LightType light) {
        if (mLightType == light)
            mLightType = LightType::None;
        else mLightType = light;
    };

    // let the active tool have the key first.
    if (mMouseTool && !key->isAutoRepeat() && mMouseTool->KeyPress(key->key()))
        return true;

    if (key->key() == Qt::Key_Escape)
    {
        OnEscape();
    }
    else if (key->key() == Qt::Key_Delete)
    {
        // deleting vertices or surfaces while a tool is active could pull the
        // geometry from under the tool.
        if (mMouseTool)
            return true;

        if (mSelectedVertex < mState.builder->GetVertexCount())
        {
            mState.table->EraseVertex(mSelectedVertex);
            mSelectedVertex = InvalidIndex;
            ClearSelection(mUI.tableView);
        }
        else if (mSelectedCommand < mState.builder->GetCommandCount())
        {
            // delete the selected surface and its vertices.
            mState.table->EraseSurface(mSelectedCommand);
            mSelectedCommand = InvalidIndex;
            mSelectedVertex = InvalidIndex;
            ClearSelection(mUI.tableView);
        }

        if (mState.builder->GetVertexCount() == 0)
            mUI.actionClear->setEnabled(false);
    }
    else if (key->key() == Qt::Key_E)
    {

    }
    else if (key->key() == Qt::Key_X)
        mHotkeysPressed.insert(Hotkey::KeyX);
    else if (key->key() == Qt::Key_Y)
        mHotkeysPressed.insert(Hotkey::KeyY);
    else if (key->key() == Qt::Key_Z)
        mHotkeysPressed.insert(Hotkey::KeyZ);
    else if (key->key() == Qt::Key_P)
        SetLight(LightType::Point);
    else if (key->key() == Qt::Key_S)
        SetLight(LightType::Spot);
    else if (key->key() == Qt::Key_D)
        SetLight(LightType::Directional);
    else if (key->key() == Qt::Key_W)
        mWireframe = !mWireframe;
    else return false;

    return true;
}

bool ShapeWidget::OnKeyReleaseEvent(QKeyEvent* key)
{
    if (key->key() == Qt::Key_X)
        mHotkeysPressed.erase(Hotkey::KeyX);
    else if (key->key() == Qt::Key_Y)
        mHotkeysPressed.erase(Hotkey::KeyY);
    else if (key->key() == Qt::Key_Z)
        mHotkeysPressed.erase(Hotkey::KeyZ);
    else return false;

    return true;
}

void ShapeWidget::StartSurface3DTool()
{
    if (!IsPerceptualMeshType(GetMeshType()))
    {
        NOTE("3D surfaces are only available for the axonometric render meshes.");
        SetValue(mUI.actionNewSurface3D, false);
        return;
    }
    mMouseTool = std::make_unique<AddSurface3DTool>(mState);
    // the tool uses the keyboard (axis lock). Starting the tool from the toolbar or the menu
    // leaves the keyboard focus elsewhere so move it to the view.
    mUI.widget->SetFocus();
}

void ShapeWidget::StartTriangleTool(TriangleMode mode)
{
    const auto mesh_type = GetMeshType();
    if (mesh_type == MeshType::Simple2DRenderMesh)
    {
        using ToolType = AddVertex2DTriangleTool<gfx::Vertex2D>;
        mMouseTool = std::make_unique<ToolType>(mState, mode);
    }
    else if (mesh_type == MeshType::Simple2DShardEffectMesh)
    {
        using ToolType = AddVertex2DTriangleTool<gfx::ShardVertex2D>;
        mMouseTool = std::make_unique<ToolType>(mState, mode);
    }
    else if (IsPerceptualMeshType(mesh_type))
    {
        using ToolType = AddVertex2DTriangleTool<gfx::Perceptual3DVertex>;
        mMouseTool = std::make_unique<ToolType>(mState, mode);
    } else BUG("Missing mesh type handling.");
}

template<typename VertexType>
void ShapeWidget::PaintVertices2D(gfx::Painter& painter) const
{
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    const auto& rect = GetViewRect(ViewType::EditView);
    const float width  = rect.width();
    const float height = rect.height();

    const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());

    for (size_t i = 0; i < mState.builder->GetVertexCount(); ++i)
    {
        const auto& vert = builder->GetVertex(i);
        const auto x = width * vert.aPosition.x;
        const auto y = height * -vert.aPosition.y;

        gfx::Transform model;
        model.Resize(15, 15);
        model.MoveTo(x, y);
        model.Translate(-7.5, -7.5);

        if (IsSelected(i))
        {
            painter.Draw(gfx::Circle(gfx::Circle::Style::Outline), model, gfx::CreateMaterialFromColor(gfx::Color::Green));
            if (!mMouseTool)
            {
                const auto time = fmod(base::GetTime(), 1.5) / 1.5;
                const auto size = 15.0f + time * 50.0f;
                gfx::Transform model;
                model.Resize(size, size);
                model.MoveTo(x, y);
                model.Translate(-size*0.5f, -size*0.5f);
                painter.Draw(gfx::Rectangle(gfx::Rectangle::Style::Outline), model,
                    gfx::CreateMaterialFromColor(gfx::Color::Green, mState.vertex_alpha));
            }
        }
        else if (IsHovered(i))
        {
            painter.Draw(gfx::Circle(gfx::Circle::Style::Outline), model,
                gfx::CreateMaterialFromColor(gfx::Color::Yellow, mState.vertex_alpha));
        }
        else
        {
            painter.Draw(gfx::Circle(gfx::Circle::Style::Outline), model,
                gfx::CreateMaterialFromColor(gfx::Color::HotPink, mState.vertex_alpha));
        }
    }
}

template<typename VertexType>
void ShapeWidget::PaintVertices25D(gfx::Painter& painter) const
{
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    const auto& rect = GetViewRect(ViewType::EditView);
    const float width  = rect.width();
    const float height = rect.height();
    const bool show_normals = GetValue(mUI.chkShowNormals);

    const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());

    const auto tile_base_size = mAxonometricTileBaseSize;

    gfx::Painter tile_painter;
    tile_painter.SetDevice(painter.GetDevice());
    tile_painter.SetViewport(painter.GetViewport());
    tile_painter.SetSurfaceSize(painter.GetSurfaceSize());
    ConfigureTilePainter(tile_painter);

    for (size_t i = 0; i < mState.builder->GetVertexCount(); ++i)
    {
        const auto& vertex = builder->GetVertex(i);
        const auto x = width * vertex.aPosition.x;
        const auto y = height * -vertex.aPosition.y;

        gfx::Transform model;
        model.Resize(15.0f, 15.0f);
        model.MoveTo(x, y);
        model.Translate(-7.5, -7.5);

        if (IsSelected(i))
        {
            painter.Draw(gfx::Circle(gfx::Circle::Style::Outline), model, gfx::CreateMaterialFromColor(gfx::Color::Green));

            // local offset is normalized and expressed in multiples of the tile size.
            // so always remember to multiple the local offset by the desired tile size
            // to express the coordinate in the current tile space units.
            const auto& local_offset = gfx::ToVec(vertex.aLocalOffset);

            gfx::Transform tile_vertex;
            tile_vertex.Resize(10.0f, 10.0f, 10.0f);
            tile_vertex.MoveTo(-tile_base_size.x, -tile_base_size.y, 0.0f);
            tile_vertex.Translate(tile_base_size * local_offset);
            //tile_painter.Draw(gfx::Sphere(), tile_vertex, gfx::CreateMaterialFromColor(gfx::Color::White));

            gfx::Transform line;
            line.MoveTo(-tile_base_size.x, -tile_base_size.y, 0.0f);
            tile_painter.Draw(gfx::LineBatch3D(
                { local_offset.x * tile_base_size.x, 0.0f, local_offset.z * tile_base_size.z },
                { local_offset.x * tile_base_size.x, tile_base_size.y, local_offset.z * tile_base_size.z }), line,
                gfx::CreateMaterialFromColor(gfx::Color::Green), 2.0f);

            tile_painter.Draw(gfx::LineBatch3D(
                { 0.0f, local_offset.y * tile_base_size.y, local_offset.z * tile_base_size.z },
                { tile_base_size.x, local_offset.y * tile_base_size.y, local_offset.z * tile_base_size.z }), line,
                gfx::CreateMaterialFromColor(gfx::Color::Red), 2.0f);

            if (!mMouseTool)
            {
                const auto time = fmod(base::GetTime(), 1.5) / 1.5;
                const auto size = 15.0f + time * 50.0f;
                gfx::Transform model;
                model.Resize(size, size);
                model.MoveTo(x, y);
                model.Translate(-size*0.5f, -size*0.5f);
                painter.Draw(gfx::Rectangle(gfx::Rectangle::Style::Outline), model, gfx::CreateMaterialFromColor(gfx::Color::Green));
            }

            if (mState.axonometric_vertex_pixel_data)
            {
                const auto& value = mState.axonometric_vertex_pixel_data.value();
                gfx::Transform model;
                model.Resize(15.0f, 15.0f);
                model.MoveTo(value.pixel_position.x(), value.pixel_position.y());
                model.Translate(-7.5f, -7.5f);
                painter.Draw(gfx::Circle(), model, gfx::CreateMaterialFromColor(gfx::Color::HotPink));

#if 0
                // debug drawing to check whether the edge lines
                // are lining up in the right place
                gfx::DebugDrawLine(painter, ToGfx(value.right_edge_start), ToGfx(value.right_edge_end), gfx::Color::Green);
                gfx::DebugDrawLine(painter, ToGfx(value.left_edge_start), ToGfx(value.left_edge_end), gfx::Color::Red);
#endif
            }
        }
        else if (IsHovered(i))
        {
            painter.Draw(gfx::Circle(gfx::Circle::Style::Outline), model,
                gfx::CreateMaterialFromColor(gfx::Color::Yellow, mState.vertex_alpha));
        }
        else
        {
            painter.Draw(gfx::Circle(gfx::Circle::Style::Outline), model,
                gfx::CreateMaterialFromColor(gfx::Color::HotPink, mState.vertex_alpha));
        }

        if (show_normals)
        {
            const auto normal = glm::normalize(gfx::ToVec(vertex.aWorldNormal));
            const auto offset = gfx::ToVec(vertex.aLocalOffset);
            const auto line_point_a = glm::vec3 { -tile_base_size.x, -tile_base_size.y, 0.0f } +
                                      tile_base_size * offset;
            const auto line_point_b = line_point_a + normal * 50.0f;
            // visualize the normal direction with a color. The normal's x, y, z components
            // map to r, g, b. The absolute value is used so that the negative directions
            // aren't clamped to black (and invisible).
            const auto normal_color = gfx::Color4f(std::abs(normal.x), std::abs(normal.y), std::abs(normal.z), mState.vertex_alpha);
            gfx::Transform model;
            tile_painter.Draw(gfx::LineBatch3D(line_point_a, line_point_b), model,
                gfx::CreateMaterialFromColor(normal_color), 2.0f);
        }
    }
}


template<typename VertexType>
void ShapeWidget::PickVertex2D(const QPoint& pick_point, float width, float height, PickMode mode)
{
    DEBUG("Pick vertex with mode '%1'", mode);

    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;
    using ToolType = MoveVertex2DTool<VertexType>;

    const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());

    const auto previous_selection = mSelectedVertex;

    mSelectedVertex = InvalidIndex;
    if (mPickingCandidates.empty())
    {
        ClearSelection(mUI.tableView);
        return;
    }

    if (mode == PickMode::Normal || mode == PickMode::Sticky)
    {
        if (mode == PickMode::Sticky)
        {
            for (const auto& p : mPickingCandidates)
            {
                if (p.index == previous_selection)
                {
                    mSelectedVertex = p.index;
                    break;
                }
            }
        }
        if (mSelectedVertex == InvalidIndex)
        {
            auto smallest_distance = mPickingCandidates[0].distance;
            mSelectedVertex = mPickingCandidates[0].index;
            for (size_t i=1; i<mPickingCandidates.size(); ++i)
            {
                if (mPickingCandidates[i].distance < smallest_distance)
                {
                    smallest_distance = mPickingCandidates[i].distance;
                    mSelectedVertex = mPickingCandidates[i].index;
                }
            }
        }
    }
    else if (mode == PickMode::Cycling)
    {
        const auto index = (mPickingIndex++) % mPickingCandidates.size();
        mSelectedVertex = mPickingCandidates[index].index;
    }
    ASSERT(mSelectedVertex != InvalidIndex);
    ASSERT(mSelectedVertex < builder->GetVertexCount());

    // for the perceptual meshes the 3D coordinate is always what's manipulated.
    // the 2D position is derived from the 3D coordinate.
    if constexpr (std::is_same_v<VertexType, gfx::Perceptual3DVertex>)
        mMouseTool = std::make_unique<MapAxonometric25DVertexTool<VertexType>>(mState, mSelectedVertex);
    else mMouseTool = std::make_unique<ToolType>(mState, mSelectedVertex);
    SelectRow(mUI.tableView, mSelectedVertex);
}

template<typename VertexType>
void ShapeWidget::HoverVertex2D(const QPoint& pick_point, float width, float height)
{
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());

    mPickingCandidates.clear();
    mPickingIndex = 0;

    // select a vertex based on proximity to the click point.
    for (size_t i=0; i<mState.builder->GetVertexCount(); ++i)
    {
        const auto& vertex = builder->GetVertex(i);
        const auto x = width * vertex.aPosition.x;
        const auto y = height * -vertex.aPosition.y;
        const auto r = QPoint(x, y) - pick_point;
        const auto distance = std::sqrt(r.x() * r.x() + r.y() * r.y());
        if (distance <= 10.0f)
        {
            PickCandidate pc;
            pc.distance = distance;
            pc.index = i;
            pc.tangent = atan2(r.y(), r.x());
            mPickingCandidates.push_back(pc);
        }
    }

    std::sort(mPickingCandidates.begin(), mPickingCandidates.end(), [](const auto& a, const auto& b) {
        return a.tangent < b.tangent;
    });
}

template<typename VertexType>
void ShapeWidget::PickSurface2D(const QPoint& pick_point, float width, float height)
{
    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());

    const auto& commands = mState.builder->GetDrawCommandBuffer();
    const gfx::VertexStream vertices(mState.builder->GetEditVertexLayout(),
        mState.builder->GetEditVertexBufferPtr(),
        mState.builder->GetEditVertexBufferSize());

    struct Point {
        float x, y;
    };
    const Point pt {
        static_cast<float>(pick_point.x()),
        static_cast<float>(pick_point.y()) };

    mSelectedCommand = InvalidIndex;

    const gfx::TriangleIterator triangles(commands, vertices);
    for (size_t i=0; i<triangles.GetCount(); ++i)
    {
        const auto& triangle = triangles.GetTriangle(i);
        const auto& vertex0 = builder->GetVertex(triangle.i0);
        const auto& vertex1 = builder->GetVertex(triangle.i1);
        const auto& vertex2 = builder->GetVertex(triangle.i2);

        const Point p0 { width * vertex0.aPosition.x, height * -vertex0.aPosition.y };
        const Point p1 { width * vertex1.aPosition.x, height * -vertex1.aPosition.y };
        const Point p2 { width * vertex2.aPosition.x, height * -vertex2.aPosition.y };

        if (base::TestPointTriangle(pt, p0, p1, p2))
        {
            mSelectedCommand = triangle.cmd_index;
            break;
        }
    }
    if (mSelectedCommand != InvalidIndex)
    {
        DEBUG("Picked surface cmd %1", mSelectedCommand);
        if constexpr (std::is_same_v<VertexType, gfx::Perceptual3DVertex>)
            mMouseTool = std::make_unique<MoveSurface3DTool>(mState, mSelectedCommand);
        else mMouseTool = std::make_unique<MoveSurface2DTool<VertexType>>(mState, mSelectedCommand);
    }
}

void ShapeWidget::InsertVertex(InsertionPoint where)
{
    const auto mesh_type = GetMeshType();
    if (mesh_type == MeshType::Simple2DRenderMesh)
        InsertVertex2D<gfx::Vertex2D>(where);
    else if (mesh_type == MeshType::Simple2DShardEffectMesh)
        InsertVertex2D<gfx::ShardVertex2D>(where);
    else if (IsPerceptualMeshType(mesh_type))
        InsertVertex2D<gfx::Perceptual3DVertex>(where);
    else BUG("Missing mesh type handling.");
}

bool ShapeWidget::CanInsertVertex() const
{
    if (mSelectedVertex >= mState.builder->GetVertexCount())
        return false;
    const auto cmd_index = mState.builder->FindDrawCommand(mSelectedVertex);
    // junk vertex that doesn't belong anywhere
    if (cmd_index == std::numeric_limits<size_t>::max())
        return false;

    // degenerate left over triangle ?
    const auto& cmd = mState.builder->GetDrawCommand(cmd_index);
    if (cmd.count < 3)
        return false;
    if (cmd.type != gfx::DrawType::TriangleFan)
        return false;

    return true;
}

template<typename VertexType>
void ShapeWidget::InsertVertex2D(InsertionPoint where)
{
    if (mSelectedVertex >= mState.builder->GetVertexCount())
        return;

    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;
    const auto* builder = dynamic_cast<const BuilderType*>(mState.builder.get());
    const auto vertex_index = mSelectedVertex;
    const auto cmd_index = mState.builder->FindDrawCommand(vertex_index);

    // junk vertex that doesn't belong anywhere
    if (cmd_index == std::numeric_limits<size_t>::max())
        return;

    // degenerate left over triangle ?
    const auto& cmd = mState.builder->GetDrawCommand(cmd_index);
    if (cmd.count < 3)
        return;

    const auto cmd_vertex_count = cmd.count;
    const auto cmd_vertex_offset = cmd.offset;

    // we're going to interpolate between one and two
    // and index_new will be the insertion index
    auto cmd_vertex_index_one = vertex_index - cmd.offset;
    auto cmd_vertex_index_two = 0;
    auto cmd_vertex_index_new = 0;
    if (where == InsertionPoint::After)
    {
        cmd_vertex_index_two = (cmd_vertex_index_one + 1) % cmd_vertex_count;
        cmd_vertex_index_new = cmd_vertex_index_one + 1;
    }
    else if (where == InsertionPoint::Before)
    {
        if (cmd_vertex_index_one == 0)
        {
            cmd_vertex_index_two = cmd_vertex_count - 1;
            cmd_vertex_index_new = cmd_vertex_count;
        }
        else
        {
            cmd_vertex_index_two = cmd_vertex_index_one - 1;
            cmd_vertex_index_new = cmd_vertex_index_one;
        }
    }

    const auto& vertex_one = builder->GetVertex(cmd_vertex_offset + cmd_vertex_index_one);
    const auto& vertex_two = builder->GetVertex(cmd_vertex_offset + cmd_vertex_index_two);
    const auto& vertex_new = gfx::InterpolateVertex(vertex_one, vertex_two, 0.5f);
    mState.table->InsertVertex(vertex_new, cmd_vertex_index_new, cmd_index);
    if (where == InsertionPoint::After)
    {
        mSelectedVertex++;
        SelectRow(mUI.tableView, mSelectedVertex);
    }
}

template<typename VertexType>
void ShapeWidget::ScrollAxonometricVertex(const QWheelEvent* wheel)
{
    if (mSelectedVertex == InvalidIndex)
        return;

    using BuilderType = gfx::tool::PolygonBuilder<VertexType>;

    auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
    if (builder->TestVertexFlag(mSelectedVertex, gfx::VertexFlags::Locked))
    {
        NOTE("Unlock vertex to change axonometric 3D mapping.");
        return;
    }

    const QPoint& num_degrees = wheel->angleDelta() / 8;
    const QPoint& num_steps = num_degrees / 15;

    const auto mods = wheel->modifiers();

    float step = 0.1f;
    if (mState.axonometric_vertex_pixel_data)
    {
        const auto& value = mState.axonometric_vertex_pixel_data.value();
        const auto px_diff = static_cast<int>(value.pixel_distance);
        if (px_diff < 50)
            step = 0.05f;
        if (px_diff < 20)
            step = 0.01f;
        if (px_diff < 5)
            step = 0.005f;
    }
    if (mods & Qt::ShiftModifier)
        step /= 2.0f;

    const auto d = -step * num_steps.y();

    auto& vertex = builder->GetVertex(mSelectedVertex);

    if (base::Contains(mHotkeysPressed, Hotkey::KeyX))
        vertex.aLocalOffset.x += d;
    else if (base::Contains(mHotkeysPressed, Hotkey::KeyY))
        vertex.aLocalOffset.y += d;
    else if (base::Contains(mHotkeysPressed, Hotkey::KeyZ))
        vertex.aLocalOffset.z += d;

    vertex.aLocalOffset.x = math::clamp(0.0f, 1.0f, vertex.aLocalOffset.x);
    vertex.aLocalOffset.y = math::clamp(0.0f, 1.0f, vertex.aLocalOffset.y);
    vertex.aLocalOffset.z = math::clamp(-2.0f, 0.0f, vertex.aLocalOffset.z);

    // the 2D position is always the projection of the 3D coordinate.
    if (mState.axonometric_projection)
    {
        const auto& rect = GetViewRect(ViewType::EditView);
        MouseTool::ViewState view;
        view.width  = rect.width();
        view.height = rect.height();
        const auto position = MouseTool::ProjectToVertexPosition(mState.axonometric_projection.value(),
            glm::vec3 { vertex.aLocalOffset.x, vertex.aLocalOffset.y, vertex.aLocalOffset.z }, view);
        vertex.aPosition.x = position.x;
        vertex.aPosition.y = position.y;
        vertex.aTexCoord.x =  position.x;
        vertex.aTexCoord.y = -position.y;
    }

    mState.table->RefreshVertex(mSelectedVertex);
}

void ShapeWidget::ScrollAxonometricLight(const QWheelEvent* wheel)
{
    const QPoint& num_degrees = wheel->angleDelta() / 8;
    const QPoint& num_steps = num_degrees / 15;
    const float step = 0.1f;
    const float steps = step * num_steps.y();

    if (mLightType == LightType::Point || mLightType == LightType::Spot)
    {
        if (base::Contains(mHotkeysPressed, Hotkey::KeyX))
            mState.axonometric_light_position.x += steps;
        else if (base::Contains(mHotkeysPressed, Hotkey::KeyY))
            mState.axonometric_light_position.y += steps;
        else if (base::Contains(mHotkeysPressed, Hotkey::KeyZ))
            mState.axonometric_light_position.z += steps;
    }
}

ShapeWidget::MeshType ShapeWidget::GetMeshType() const
{
    const auto type = mState.polygon->GetMeshType();
    if (type == gfx::PolygonMeshClass::MeshType::Simple2DRenderMesh)
        return MeshType::Simple2DRenderMesh;
    else if (type == gfx::PolygonMeshClass::MeshType::Simple2DShardEffectMesh)
        return MeshType::Simple2DShardEffectMesh;
    else if (type == gfx::PolygonMeshClass::MeshType::Dimetric2DRenderMesh)
        return MeshType::Dimetric2DRenderMesh;
    else if (type == gfx::PolygonMeshClass::MeshType::Isometric2DRenderMesh)
        return MeshType::Isometric2DRenderMesh;
    else if (type == gfx::PolygonMeshClass::MeshType::Oblique60Deg2DRenderMesh)
        return MeshType::Oblique60Deg2DRenderMesh;
    else BUG("Unhandled mesh type.");
    return MeshType::Simple2DRenderMesh;
}

void ShapeWidget::SetMeshType(MeshType mesh_type)
{
    mState.polygon->ClearContent();

    if (mesh_type == MeshType::Simple2DRenderMesh)
    {
        mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Simple2DRenderMesh);
        mState.polygon->SetVertexLayout(gfx::GetVertexLayout<gfx::Vertex2D>());
    }
    else if (mesh_type == MeshType::Simple2DShardEffectMesh)
    {
        mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Simple2DShardEffectMesh);
        mState.polygon->SetVertexLayout(gfx::GetVertexLayout<gfx::ShardVertex2D>());

    }
    else if (mesh_type == MeshType::Dimetric2DRenderMesh)
    {
        mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Dimetric2DRenderMesh);
        mState.polygon->SetVertexLayout(gfx::GetVertexLayout<gfx::Perceptual3DVertex>());
    }
    else if (mesh_type == MeshType::Isometric2DRenderMesh)
    {
        mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Isometric2DRenderMesh);
        mState.polygon->SetVertexLayout(gfx::GetVertexLayout<gfx::Perceptual3DVertex>());
    }
    else if (mesh_type == MeshType::Oblique60Deg2DRenderMesh)
    {
        mState.polygon->SetMeshType(gfx::PolygonMeshClass::MeshType::Oblique60Deg2DRenderMesh);
        mState.polygon->SetVertexLayout(gfx::GetVertexLayout<gfx::Perceptual3DVertex>());
    }
    else BUG("Unhandled mesh type.");
}

void ShapeWidget::CreateMeshBuilder()
{
    const auto type = GetMeshType();

    if (type == MeshType::Simple2DRenderMesh)
    {
        mState.builder = std::make_unique<gfx::tool::PolygonBuilder2D>();
        mState.table   = std::make_unique<VertexDataTable>(*mState.builder, *mState.polygon);
    }
    else if (type == MeshType::Simple2DShardEffectMesh)
    {
        mState.builder = std::make_unique<gfx::tool::PolygonBuilderShard2D>();
        mState.table   = std::make_unique<VertexDataTable>(*mState.builder, *mState.polygon);

    }
    else if (IsPerceptualMeshType(type))
    {
        mState.builder = std::make_unique<gfx::tool::PolygonBuilderPerceptual3D>();
        mState.table   = std::make_unique<VertexDataTable>(*mState.builder, *mState.polygon);
    }
    else BUG("Unhandled mesh type.");

    mUI.tableView->setModel(mState.table.get());
    // Adwaita theme bugs out and doesn't show the data without this
    // little hack here.
    mState.table->Reset();

    QObject::connect(mUI.tableView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
        [this](const QItemSelection&, const QItemSelection&) {
            const auto row = GetSelectedRow(mUI.tableView);
            mSelectedVertex = row == -1 ? InvalidIndex : row;
        });
}

void ShapeWidget::SetSelectedVertexNormal(const glm::vec3& normal)
{
    if (mSelectedVertex == InvalidIndex)
        return;

    const auto mesh_type = GetMeshType();
    if (IsPerceptualMeshType(mesh_type))
    {
        using BuilderType = gfx::tool::PolygonBuilder<gfx::Perceptual3DVertex>;
        auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());
        auto& vertex = builder->GetVertex(mSelectedVertex);
        vertex.aWorldNormal = gfx::ToVec(normal);

        mState.table->RefreshVertex(mSelectedVertex);
    }
}

void ShapeWidget::SetSelectedSurfaceNormal(const glm::vec3& normal)
{
    if (mSelectedCommand == InvalidIndex)
        return;

    const auto mesh_type = GetMeshType();
    if (IsPerceptualMeshType(mesh_type))
    {
        using BuilderType = gfx::tool::PolygonBuilder<gfx::Perceptual3DVertex>;
        auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());

        const auto& cmd = builder->GetDrawCommand(mSelectedCommand);
        for (size_t i=0; i<cmd.count; ++i)
        {
            const auto vertex_index = cmd.offset + i;
            auto& vertex = builder->GetVertex(vertex_index);
            vertex.aWorldNormal = gfx::ToVec(normal);
            mState.table->RefreshVertex(vertex_index);
        }
    }
}

void ShapeWidget::ComputeSelectedSurfaceNormal()
{
    if (mSelectedCommand == InvalidIndex)
        return;

    const auto mesh_type = GetMeshType();
    if (!IsPerceptualMeshType(mesh_type))
        return;

    using BuilderType = gfx::tool::PolygonBuilder<gfx::Perceptual3DVertex>;
    auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());

    const gfx::VertexStream vertices(builder->GetEditVertexLayout(),
        builder->GetEditVertexBufferPtr(),
        builder->GetEditVertexBufferSize());

    // copy, since the vertex data is modified below.
    const auto cmd = builder->GetDrawCommand(mSelectedCommand);

    // compute the normal from the triangle corners in the perceptual 3D space.
    // The normal is applied to each of the triangle's vertices.
    // Note that the normal direction follows the winding order of the triangle.
    const gfx::TriangleIterator triangles(cmd, vertices, mSelectedCommand);
    std::vector<std::pair<uint32_t, glm::vec3>> normals;
    for (size_t i=0; i<triangles.GetCount(); ++i)
    {
        const auto& triangle = triangles.GetTriangle(i);
        const auto& v0 = builder->GetVertex(triangle.i0);
        const auto& v1 = builder->GetVertex(triangle.i1);
        const auto& v2 = builder->GetVertex(triangle.i2);
        const auto normal = gfx::ComputeNormal(v0.aLocalOffset, v1.aLocalOffset, v2.aLocalOffset);
        if (normal == glm::vec3 {0.0f, 0.0f, 0.0f})
            continue;
        normals.emplace_back(triangle.i0, normal);
        normals.emplace_back(triangle.i1, normal);
        normals.emplace_back(triangle.i2, normal);
    }
    for (const auto& [vertex_index, normal] : normals)
    {
        builder->GetVertex(vertex_index).aWorldNormal = gfx::ToVec(normal);
        mState.table->RefreshVertex(vertex_index);
    }
}

void ShapeWidget::FlipSelectedSurfaceNormal()
{
    if (mSelectedCommand == InvalidIndex)
        return;

    const auto mesh_type = GetMeshType();
    if (!IsPerceptualMeshType(mesh_type))
        return;

    using BuilderType = gfx::tool::PolygonBuilder<gfx::Perceptual3DVertex>;
    auto* builder = dynamic_cast<BuilderType*>(mState.builder.get());

    const auto cmd = builder->GetDrawCommand(mSelectedCommand);
    for (size_t i=0; i<cmd.count; ++i)
    {
        const auto vertex_index = cmd.offset + i;
        auto& vertex = builder->GetVertex(vertex_index);
        vertex.aWorldNormal = gfx::ToVec(-gfx::ToVec(vertex.aWorldNormal));
        mState.table->RefreshVertex(vertex_index);
    }
}

void ShapeWidget::ConfigureTilePainter(gfx::Painter& tile_painter) const
{
    const auto mesh_type = GetMeshType();
    const auto game_view = GetPerceptualGameView(mesh_type);

    const auto ortho_left = static_cast<float>(mAxonometricTextureWidth) / -2.0f;
    const auto ortho_right = static_cast<float>(mAxonometricTextureWidth) / 2.0f;
    const auto ortho_bottom = 0.0f;
    const auto ortho_top = static_cast<float>(mAxonometricTextureHeight); // / 2.0f;

    tile_painter.SetPixelRatio({1.0f, 1.0f});
    tile_painter.SetProjectionMatrix(glm::ortho(ortho_left, ortho_right, ortho_bottom, ortho_top, -10000.0f, 10000.0f));
    auto view_matrix = engine::CreateModelViewMatrix(game_view, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f);
    if (mesh_type == MeshType::Oblique60Deg2DRenderMesh)
    {
        // the tile is drawn in the quadrant (-size, -size) -> (0, 0) of the tile plane.
        // in the dimetric and isometric views the rotation around the Z axis puts the
        // tile center on the vertical center line of the view but in the oblique view
        // there's no such rotation so center the tile horizontally here.
        view_matrix = view_matrix * glm::translate(glm::mat4(1.0f), glm::vec3{mAxonometricTileBaseSize.x * 0.5f, 0.0f, 0.0f});
    }
    tile_painter.SetViewMatrix(view_matrix);
}

QRect ShapeWidget::GetMainRenderRect() const
{
    const auto widget_width  = mUI.widget->width() - Margin * 2;
    const auto widget_height = mUI.widget->height() - Margin * 2;
    const auto size = std::min(widget_width, widget_height);
    const auto width = static_cast<float>(size);
    const auto height = static_cast<float>(size);

    const auto small_rect_height = (height - 3 * Margin) / 4;
    const auto small_rect_width  = small_rect_height;
    const auto total_width = small_rect_width + width + Margin;

    auto xoffset = Margin; // + (widget_width - size) / 2;
    auto yoffset = Margin; // + (widget_height - size) / 2;
    if (widget_width > total_width)
        xoffset = (widget_width - total_width) / 2;

    return QRect(xoffset, yoffset, width, height);
}

QRect ShapeWidget::GetLitRenderRect() const
{
    const auto widget_width  = mUI.widget->width() - Margin * 2;
    const auto widget_height = mUI.widget->height() - Margin * 2;
    const auto main_rect = GetMainRenderRect();
    const auto width = widget_width - main_rect.width() - Margin;
    const auto height = (main_rect.height() - 3 * Margin) / 4; // space for 4 previews
    const auto size = std::min(width, height);

    const auto xoffset = Margin + main_rect.x() + main_rect.width();
    const auto yoffset = Margin;
    return QRect(xoffset, yoffset, size, size);
}

QRect ShapeWidget::GetAxo3DRenderRect() const
{
    QRect rect = GetLitRenderRect();
    rect.translate(0, rect.height());
    rect.translate(0, Margin);
    return rect;
}

QRect ShapeWidget::GetZoomRenderRect() const
{
    // the third preview slot under the lit and 3D views.
    QRect rect = GetAxo3DRenderRect();
    rect.translate(0, rect.height());
    rect.translate(0, Margin);
    return rect;
}

QRect ShapeWidget::GetViewRect(ViewType view) const
{
    if (mMainView == ViewType::EditView && view == ViewType::EditView)
        return GetMainRenderRect();
    else if (mMainView == ViewType::EditView && view == ViewType::LitView)
        return GetLitRenderRect();
    else if (mMainView == ViewType::EditView && view == ViewType::Axo3DView)
        return GetAxo3DRenderRect();
    else if (mMainView == ViewType::LitView && view == ViewType::EditView)
        return GetLitRenderRect();
    else if (mMainView == ViewType::LitView && view == ViewType::LitView)
        return GetMainRenderRect();
    else if (mMainView == ViewType::LitView && view == ViewType::Axo3DView)
        return GetAxo3DRenderRect();
    else if (mMainView == ViewType::Axo3DView && view == ViewType::EditView)
        return GetAxo3DRenderRect();
    else if (mMainView == ViewType::Axo3DView && view == ViewType::LitView)
        return GetLitRenderRect();
    else if (mMainView == ViewType::Axo3DView && view == ViewType::Axo3DView)
        return GetMainRenderRect();
    else BUG("Missing view rect mapping handling");
    return QRect();
}

bool ShapeWidget::IsHovered(size_t index) const
{
    for (const auto& candidate : mPickingCandidates)
    {
        if (candidate.index == index)
            return true;
    }
    return false;
}

bool ShapeWidget::IsSelected(size_t index) const
{
    return mSelectedVertex == index;
}

} // namespace
