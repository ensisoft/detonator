// Copyright (C) 2020-2024 Sami Väisänen
// Copyright (C) 2020-2024 Ensisoft http://www.ensisoft.com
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
#  include <glm/vec3.hpp>
#include "warnpop.h"

#include <string>
#include <vector>
#include <optional>
#include <unordered_map>
#include <memory>
#include <limits>
#include <cstddef>

#include "base/utility.h"
#include "graphics/drawable.h"
#include "graphics/vertex.h"
#include "graphics/types.h"
#include "graphics/drawcall.h"

namespace gfx
{

    // Combines multiple primitive draw commands into a single
    // drawable shape.
    class PolygonMeshClass : public DrawableClass
    {
    public:
        enum class MeshType {
            // This mesh type is used for rendering 2D with Vertex2D.
            Simple2DRenderMesh,
            // This mesh type is used for rendering 2D effect with Vertex2D.
            Simple2DShardEffectMesh,
            // This mesh type is used for rendering 3D with sing Vertex3D
            Simple3DRenderMesh,
            // todo.
            Model3DRenderMesh,
            // This mesh type is used for rendering dimetric 2D tiles
            // with perceptual 3D support for things such as lights.
            Dimetric2DRenderMesh,
            // This mesh type is used for rendering isometric 2D tiles
            // with perceptual 3D support for things such as lights.
            Isometric2DRenderMesh,
            // This mesh type is used for rendering oblique (3/4 top down) 2D tiles
            // viewed at a 60 degree angle (for example the LPC art style), with
            // perceptual 3D support for things such as lights. The angle is part of
            // the name so that other oblique angles (such as the Zelda style) can
            // be added later as separate mesh types.
            Oblique60Deg2DRenderMesh
        };

        // Check whether the mesh type is one of the "perceptual 3D" mesh types that
        // use 2D vertex data for rendering and 3D vertex data for things such as lights.
        static bool IsPerceptual3DMeshType(MeshType type) noexcept
        {
            return type == MeshType::Dimetric2DRenderMesh ||
                   type == MeshType::Isometric2DRenderMesh ||
                   type == MeshType::Oblique60Deg2DRenderMesh;
        }

        struct SubMeshDrawCmd {
            size_t draw_cmd_start = 0;
            size_t draw_cmd_count = std::numeric_limits<size_t>::max();
        };

        explicit PolygonMeshClass(std::string id = base::RandomString(10),
                                  std::string name = "") noexcept
          : mId(std::move(id))
          , mName(std::move(name))
        {}
        // Return whether the polygon's data is considered to be
        // static or not. Static content is not assumed to change
        // often and will map the polygon to a geometry object
        // based on the polygon's data. Thus, each polygon with
        // different data will have different geometry object.
        // However, If the polygon is updated frequently this would
        // then lead to the proliferation of excessive geometry objects.
        // In this case static can be set to false and the polygon
        // will map to a (single) dynamic geometry object more optimized
        // for draw/discard type of use.
        bool IsStatic() const noexcept
        { return mStatic; }
        bool IsDoubleSided() const noexcept
        { return mDoubleSided; }
        void SetDoubleSided(bool on_off) noexcept
        { mDoubleSided = on_off; }
        // Set the polygon static or not. See comments in IsStatic.
        void SetStatic(bool on_off) noexcept
        { mStatic = on_off; }
        void SetDynamic(bool on_off) noexcept
        { mStatic = !on_off; }
        void SetContentHash(size_t hash) noexcept
        { mContentHash = hash; }
        size_t GetContentHash() const noexcept
        { return mContentHash; }
        bool HasInlineData() const noexcept
        { return mData.has_value(); }
        bool HasContentUri() const noexcept
        { return !mContentUri.empty(); }
        void ResetContentUri() noexcept
        { mContentUri.clear(); }
        void SetContentUri(std::string uri) noexcept
        { mContentUri = std::move(uri); }
        void SetMeshType(MeshType type) noexcept
        { mMeshType = type; }
        auto GetContentUri() const
        { return mContentUri; }
        std::string GetShaderSrc() const
        { return mShaderSrc; }
        auto GetMeshType() const noexcept
        { return mMeshType; }
        void SetShaderSrc(std::string src) noexcept
        { mShaderSrc = std::move(src); }
        bool HasShaderSrc() const noexcept
        { return !mShaderSrc.empty(); }

