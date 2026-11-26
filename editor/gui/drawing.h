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
#  include <glm/glm.hpp>
#  include <glm/gtx/matrix_decompose.hpp>
#  include <QtMath>
#include "warnpop.h"

#include <unordered_set>

#include "base/utility.h"
#include "engine/camera.h"
#include "engine/renderer.h"
#include "game/treeop.h"
#include "game/enum.h"
#include "game/entity_node_drawable_item.h"
#include "game/entity_node_text_item.h"
#include "game/entity_node_light.h"
#include "game/spline.h"
#include "game/tilemap.h"
#include "graphics/material.h"
#include "graphics/painter.h"
#include "graphics/transform.h"
#include "graphics/drawable.h"
#include "editor/app/types.h"
#include "editor/gui/nerd.h"

class QWidget;

namespace gui
{

enum class GridDensity {
    Grid10x10   = 10,
    Grid20x20   = 20,
    Grid50x50   = 50,
    Grid100x100 = 100
};

enum class TransformGizmo3D {
    Translate, Rotate, None
};

enum class TransformHandle3D {
    XAxis, YAxis, ZAxis, Reset, None
};

void DrawSplineControlPoint(gfx::Painter& painter, const glm::vec2& pos, bool active);
void DrawSpline(gfx::Painter& painter,
                const game::CurveClass* curve,
                const game::SplineMoverClass* spline,
                const game::EntityNodeClass* coordinate_reference_node, const game::EntityClass& entity);
void DrawLine(gfx::Painter& painter, const glm::vec2& src, const glm::vec2& dst);
void DrawDot(gfx::Painter& painter, const glm::vec2& pos);
void DrawDir(gfx::Painter& painter, const glm::vec2& pos, const glm::vec2& dir);
void DrawDir(gfx::Painter& painter, const glm::vec2& pos, float angle);
void DrawCursorHotspot(gfx::Painter& painter, const glm::vec2& pos);
void DrawBasisVectors(gfx::Painter& painter, gfx::Transform& trans, const glm::vec2& zoom);
void DrawBasisVectors(gfx::Transform& trans, std::vector<engine::DrawPacket>& packets, const glm::vec2& zoom);
void DrawSelectionBox(gfx::Transform& trans, std::vector<engine::DrawPacket>& packets, const gfx::FRect& rect);
void DrawInvisibleItemBox(gfx::Transform& trans, std::vector<engine::DrawPacket>& packets, const gfx::FRect& rect);
void DrawLightIndicator(gfx::Transform& trans, std::vector<engine::DrawPacket>& packets, const gfx::FRect& rect,
    game::SceneProjection projection, bool selected, const glm::vec3& light_position, const glm::vec3& light_direction);
void DrawTranslateGizmo(const game::EntityNodeClass* node, gfx::Transform& trans, std::vector<engine::DrawPacket>& packets,
    game::SceneProjection projection, TransformHandle3D handle);
void DrawRotateGizmo(const game::EntityNodeClass* node, gfx::Transform& trans, std::vector<engine::DrawPacket>& packets,
    game::SceneProjection projection, TransformHandle3D handle);

void DrawEdges(const gfx::Painter& scene_painter,
               const gfx::Painter& window_painter,
               const gfx::Drawable& drawable,
               const gfx::Material& material,
               const glm::mat4& model,
               const std::string& widget_id);

std::string TranslateEnum(GridDensity density);

void SetGridColor(const gfx::Color4f& color);

void DrawCoordinateGrid(gfx::Painter& painter, gfx::Transform& view,
    GridDensity grid,   // grid density setting.
    float zoom,         // overall zoom level
    float xs,
    float ys, // scaling factors for the axis
    unsigned width, // viewport (widget) size
    unsigned height // viewport (widget) size
    );

void DrawCoordinateGrid(
    gfx::Painter& scene,
    gfx::Painter& tile,
    GridDensity grid,   // grid density setting.
    float zoom,         // overall zoom level
    float xs,
    float ys, // scaling factors for the axis
    unsigned width, // viewport (widget) size
    unsigned height, // viewport (widget) size
    engine::GameView view
);
inline void DrawCoordinateGrid(
    gfx::Painter& scene,
    GridDensity grid,
    float zoom,
    float xs, float ys,
    unsigned width, unsigned height)
{
    DrawCoordinateGrid(scene, scene, grid, zoom, xs, ys, width, height, engine::GameView::AxisAligned);
}

// Draw an overlay of viewport illustration. The viewport is the logical
// game viewport that the game can adjust in order to define the view
// into the game world.
void DrawViewport(gfx::Painter& painter, gfx::Transform& view,
    float game_view_width,
    float game_view_height,
    unsigned widget_width,
    unsigned widget_height);

void ShowMessage(const app::AnyString& msg, gfx::Painter& painter);
void ShowMessage(const app::AnyString& msg, const Rect2Df& rect, gfx::Painter& painter, unsigned font_size_px = 14);
void ShowMessage(const app::AnyString& msg, const Point2Df& pos, gfx::Painter& painter, unsigned font_size_px = 14);
void ShowError(const app::AnyString& msg, const Point2Df& pos, gfx::Painter& painter, unsigned font_size_px = 14);
void ShowError(const app::AnyString& msg, const Rect2Df& rect, gfx::Painter& painter, unsigned font_size_px = 14);
void ShowWarning(const app::AnyString& msg, const Point2Df& pos, gfx::Painter& painter, unsigned font_size_px = 14);
void ShowWarning(const app::AnyString& msg, const Rect2Df& rect, gfx::Painter& painter, unsigned font_size_px = 14);
void ShowInstruction(const app::AnyString& msg, const Rect2Df& rect, gfx::Painter& painter, unsigned font_size_px = 20);

void PrintMousePos(const gfx::Transform& view, gfx::Painter& painter, QWidget* widget);

// Print current mouse position inside the widget's viewport mapped
// into the game plane world coordinate.
void PrintMousePos(const glm::mat4& view_to_clip,
                   const glm::mat4& world_to_view,
                   gfx::Painter& painter,
                   QWidget* widget);

template<typename UI, typename State>
void PrintMousePos(const UI& ui, const State& state, gfx::Painter& painter,
                   engine::GameView view = engine::GameView::AxisAligned,
                   engine::Projection proj = engine::Projection::Orthographic)
{
    PrintMousePos(CreateProjectionMatrix(ui, proj),
                  CreateViewMatrix(ui, state, view),
                  painter, ui.widget);
}

template<typename UI, typename State>
void PrintMousePos(const UI& ui, const State& state, gfx::Painter& painter,
                   game::SceneProjection projection)
{
    if (projection == game::SceneProjection::AxisAlignedOrthographic)
        PrintMousePos(ui, state, painter, engine::GameView::AxisAligned, engine::Projection::Orthographic);
    else if (projection == game::SceneProjection::AxisAlignedPerspective)
        PrintMousePos(ui, state, painter, engine::GameView::AxisAligned, engine::Projection::Perspective);
    else if (projection == game::SceneProjection::Dimetric)
        PrintMousePos(ui, state, painter, engine::GameView::Dimetric, engine::Projection::Orthographic);
    else if (projection == game::SceneProjection::Isometric)
        PrintMousePos(ui, state, painter, engine::GameView::Isometric, engine::Projection::Orthographic);
    else BUG("Missing projection handling");
}

class LowLevelRenderHook : public engine::LowLevelRendererHook
{
public:
    LowLevelRenderHook(const glm::vec2& camera_position,
                       const glm::vec2& camera_scale,
                       engine::GameView camera_view,
                       float camera_rotation,
                       unsigned surface_width,
                       unsigned surface_height,
                       float zoom,
                       GridDensity grid,
                       bool draw_grid)
      : mCameraPosition(camera_position)
      , mCameraScale(camera_scale)
      , mCameraView(camera_view)
      , mCameraRotation(camera_rotation)
      , mSurfaceWidth(surface_width)
      , mSurfaceHeight(surface_height)
      , mZoom(zoom)
      , mGridDensity(grid)
      , mDrawGrid(draw_grid)
    {}

    void BeginDraw(const RenderSettings& settings, const GPUResources& gpu) override
    {
        if (!mDrawGrid)
            return;

        DrawGrid(settings, gpu);
    }

    void DrawGrid(const RenderSettings&, const GPUResources& gpu) const
    {
        auto scene_painter = CreateScenePainter(gpu);
        auto tile_painter = CreateTilePainter(gpu);
        DrawCoordinateGrid(scene_painter, tile_painter, mGridDensity, mZoom, mCameraScale.x, mCameraScale.y, mSurfaceWidth, mSurfaceHeight, mCameraView);
    }

    gfx::Painter CreateTilePainter(const GPUResources& gpu) const
    {
        auto* device = gpu.device;
        const auto pixel_ratio = mCameraScale * mZoom;
        const auto surface_width  = (float)mSurfaceWidth;
        const auto surface_height = (float)mSurfaceHeight;

        // painter for drawing in the tile domain/space. If perspective is axis aligned
        // then this is the same as the scene painter below, but these are always
        // conceptually different painters in different domains.
        gfx::Painter tile_painter(device);
        tile_painter.SetViewMatrix(engine::CreateModelViewMatrix(mCameraView,
                                                                 mCameraPosition,
                                                                 mCameraScale * mZoom,
                                                                 mCameraRotation));
        tile_painter.SetProjectionMatrix(engine::CreateProjectionMatrix(engine::Projection::Orthographic, surface_width, surface_height));
        tile_painter.SetPixelRatio(pixel_ratio);
        tile_painter.SetViewport(0, 0, mSurfaceWidth, mSurfaceHeight);
        tile_painter.SetSurfaceSize(mSurfaceWidth, mSurfaceHeight);
        tile_painter.SetEditingMode(true);
        tile_painter.SetFramebuffer(gpu.framebuffer);
        return tile_painter;
    }
    gfx::Painter CreateScenePainter(const GPUResources& gpu) const
    {
        auto* device = gpu.device;

        const auto pixel_ratio = mCameraScale * mZoom;
        const auto surface_width  = (float)mSurfaceWidth;
        const auto surface_height = (float)mSurfaceHeight;



        gfx::Painter scene_painter(device);
        scene_painter.SetViewMatrix(engine::CreateModelViewMatrix(engine::GameView::AxisAligned,
                                                                  mCameraPosition,
                                                                  mCameraScale * mZoom,
                                                                  mCameraRotation));
        scene_painter.SetProjectionMatrix(engine::CreateProjectionMatrix(engine::Projection::Orthographic, surface_width, surface_height));
        scene_painter.SetPixelRatio(pixel_ratio);
        scene_painter.SetViewport(0, 0, mSurfaceWidth, mSurfaceHeight);
        scene_painter.SetSurfaceSize(mSurfaceWidth, mSurfaceHeight);
        scene_painter.SetEditingMode(true);
        scene_painter.SetFramebuffer(gpu.framebuffer);
        return scene_painter;
    }
    bool DrawGrid() const
    {
        return mDrawGrid;
    }

private:
    const glm::vec2 mCameraPosition;
    const glm::vec2 mCameraScale;
    const engine::GameView mCameraView;
    const float mCameraRotation;
    const unsigned mSurfaceWidth;
    const unsigned mSurfaceHeight;
    const float mZoom;
    const GridDensity mGridDensity;
    const bool mDrawGrid;
};

// generic draw hook implementation for embellishing some nodes
// with things such as selection rectangle in order to visually
// indicate the selected node when editing a scene/animation.
class DrawHook : public engine::EntityClassDrawHook,
                 public engine::EntityInstanceDrawHook,
                 public engine::SceneClassDrawHook,
                 public engine::PacketFilter
{
public:
    using TransformGizmo3D = gui::TransformGizmo3D;
    using TransformHandle3D = gui::TransformHandle3D;

    DrawHook() = default;

    explicit DrawHook(const game::EntityNode* selected)
      : mSelectedEntityNode(selected)
    {}
    explicit DrawHook(const game::EntityNodeClass* selected)
      : mSelectedEntityClassNode(selected)
    {}
    DrawHook(const game::EntityPlacement* selected, const game::FRect& view)
      : mSelectedSceneNode(selected)
      , mViewRect(view)
    {}

    void SetTransformGizmo(TransformGizmo3D gizmo) noexcept
    { mGizmo = gizmo; }
    void SetTransformHandle(TransformHandle3D handle) noexcept
    { mHandle = handle; }
    void SetDrawVectors(bool on_off) noexcept
    { mDrawVectors = on_off; }
    void SetDrawSelectionBox(bool on_off) noexcept
    { mDrawSelectionBox = on_off; }
    void SetIsPlaying(bool on_off) noexcept
    { mPlaying = on_off; }
    void SetViewMatrix(const glm::mat4& view) noexcept
    { mView = view; }
    void SetViewZoom(const glm::vec2& zoom) noexcept
    { mViewZoom = zoom; }
    void SetTilemap(const game::Tilemap* map) noexcept
    { mMap = map; }
    void SetSceneProjection(game::SceneProjection projection) noexcept
    { mProjection = projection; }

    // EntityNode
    bool InspectPacket(const game::EntityNode* node, engine::DrawPacket& packet) override
    {
        return GenericFilterEntityPacket(node, packet);
    }
    void AppendPackets(const game::EntityNode* node, gfx::Transform& trans,
                               std::vector<engine::DrawPacket>& packets) override
    {
        GenericAppendEntityPackets(node, trans, packets);
    }
    // EntityNodeClass
    bool InspectPacket(const game::EntityNodeClass* node, engine::DrawPacket& packet) override
    {
        return GenericFilterEntityPacket(node, packet);
    }
    void AppendPackets(const game::EntityNodeClass* node, gfx::Transform& model,
                               std::vector<engine::DrawPacket>& packets) override
    {
        GenericAppendEntityPackets(node, model, packets);
    }

    // SceneClassDrawHook
    bool FilterEntity(const game::EntityPlacement& placement) override
    {
        if (!placement.TestFlag(game::EntityPlacement::Flags::VisibleInEditor))
            return false;
        else if (placement.IsBroken())
            return false;
        return true;
    }
    void BeginDrawEntity(const game::EntityPlacement& placement) override
    {
    }
    void EndDrawEntity(const game::EntityPlacement& placement) override
    {
    }
    bool InspectPacket(const game::EntityPlacement& placement, engine::DrawPacket& packet) override
    {
        if (!mMap)
            return true;
        else if (&placement != mSelectedSceneNode)
            return true;
        else if (placement.GetRenderLayer() != mMap->GetRenderLayer())
            return true;

        if (packet.map_layer >= mMap->GetNumLayers())
            return true;

        const auto& layer = mMap->GetLayer(packet.map_layer);

        const auto& entity_class = placement.GetEntityClass();
        if (!entity_class)
            return true;

        if (base::Contains(mTileHighlightEntities, entity_class->GetId()))
            return true;

        mTileHighlightEntities.insert(entity_class->GetId());

        for (size_t i=0; i<entity_class->GetNumNodes(); ++i)
        {
            const auto& node_class = entity_class->GetNode(i);
            if (const auto* tilemap_node = node_class.GetMapNode())
            {
                const auto& plane_pos = packet.sort_point;
                if (!mMap->TestPlaneCoordinate(plane_pos, layer))
                    continue;
                const auto& tile_pos = mMap->MapFromPlane(plane_pos, layer);
                TileHighlight th;
                th.row = tile_pos.row;
                th.col = tile_pos.col;
                th.layer = packet.map_layer;
                mTileHighlights.push_back(th);
                break;
            }
        }

        return true;
    }


    void AppendPackets(const game::EntityPlacement& placement, gfx::Transform& model,
                               std::vector<engine::DrawPacket>& packets)
    {
        if (placement.IsBroken())
            return;

        const auto& entity = placement.GetEntityClass();
        const auto& bounds =  entity->GetBoundingRect();
        const auto is_selected = IsSelected(&placement);

        model.Push();
        model.Translate(bounds.GetPosition());
        model.Translate(bounds.GetWidth()*0.5f, bounds.GetHeight()*0.5f);

        if (is_selected)
        {
            DrawSelectionBox(model, packets, bounds);
            if (mDrawVectors)
                DrawBasisVectors(model, packets, mViewZoom);
        }
        else if (!placement.TestFlag(game::EntityPlacement::Flags::VisibleInGame))
        {
            DrawInvisibleItemBox(model, packets, bounds);
        }

        for (unsigned i=0; i<entity->GetNumNodes(); ++i)
        {
            const auto& node = entity->GetNode(i);
            if (const auto* light = node.GetBasicLight())
            {
                gfx::FRect rect;
                rect.Resize(node.GetSize());
                DrawLightIndicator(model, packets, rect, mProjection, is_selected,
                                       light->GetTranslation(), light->GetDirection());
            }
        }

        model.Pop();
    }

    // Packet filter
    bool InspectPacket(engine::DrawPacket& packet) override
    {
        if (!mMap)
            return true;

        if (packet.source != engine::DrawPacket::Source::Map)
            return true;

        for (const auto& highlight : mTileHighlights)
        {
            if ((highlight.col == packet.map_col) && (highlight.row == packet.map_row) &&
                    (packet.map_layer < highlight.layer))
            {
                auto material = packet.material->Clone();
                material->SetUniform("kBaseColor", gfx::Color::HotPink);
                packet.material = std::move(material);
            }
        }
        return true;
    }

private:
    template<typename Node>
    bool GenericFilterEntityPacket(const Node* node, engine::DrawPacket& packet)
    {
        if (!node->TestFlag(Node::Flags::VisibleInEditor))
            return false;
        else if(!mViewRect.IsEmpty())
        {
            const auto& rect = game::ComputeBoundingRect(mView * packet.transform);
            if (!DoesIntersect(mViewRect, rect))
                return false;
        }
        return true;
    }

    template<typename Node>
    void GenericAppendEntityPackets(const Node* node, gfx::Transform& trans, std::vector<engine::DrawPacket>& packets)
    {
        const auto is_playing  = mPlaying;
        const auto is_selected = IsSelected(node);
        const auto is_visible_game   = IsVisibleInGame(*node);
        const auto is_visible_editor = IsVisibleInEditor(*node);

        const auto& size = node->GetSize();
        const gfx::FRect rect(0.0f, 0.0f, size.x, size.y);

        if (const auto* light = node->GetBasicLight())
        {
            if (!is_playing)
            {
                DrawLightIndicator(trans, packets, rect, mProjection, is_selected,
                    light->GetTranslation(), light->GetDirection());
            }
        }
        // if a node is visible in the editor but doesn't draw any game
        // time content, i.e. not visible in game or won't draw anything otherwise
        // then add a visualization for it.
        if ((!is_visible_game && !is_selected && !is_playing) && is_visible_editor)
        {
            DrawInvisibleItemBox(trans, packets, rect);
        }

        if (!is_selected)
            return;

        if (mDrawSelectionBox)
            DrawSelectionBox(trans, packets, rect);

        if (mDrawVectors)
            DrawBasisVectors(trans, packets, mViewZoom);

        DrawGizmo(node, rect, trans, packets);

    }
    void DrawGizmo(const game::EntityNodeClass* node, const gfx::FRect& rect, gfx::Transform& model,
        std::vector<engine::DrawPacket>& packets) const
    {
        if (mGizmo == TransformGizmo3D::Translate)
            DrawTranslateGizmo(node, model, packets, mProjection, mHandle);
        else if (mGizmo == TransformGizmo3D::Rotate)
            DrawRotateGizmo(node, model, packets, mProjection, mHandle);
    }
    void DrawGizmo(const game::EntityNode* node, const gfx::FRect& rect, gfx::Transform& model,
        std::vector<engine::DrawPacket>& packets) const
    {
    }

    inline bool IsSelected(const game::EntityNodeClass* node) const
    {
        return node == mSelectedEntityClassNode;
    }
    inline bool IsSelected(const game::EntityNode* node) const
    {
        return node == mSelectedEntityNode;
    }
    inline bool IsSelected(const game::EntityPlacement* placement) const
    {
        return placement == mSelectedSceneNode;
    }

    template<typename EntityNode>
    bool IsVisibleInGame(const EntityNode& node) const
    {
        if (const auto* draw = node.GetDrawable())
        {
            if (draw->GetRenderPass() == game::RenderPass::DrawColor &&
                draw->TestFlag(game::DrawableItemClass::Flags::VisibleInGame))
                return true;
        }
        if (const auto* item= node.GetTextItem())
        {
            if (item->TestFlag(game::TextItem::Flags::VisibleInGame))
                return true;
        }
        return false;
    }

    template<typename EntityNode>
    bool IsVisibleInEditor(const EntityNode& node) const
    {
        return node.TestFlag(EntityNode::Flags::VisibleInEditor);
    }

private:
    const game::EntityNode* mSelectedEntityNode           = nullptr;
    const game::EntityNodeClass* mSelectedEntityClassNode = nullptr;
    const game::EntityPlacement* mSelectedSceneNode       = nullptr;
    const game::FRect mViewRect;
    const game::Tilemap* mMap = nullptr;
    bool mPlaying          = false;
    bool mDrawVectors      = false;
    bool mDrawSelectionBox = true;
    TransformGizmo3D mGizmo = TransformGizmo3D::None;
    TransformHandle3D mHandle = TransformHandle3D::None;
    game::SceneProjection mProjection = game::SceneProjection::AxisAlignedOrthographic;
    glm::mat4 mView = glm::mat4(1.0f);
    glm::vec2 mViewZoom = {1.0f, 1.0f};

    struct TileHighlight {
        unsigned row = 0;
        unsigned col = 0;
        unsigned layer = 0;
    };
    std::vector<TileHighlight> mTileHighlights;
    std::unordered_set<std::string> mTileHighlightEntities;
};

} // namespace