        void SetIndexBuffer(IndexBuffer&& buffer) noexcept;
        void SetIndexBuffer(const IndexBuffer& buffer);

        void SetVertexLayout(VertexLayout layout) noexcept;

        void SetVertexBuffer(VertexBuffer&& buffer) noexcept;
        void SetVertexBuffer(std::vector<uint8_t>&& buffer) noexcept;
        void SetVertexBuffer(const VertexBuffer& buffer);
        void SetVertexBuffer(const std::vector<uint8_t>& buffer);

        void SetVertexFlagBuffer(std::vector<uint8_t>&& vertex_flags);
        void SetVertexFlagBuffer(const std::vector<uint8_t>& vertex_flags);

        void SetCommandBuffer(CommandBuffer&& buffer) noexcept;
        void SetCommandBuffer(std::vector<DrawCommand>&& buffer) noexcept;
        void SetCommandBuffer(const CommandBuffer& buffer);
        void SetCommandBuffer(const std::vector<DrawCommand>& buffer);

        const uint8_t* GetVertexFlagBufferPtr() const noexcept;
        const VertexLayout* GetVertexLayout() const noexcept;
        const void* GetVertexBufferPtr() const noexcept;
        size_t GetVertexBufferSize() const noexcept;
        size_t GetVertexCount() const noexcept;
        size_t GetDrawCmdCount() const noexcept;
        const DrawCommand* GetDrawCmd(size_t index) const noexcept;

        std::string GetShaderId(bool instancing, bool effects) const;
        std::string GetShaderName(const Environment& env) const;
        ShaderSource GetShader(bool instancing, bool effects, const Device& device) const;

        bool Construct(GeometryBuffer* buffer) const;

        void SetSubMeshDrawCmd(const std::string& key, const SubMeshDrawCmd& cmd);

        // Get a sub-mesh draw command based on the sub-mesh key (name).
        const SubMeshDrawCmd* GetSubMeshDrawCmd(const std::string& key) const noexcept;

        void ClearContent();

        void SetName(const std::string& name) override;

        SpatialMode GetSpatialMode() const override;
        Type GetType() const override;
        std::string GetId() const override;
        std::string GetName() const override;
        std::size_t GetHash() const override;
        std::unique_ptr<DrawableClass> Clone() const override;
        std::unique_ptr<DrawableClass> Copy() const override;
        void IntoJson(data::Writer& data) const override;
        bool FromJson(const data::Reader& data) override;

    private:
        std::string mId;
        std::string mName;
        std::size_t mContentHash = 0;
        // Content URI for a larger mesh (see InlineData)
        std::string mContentUri;
        // customized part of the vertex shader vertex transform.
        std::string mShaderSrc;
        // this is to support the simple 2D geometry with
        // only a few vertices. Could be migrated to use
        // a separate file but this is simply just so much
        // simpler for the time being even though it wastes
        // a bit of space since the data is kept around all
        // the time.
        struct InlineData {
            std::vector<uint8_t> vertices;
            std::vector<uint8_t> indices;
            std::vector<uint8_t> vertex_flags;
            std::vector<Geometry::DrawCommand> cmds;
            VertexLayout layout;
            Geometry::IndexType index_type = Geometry::IndexType::Index16;
        };
        std::optional<InlineData> mData;
        MeshType mMeshType = MeshType::Simple2DRenderMesh;
        std::unordered_map<std::string, SubMeshDrawCmd> mSubMeshes;
        bool mStatic = true;
        bool mDoubleSided = false;
    };

    class PolygonMeshInstance : public Drawable
    {
    public:
        using MeshType = PolygonMeshClass::MeshType;

        // Data to support geometric (polygonal) tile rendering.
        // This is only used / required when the mesh type is
        // Perceptual3DTile
        struct Perceptual3DGeometry{
            // When set to true this flag tells the vertex shader to use 3D
            // data associated with a PerceptualVertex3D as the output from the
            // vertex shader. The vertex transformation that applies is the normal
            // model transformation passed in the draw call and the axonometric_model_view
            // transformation is ignored.
            //
            // When set to to false the PerceptualVertex3D 2D data is used as the output
            // from the vertex shader and the 3D data is only used for the light computation.
            // The 3D data is then transformed by the special axonometric_model_view
            // matrix while the 2D data is transformed by the normal model matrix given
            // in the draw call.
            bool enable_perceptual_3D_override = false;

            // The axonometric view transformation that applies to the "perceptual 3D" part
            // of the axonometric PerceptualVertex3D vertex when there's no 3D override.
            glm::mat4 axonometric_model_view;
        };

        explicit PolygonMeshInstance(std::shared_ptr<const PolygonMeshClass> klass) noexcept;
        explicit PolygonMeshInstance(const PolygonMeshClass& klass);
        explicit PolygonMeshInstance(PolygonMeshClass&& klass);

        auto IsStatic() const noexcept
        { return mClass->IsStatic(); }
        auto IsDoubleSided() const noexcept
        { return mClass->IsDoubleSided(); }
        auto GetMeshType() const noexcept
        { return mClass->GetMeshType(); }

        void SetTime(double time) noexcept
        { mTime = time; }
        void SetRandomValue(float value) noexcept
        { mRandom = value; }
        void SetPerceptualGeometry(const Perceptual3DGeometry& geometry) noexcept
        { mPerceptualGeometry = geometry; }
        void SetSubMeshKey(size_t draw_cmd_index)
        { mSubMeshKey = draw_cmd_index; }
        void SetSubMeshKey(std::string submesh_name)
        { mSubMeshKey = std::move(submesh_name); }

        void SetFlag(Flags flag, bool on_off) noexcept override
        {
            mFlags = base::SetFlag(mFlags, flag, on_off);
        }
        bool TestFlag(Flags flag) const noexcept override
        {
            return base::TestFlag(mFlags, flag);
        }

        DrawCall CreatePerceptualDraw(const Perceptual3DGeometry& geometry) const;

        bool ApplyDynamicState(const Environment& env, const DrawCall& draw, const DrawGeometryHandle& geometry,
            Device& device, ProgramState& program, RasterState& state) const override;
        ShaderSource GetShader(const Environment& env, const Device& device) const override;
        std::string GetShaderId(const Environment& env) const override;
        std::string GetShaderName(const Environment& env) const override;

        DrawGeometryHandle GetGeometry(const Environment& env, Device& device) const override;
        DrawGeometryBuffer Construct(const Environment& env) const override;
        void Update(const Environment& env, float dt) override;

        SpatialMode GetSpatialMode() const override;
        DrawPrimitive GetDrawPrimitive() const override;
        Type GetType() const override;

        bool SetEffect(DrawableEffect effect) override;
        void DeleteEffect() override
        { mEffect.reset(); }

        const DrawableClass* GetClass() const override
        { return mClass.get(); }
    private:
        std::shared_ptr<const PolygonMeshClass> mClass;
        std::optional<Perceptual3DGeometry> mPerceptualGeometry;
        std::optional<DrawableEffect> mEffect;
        std::variant<std::monostate, std::string, std::size_t> mSubMeshKey;
        std::uint32_t mFlags = 0;
        double mTime = 0.0;
        float mRandom = 0.0f;
    };

} // namespace
