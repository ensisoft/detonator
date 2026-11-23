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

#include "config.h"

#define BASE_TEST_HELP_SUPPORT_GLM

#include <string>
#include <cstddef>
#include <iostream>

#include "base/test_minimal.h"
#include "base/test_float.h"
#include "base/test_help.h"
#include "base/assert.h"
#include "base/math.h"
#include "base/memory.h"
#include "data/json.h"
#include "game/entity.h"
#include "game/entity_class.h"
#include "game/curve.h"
#include "game/entity_node_rigid_body_joint.h"
#include "game/entity_node_spline_mover.h"
#include "game/entity_node_linear_mover.h"
#include "game/entity_node_rigid_body.h"
#include "game/entity_node_drawable_item.h"
#include "game/entity_node_text_item.h"
#include "game/entity_node_spatial_node.h"
#include "game/entity_node_fixture.h"
#include "game/entity_node_tilemap_node.h"
#include "game/entity_node_light.h"
#include "game/entity_node_mesh_effect.h"
#include "game/timeline_transform_animator.h"
#include "game/timeline_property_animator.h"

// build easily comparable representation of the render tree
// by concatenating node names into a string in the order
// of traversal.
std::string WalkTree(const game::EntityClass& entity)
{
    std::string names;
    const auto& tree = entity.GetRenderTree();
    tree.PreOrderTraverseForEach([&names](const auto* node)  {
        if (node) {
            names.append(node->GetName());
            names.append(" ");
        }
    });
    if (!names.empty())
        names.pop_back();
    return names;
}

std::string WalkTree(const game::Entity& entity)
{
    std::string names;
    const auto& tree = entity.GetRenderTree();
    tree.PreOrderTraverseForEach([&names](const auto* node)  {
        if (node) {
            names.append(node->GetName());
            names.append(" ");
        }
    });
    if (!names.empty())
        names.pop_back();
    return names;
}

void unit_test_entity_node()
{
    TEST_CASE(test::Type::Feature)

    game::DrawableItemClass draw;
    draw.SetDrawableId("rectangle");
    draw.SetMaterialId("test");
    draw.SetRenderPass(game::DrawableItemClass::RenderPass::MaskCover);
    draw.SetFlag(game::DrawableItemClass::Flags::UpdateDrawable, true);
    draw.SetFlag(game::DrawableItemClass::Flags::RestartDrawable, false);
    draw.SetLayer(10);
    draw.SetMaterialParam("kFloat", 1.0f);
    draw.SetMaterialParam("kVec2", glm::vec2(1.0f, 2.0f));
    draw.SetMaterialParam("kVec3", glm::vec3(1.0f, 2.0f, 3.0f));
    draw.SetMaterialParam("kColor", game::Color::DarkCyan);
    draw.SetActiveTextureMap("map123");
    draw.SetRenderRotation(game::Rotator(1.0f, 2.0f, 3.0f));
    draw.SetRenderTranslation(glm::vec3(1.0f, 2.0f, 3.0f));

    game::RigidBodyClass body;
    body.SetCollisionShape(game::RigidBodyClass::CollisionShape::Circle);
    body.SetSimulation(game::RigidBodyClass::Simulation::Dynamic);
    body.SetFlag(game::RigidBodyClass::Flags::Bullet, true);
    body.SetFriction(2.0f);
    body.SetRestitution(3.0f);
    body.SetAngularDamping(4.0f);
    body.SetLinearDamping(5.0f);
    body.SetDensity(-1.0f);
    body.SetPolygonShapeId("shape");

    game::TextItemClass text;
    text.SetText("jeesus ajaa mopolla");
    text.SetLineHeight(2.0f);
    text.SetFontSize(18);
    text.SetLayer(3);
    text.SetRasterWidth(100);
    text.SetRasterHeight(200);
    text.SetFontName("fontname.otf");
    text.SetFlag(game::TextItemClass::Flags::UnderlineText, true);
    text.SetAlign(game::TextItemClass::VerticalTextAlign::Top);
    text.SetAlign(game::TextItemClass::HorizontalTextAlign::Left);
    text.SetTextColor(game::Color::HotPink);
    text.SetRenderTranslation(glm::vec3 { -1.0f, 2.0f, 2.0f });
    text.SetRenderRotation(game::Rotator(1.0f, 2.0f, 3.0f));

    game::SpatialNodeClass spatial;
    spatial.SetShape(game::SpatialNodeClass::Shape::AABB);
    spatial.SetFlag(game::SpatialNodeClass::Flags::ReportOverlap, true);

    game::FixtureClass fix;
    fix.SetCollisionShape(game::FixtureClass::CollisionShape::Circle);
    fix.SetDensity(2.0f);
    fix.SetFriction(3.0f);
    fix.SetRestitution(4.0f);
    fix.SetPolygonShapeId("123232ddd");
    fix.SetRigidBodyNodeId("81288");

    game::MapNodeClass map;
    map.SetMapSortPoint(glm::vec2{2.0f, 3.0f});
    map.SetMapLayer(123);
    map.SetTileOcclusion(game::TileOcclusion::Left);

    game::BasicLightClass light;
    light.Enable(true);
    light.SetQuadraticAttenuation(1.0f);
    light.SetAmbientColor(game::Color::Red);
    light.SetDiffuseColor(game::Color::Green);
    light.SetSpecularColor(game::Color::Blue);

    game::LinearMoverClass mover;
    mover.SetAngularAcceleration(1.0f);
    mover.SetAngularVelocity(5.0f);
    mover.SetLinearAcceleration(glm::vec2{1.0f, 2.0f});
    mover.SetLinearVelocity(glm::vec2{-1.0f, 2.0f});

    game::SplineMoverClass spline;
    spline.SetPathCoordinateSpace(game::SplineMoverClass::PathCoordinateSpace::Parent);
    spline.SetRotationMode(game::SplineMoverClass::RotationMode::IgnoreSplineRotation);
    spline.SetIterationMode(game::SplineMoverClass::IterationMode::PingPong);
    spline.SetCurveId("123curve");
    spline.SetSpeed(5.0f);
    spline.SetAcceleration(2.0f);
    spline.Enable(false);

    game::MeshEffectClass mesh_effect;
    game::MeshEffectClass::MeshExplosionEffectArgs args;
    args.mesh_subdivision_count = 4;
    args.shard_linear_speed = 1.0f;
    args.shard_linear_acceleration = 2.0f;
    args.shard_rotational_speed = 3.0f;
    args.shard_rotational_acceleration = 4.0f;
    mesh_effect.SetEffectArgs(args);
    mesh_effect.SetEffectType(game::MeshEffectClass::EffectType::MeshExplosion);

    game::EntityNodeClass node;
    node.SetName("root");
    node.SetTag("#tag");
    node.SetSize(glm::vec2(100.0f, 100.0f));
    node.SetTranslation(glm::vec2(150.0f, -150.0f));
    node.SetScale(glm::vec2(4.0f, 5.0f));
    node.SetRotation(1.5f);
    node.SetDrawable(draw);
    node.SetRigidBody(body);
    node.SetTextItem(text);
    node.SetSpatialNode(spatial);
    node.SetFixture(fix);
    node.SetMapNode(map);
    node.SetLinearMover(mover);
    node.SetSplineMover(spline);
    node.SetBasicLight(light);
    node.SetMeshEffect(mesh_effect);

    TEST_REQUIRE(node.HasDrawable());
    TEST_REQUIRE(node.HasRigidBody());
    TEST_REQUIRE(node.HasTextItem());
    TEST_REQUIRE(node.HasSpatialNode());
    TEST_REQUIRE(node.HasFixture());
    TEST_REQUIRE(node.HasMapNode());
    TEST_REQUIRE(node.HasLinearMover());
    TEST_REQUIRE(node.HasSplineMover());
    TEST_REQUIRE(node.HasBasicLight());
    TEST_REQUIRE(node.HasMeshEffect());
    TEST_REQUIRE(node.GetName()         == "root");
    TEST_REQUIRE(node.GetSize()         == glm::vec2(100.0f, 100.0f));
    TEST_REQUIRE(node.GetTranslation()  == glm::vec2(150.0f, -150.0f));
    TEST_REQUIRE(node.GetScale()        == glm::vec2(4.0f, 5.0f));
    TEST_REQUIRE(node.GetRotation()     == real::float32(1.5f));
    TEST_REQUIRE(node.GetDrawable()->GetRenderPass() == game::DrawableItemClass::RenderPass::MaskCover);
    TEST_REQUIRE(node.GetDrawable()->GetLayer()        == 10);
    TEST_REQUIRE(node.GetDrawable()->GetDrawableId()   == "rectangle");
    TEST_REQUIRE(node.GetDrawable()->GetMaterialId()   == "test");
    TEST_REQUIRE(*node.GetDrawable()->GetMaterialParamValue<float>("kFloat") == real::float32(1.0f));
    TEST_REQUIRE(*node.GetDrawable()->GetMaterialParamValue<glm::vec2>("kVec2") == glm::vec2(1.0f, 2.0f));
    TEST_REQUIRE(*node.GetDrawable()->GetMaterialParamValue<glm::vec3>("kVec3") == glm::vec3(1.0f, 2.0f, 3.0f));
    TEST_REQUIRE(*node.GetDrawable()->GetMaterialParamValue<game::Color4f>("kColor") == game::Color::DarkCyan);
    TEST_REQUIRE(node.GetDrawable()->GetActiveTextureMap() == "map123");
    TEST_REQUIRE(node.GetDrawable()->GetRenderRotation() == game::Rotator(1.0f, 2.0f, 3.0f));
    TEST_REQUIRE(node.GetDrawable()->GetRenderTranslation() == glm::vec3(1.0f, 2.0f, 3.0f));
    TEST_REQUIRE(node.GetDrawable()->TestFlag(game::DrawableItemClass::Flags::UpdateDrawable) == true);
    TEST_REQUIRE(node.GetDrawable()->TestFlag(game::DrawableItemClass::Flags::RestartDrawable) == false);
    TEST_REQUIRE(node.GetRigidBody()->GetCollisionShape() == game::RigidBodyClass::CollisionShape::Circle);
    TEST_REQUIRE(node.GetRigidBody()->GetSimulation() == game::RigidBodyClass::Simulation::Dynamic);
    TEST_REQUIRE(node.GetRigidBody()->TestFlag(game::RigidBodyClass::Flags::Bullet));
    TEST_REQUIRE(node.GetRigidBody()->GetFriction()       == real::float32(2.0f));
    TEST_REQUIRE(node.GetRigidBody()->GetRestitution()    == real::float32(3.0f));
    TEST_REQUIRE(node.GetRigidBody()->GetAngularDamping() == real::float32(4.0f));
    TEST_REQUIRE(node.GetRigidBody()->GetLinearDamping()  == real::float32(5.0f));
    TEST_REQUIRE(node.GetRigidBody()->GetDensity()        == real::float32(-1.0));
    TEST_REQUIRE(node.GetRigidBody()->GetPolygonShapeId() == "shape");
    TEST_REQUIRE(node.GetTextItem()->GetText() == "jeesus ajaa mopolla");
    TEST_REQUIRE(node.GetTextItem()->GetFontSize() == 18);
    TEST_REQUIRE(node.GetTextItem()->GetFontName() == "fontname.otf");
    TEST_REQUIRE(node.GetTextItem()->GetRasterWidth() == 100);
    TEST_REQUIRE(node.GetTextItem()->GetRasterHeight() == 200);
    TEST_REQUIRE(node.GetTextItem()->GetRenderTranslation() == glm::vec3(-1.0f, 2.0f, 2.0f));
    TEST_REQUIRE(node.GetTextItem()->GetRenderRotation() == game::Rotator(1.0f, 2.0f, 3.0f));
    TEST_REQUIRE(node.GetSpatialNode()->GetShape() == game::SpatialNodeClass::Shape::AABB);
    TEST_REQUIRE(node.GetFixture()->GetCollisionShape() == game::FixtureClass::CollisionShape::Circle);
    TEST_REQUIRE(*node.GetFixture()->GetDensity() == real::float32(2.0f));
    TEST_REQUIRE(*node.GetFixture()->GetFriction() == real::float32(3.0f));
    TEST_REQUIRE(*node.GetFixture()->GetRestitution() == real::float32(4.0f));
    TEST_REQUIRE(node.GetFixture()->GetPolygonShapeId() == "123232ddd");
    TEST_REQUIRE(node.GetFixture()->GetRigidBodyNodeId() == "81288");
    TEST_REQUIRE(node.GetMapNode()->GetSortPoint() == glm::vec2(2.0f, 3.0f));
    TEST_REQUIRE(node.GetMapNode()->GetMapLayer() == 123);
    TEST_REQUIRE(node.GetMapNode()->GetTileOcclusion() == game::TileOcclusion::Left);
    TEST_REQUIRE(node.GetLinearMover()->GetAngularAcceleration() == 1.0f);
    TEST_REQUIRE(node.GetLinearMover()->GetAngularVelocity() == 5.0f);
    TEST_REQUIRE(node.GetLinearMover()->GetLinearVelocity() == glm::vec2(-1.0f, 2.0f));
    TEST_REQUIRE(node.GetLinearMover()->GetLinearAcceleration() == glm::vec2(1.0f, 2.0f));
    TEST_REQUIRE(node.GetSplineMover()->GetPathCoordinateSpace() == game::SplineMoverClass::PathCoordinateSpace::Parent);
    TEST_REQUIRE(node.GetSplineMover()->GetRotationMode() == game::SplineMoverClass::RotationMode::IgnoreSplineRotation);
    TEST_REQUIRE(node.GetSplineMover()->GetIterationMode() == game::SplineMoverClass::IterationMode::PingPong);
    TEST_REQUIRE(node.GetSplineMover()->GetCurveId() == "123curve");
    TEST_REQUIRE(node.GetSplineMover()->GetSpeed() == 5.0f);
    TEST_REQUIRE(node.GetSplineMover()->GetAcceleration() == 2.0f);
    TEST_REQUIRE(node.GetBasicLight()->GetQuadraticAttenuation() == 1.0f);
    TEST_REQUIRE(node.GetBasicLight()->GetAmbientColor() == game::Color::Red);
    TEST_REQUIRE(node.GetBasicLight()->GetDiffuseColor() == game::Color::Green);
    TEST_REQUIRE(node.GetBasicLight()->GetSpecularColor() == game::Color::Blue);

    const auto* mesh_effect_args = node.GetMeshEffect()->GetEffectArgs<game::MeshEffectClass::MeshExplosionEffectArgs>();
    TEST_REQUIRE(mesh_effect_args->mesh_subdivision_count == 4);
    TEST_REQUIRE(mesh_effect_args->shard_linear_speed == 1.0f);
    TEST_REQUIRE(mesh_effect_args->shard_linear_acceleration == 2.0f);
    TEST_REQUIRE(mesh_effect_args->shard_rotational_speed == 3.0f);
    TEST_REQUIRE(mesh_effect_args->shard_rotational_acceleration == 4.0f);

    // to/from json
    {
        data::JsonObject json;
        node.IntoJson(json);
        game::EntityNodeClass ret;
        TEST_REQUIRE(ret.FromJson(json));
        TEST_REQUIRE(ret.HasDrawable());
        TEST_REQUIRE(ret.HasRigidBody());
        TEST_REQUIRE(ret.HasTextItem());
        TEST_REQUIRE(ret.HasSpatialNode());
        TEST_REQUIRE(ret.HasMapNode());
        TEST_REQUIRE(ret.HasBasicLight());
        TEST_REQUIRE(ret.HasLinearMover());
        TEST_REQUIRE(ret.HasSplineMover());
        TEST_REQUIRE(ret.GetName()         == "root");
        TEST_REQUIRE(ret.GetSize()         == glm::vec2(100.0f, 100.0f));
        TEST_REQUIRE(ret.GetTranslation()  == glm::vec2(150.0f, -150.0f));
        TEST_REQUIRE(ret.GetScale()        == glm::vec2(4.0f, 5.0f));
        TEST_REQUIRE(ret.GetRotation()     == real::float32(1.5f));
        TEST_REQUIRE(ret.GetDrawable()->GetDrawableId()   == "rectangle");
        TEST_REQUIRE(ret.GetDrawable()->GetMaterialId()   == "test");
        TEST_REQUIRE(ret.GetDrawable()->GetRenderPass() == game::DrawableItemClass::RenderPass::MaskCover);
        TEST_REQUIRE(ret.GetDrawable()->TestFlag(game::DrawableItemClass::Flags::UpdateDrawable) == true);
        TEST_REQUIRE(ret.GetDrawable()->TestFlag(game::DrawableItemClass::Flags::RestartDrawable) == false);
        TEST_REQUIRE(ret.GetDrawable()->GetRenderRotation() == game::Rotator(1.0f, 2.0f, 3.0f));
        TEST_REQUIRE(ret.GetDrawable()->GetRenderTranslation() == glm::vec3(1.0f, 2.0f, 3.0f));
        TEST_REQUIRE(ret.GetRigidBody()->GetCollisionShape() == game::RigidBodyClass::CollisionShape::Circle);
        TEST_REQUIRE(ret.GetRigidBody()->GetSimulation() == game::RigidBodyClass::Simulation::Dynamic);
        TEST_REQUIRE(ret.GetRigidBody()->TestFlag(game::RigidBodyClass::Flags::Bullet));
        TEST_REQUIRE(ret.GetRigidBody()->GetFriction()       == real::float32(2.0f));
        TEST_REQUIRE(ret.GetRigidBody()->GetRestitution()    == real::float32(3.0f));
        TEST_REQUIRE(ret.GetRigidBody()->GetAngularDamping() == real::float32(4.0f));
        TEST_REQUIRE(ret.GetRigidBody()->GetLinearDamping()  == real::float32(5.0f));
        TEST_REQUIRE(ret.GetRigidBody()->GetDensity()        == real::float32(-1.0));
        TEST_REQUIRE(ret.GetRigidBody()->GetPolygonShapeId() == "shape");
        TEST_REQUIRE(ret.GetTextItem()->GetText() == "jeesus ajaa mopolla");
        TEST_REQUIRE(ret.GetTextItem()->GetFontSize() == 18);
        TEST_REQUIRE(ret.GetTextItem()->GetFontName() == "fontname.otf");
        TEST_REQUIRE(ret.GetTextItem()->GetRasterWidth() == 100);
        TEST_REQUIRE(ret.GetTextItem()->GetRasterHeight() == 200);
        TEST_REQUIRE(ret.GetSpatialNode()->TestFlag(game::SpatialNodeClass::Flags::ReportOverlap));
        TEST_REQUIRE(ret.GetSpatialNode()->GetShape() == game::SpatialNodeClass::Shape::AABB);
        TEST_REQUIRE(ret.GetFixture()->GetCollisionShape() == game::FixtureClass::CollisionShape::Circle);
        TEST_REQUIRE(*ret.GetFixture()->GetDensity() == real::float32(2.0f));
        TEST_REQUIRE(*ret.GetFixture()->GetFriction() == real::float32(3.0f));
        TEST_REQUIRE(*ret.GetFixture()->GetRestitution() == real::float32(4.0f));
        TEST_REQUIRE(ret.GetFixture()->GetPolygonShapeId() == "123232ddd");
        TEST_REQUIRE(ret.GetFixture()->GetRigidBodyNodeId() == "81288");
        TEST_REQUIRE(ret.GetMapNode()->GetSortPoint() == glm::vec2(2.0f, 3.0f));
        TEST_REQUIRE(ret.GetLinearMover()->GetAngularAcceleration() == 1.0f);
        TEST_REQUIRE(ret.GetLinearMover()->GetAngularVelocity() == 5.0f);
        TEST_REQUIRE(ret.GetLinearMover()->GetLinearVelocity() == glm::vec2(-1.0f, 2.0f));
        TEST_REQUIRE(ret.GetLinearMover()->GetLinearAcceleration() == glm::vec2(1.0f, 2.0f));
        TEST_REQUIRE(ret.GetLinearMover()->GetLinearAcceleration() == glm::vec2(1.0f, 2.0f));
        TEST_REQUIRE(ret.GetSplineMover()->GetPathCoordinateSpace() == game::SplineMoverClass::PathCoordinateSpace::Parent);
        TEST_REQUIRE(ret.GetSplineMover()->GetRotationMode() == game::SplineMoverClass::RotationMode::IgnoreSplineRotation);
        TEST_REQUIRE(ret.GetSplineMover()->GetIterationMode() == game::SplineMoverClass::IterationMode::PingPong);
        TEST_REQUIRE(ret.GetSplineMover()->GetCurveId() == "123curve");
        TEST_REQUIRE(ret.GetSplineMover()->GetSpeed() == 5.0f);
        TEST_REQUIRE(ret.GetSplineMover()->GetAcceleration() == 2.0f);
        TEST_REQUIRE(ret.GetBasicLight()->GetQuadraticAttenuation() == 1.0f);
        TEST_REQUIRE(ret.GetBasicLight()->GetAmbientColor() == game::Color::Red);
        TEST_REQUIRE(ret.GetBasicLight()->GetDiffuseColor() == game::Color::Green);
        TEST_REQUIRE(ret.GetBasicLight()->GetSpecularColor() == game::Color::Blue);
        TEST_REQUIRE(ret.GetHash() == node.GetHash());
    }

    // test copy and copy ctor
    {
        auto copy(node);
        TEST_REQUIRE(copy.GetHash() == node.GetHash());
        TEST_REQUIRE(copy.GetId() == node.GetId());
        game::EntityNodeClass temp;
        temp = copy;
        TEST_REQUIRE(temp.GetHash() == node.GetHash());
        TEST_REQUIRE(temp.GetId() == node.GetId());
    }

    // test clone
    {
        auto clone = node.Clone();
        TEST_REQUIRE(clone.GetHash() != node.GetHash());
        TEST_REQUIRE(clone.GetId() != node.GetId());
        TEST_REQUIRE(clone.GetName()         == "root");
        TEST_REQUIRE(clone.GetSize()         == glm::vec2(100.0f, 100.0f));
        TEST_REQUIRE(clone.GetTranslation()  == glm::vec2(150.0f, -150.0f));
        TEST_REQUIRE(clone.GetScale()        == glm::vec2(4.0f, 5.0f));
        TEST_REQUIRE(clone.GetRotation()     == real::float32(1.5f));
        TEST_REQUIRE(clone.GetDrawable()->GetDrawableId()   == "rectangle");
        TEST_REQUIRE(clone.GetDrawable()->GetMaterialId()   == "test");
        TEST_REQUIRE(clone.GetDrawable()->GetRenderPass() == game::DrawableItemClass::RenderPass::MaskCover);
        TEST_REQUIRE(clone.GetDrawable()->TestFlag(game::DrawableItemClass::Flags::UpdateDrawable) == true);
        TEST_REQUIRE(clone.GetDrawable()->TestFlag(game::DrawableItemClass::Flags::RestartDrawable) == false);
        TEST_REQUIRE(clone.GetTextItem()->GetText() == "jeesus ajaa mopolla");
        TEST_REQUIRE(clone.GetTextItem()->GetFontSize() == 18);
        TEST_REQUIRE(clone.GetTextItem()->GetFontName() == "fontname.otf");
        TEST_REQUIRE(clone.GetTextItem()->GetRasterWidth() == 100);
        TEST_REQUIRE(clone.GetTextItem()->GetRasterHeight() == 200);
        TEST_REQUIRE(clone.GetSpatialNode()->TestFlag(game::SpatialNodeClass::Flags::ReportOverlap));
        TEST_REQUIRE(clone.GetSpatialNode()->GetShape() == game::SpatialNodeClass::Shape::AABB);
        TEST_REQUIRE(clone.GetFixture()->GetCollisionShape() == game::FixtureClass::CollisionShape::Circle);
        TEST_REQUIRE(clone.GetBasicLight()->GetQuadraticAttenuation() == 1.0f);
        TEST_REQUIRE(clone.GetBasicLight()->GetAmbientColor() == game::Color::Red);
        TEST_REQUIRE(clone.GetBasicLight()->GetDiffuseColor() == game::Color::Green);
        TEST_REQUIRE(clone.GetBasicLight()->GetSpecularColor() == game::Color::Blue);
        TEST_REQUIRE(clone.GetSplineMover()->GetPathCoordinateSpace() == game::SplineMoverClass::PathCoordinateSpace::Parent);
        TEST_REQUIRE(clone.GetSplineMover()->GetRotationMode() == game::SplineMoverClass::RotationMode::IgnoreSplineRotation);
        TEST_REQUIRE(clone.GetSplineMover()->GetIterationMode() == game::SplineMoverClass::IterationMode::PingPong);
        TEST_REQUIRE(clone.GetSplineMover()->GetCurveId() == "123curve");
        TEST_REQUIRE(clone.GetSplineMover()->GetSpeed() == 5.0f);
        TEST_REQUIRE(clone.GetSplineMover()->GetAcceleration() == 2.0f);
    }

    // test instance state.
    {
        // check initial state.
        game::EntityNode instance(node);
        TEST_REQUIRE(instance.GetId() != node.GetId());
        TEST_REQUIRE(instance.GetName()         == "root");
        TEST_REQUIRE(instance.GetClassName()    == "root");
        TEST_REQUIRE(instance.GetSize()         == glm::vec2(100.0f, 100.0f));
        TEST_REQUIRE(instance.GetTranslation()  == glm::vec2(150.0f, -150.0f));
        TEST_REQUIRE(instance.GetScale()        == glm::vec2(4.0f, 5.0f));
        TEST_REQUIRE(instance.GetRotation()     == real::float32(1.5f));
        TEST_REQUIRE(instance.HasRigidBody());
        TEST_REQUIRE(instance.HasDrawable());
        TEST_REQUIRE(instance.HasSpatialNode());
        TEST_REQUIRE(instance.HasBasicLight());
        TEST_REQUIRE(instance.GetLinearMover());
        TEST_REQUIRE(instance.GetSplineMover());
        TEST_REQUIRE(instance.GetDrawable()->GetRenderPass() == game::DrawableItemClass::RenderPass::MaskCover);
        TEST_REQUIRE(instance.GetRigidBody()->GetPolygonShapeId() == "shape");
        TEST_REQUIRE(instance->GetTextItem());
        TEST_REQUIRE(instance->GetTextItem()->GetText() == "jeesus ajaa mopolla");
        TEST_REQUIRE(instance->GetTextItem()->GetFontSize() == 18);
        TEST_REQUIRE(instance->GetTextItem()->GetFontName() == "fontname.otf");
        TEST_REQUIRE(instance->GetTextItem()->GetRasterWidth() == 100);
        TEST_REQUIRE(instance->GetTextItem()->GetRasterHeight() == 200);
        TEST_REQUIRE(instance->GetSpatialNode()->TestFlag(game::SpatialNodeClass::Flags::ReportOverlap));
        TEST_REQUIRE(instance->GetSpatialNode()->GetShape() == game::SpatialNodeClass::Shape::AABB);
        TEST_REQUIRE(instance->GetFixture()->GetCollisionShape() == game::FixtureClass::CollisionShape::Circle);
        TEST_REQUIRE(instance->GetMapNode()->GetSortPoint() == glm::vec2(2.0f, 3.0f));

        instance.SetName("foobar");
        instance.SetSize(glm::vec2(200.0f, 200.0f));
        instance.SetTranslation(glm::vec2(350.0f, -350.0f));
        instance.SetScale(glm::vec2(1.0f, 1.0f));
        instance.SetRotation(2.5f);
        TEST_REQUIRE(instance.GetName()        == "foobar");
        TEST_REQUIRE(instance.GetSize()        == glm::vec2(200.0f, 200.0f));
        TEST_REQUIRE(instance.GetTranslation() == glm::vec2(350.0f, -350.0f));
        TEST_REQUIRE(instance.GetScale()       == glm::vec2(1.0f, 1.0f));
        TEST_REQUIRE(instance.GetRotation()    == real::float32(2.5f));
    }
}

void unit_test_entity_class()
{
    TEST_CASE(test::Type::Feature)

    game::EntityClass entity;
    entity.SetName("TestEntityClass");
    entity.SetLifetime(5.0f);
    entity.SetFlag(game::EntityClass::Flags::UpdateEntity, false);
    entity.SetFlag(game::EntityClass::Flags::WantsMouseEvents, true);
    entity.SetScriptFileId("script_123.lua");
    entity.SetTag("foo bar");
    {
        game::EntityNodeClass node;
        node.SetName("root");
        node.SetTranslation(glm::vec2(10.0f, 10.0f));
        node.SetSize(glm::vec2(10.0f, 10.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        entity.AddNode(std::move(node));
    }
    {
        game::EntityNodeClass node;
        node.SetName("child_1");
        node.SetTranslation(glm::vec2(10.0f, 10.0f));
        node.SetSize(glm::vec2(2.0f, 2.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        entity.AddNode(std::move(node));
    }
    {
        game::EntityNodeClass node;
        node.SetName("child_2");
        node.SetTranslation(glm::vec2(-20.0f, -20.0f));
        node.SetSize(glm::vec2(2.0f, 2.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        entity.AddNode(std::move(node));
    }

    {
        game::AnimationClass track;
        track.SetName("test1");
        entity.AddAnimation(track);
    }
    {
        game::AnimationClass track;
        track.SetName("test2");
        entity.AddAnimation(track);
        entity.SetIdleTrackId(track.GetId());
    }

    {
        game::ScriptVar foo("something", 123, game::ScriptVar::ReadOnly);
        game::ScriptVar bar("other_thing", std::string("jallukola"), game::ScriptVar::ReadWrite);
        game::ScriptVar arr("array", std::vector<int>{1, 8, -1}, game::ScriptVar::ReadWrite);
        entity.AddScriptVar(foo);
        entity.AddScriptVar(bar);
        entity.AddScriptVar(arr);

        auto* node = entity.FindNodeByName("child_2");
        // node reference variable.
        game::ScriptVar::EntityNodeReference  ref;
        ref.id = node->GetId();
        game::ScriptVar var("node", ref, false);
        entity.AddScriptVar(std::move(var));
    }

    // state controller
    {
        game::EntityStateClass src_state;
        src_state.SetName("src_state");

        game::EntityStateClass dst_state;
        dst_state.SetName("dst_state");

        game::EntityStateTransitionClass transition;
        transition.SetName("transition");
        transition.SetSrcStateId("srcId");
        transition.SetDstStateId("dstId");
        transition.SetDuration(1.0f);

        game::EntityStateControllerClass state_controller;
        state_controller.SetName("animator");
        state_controller.AddState(std::move(src_state));
        state_controller.AddState(std::move(dst_state));
        state_controller.AddTransition(std::move(transition));
        state_controller.SetInitialStateId("1234");
        entity.SetStateController(std::move(state_controller));
    }

    // physics joint
    {
        game::EntityClass::PhysicsJoint joint;
        joint.name = "distance-joint";
        joint.dst_node_id = entity.GetNode(0).GetId();
        joint.src_node_id = entity.GetNode(1).GetId();
        joint.type        = game::EntityClass::PhysicsJointType::Distance;
        joint.id          = base::RandomString(10);
        joint.src_node_anchor_point = glm::vec2(-1.0f, 2.0f);
        joint.dst_node_anchor_point = glm::vec2(2.0f, -1.0f);

        game::EntityClass::DistanceJointParams params;
        params.damping = 2.0f;
        params.stiffness = 3.0f;
        params.min_distance = 4.0f;
        params.max_distance = 5.0f;
        joint.params = params;
        entity.AddJoint(std::move(joint));
    }
    // physics joint
    {
        game::EntityClass::PhysicsJoint joint;
        joint.name = "revolute-joint";
        joint.dst_node_id = entity.GetNode(0).GetId();
        joint.src_node_id = entity.GetNode(1).GetId();
        joint.type        = game::EntityClass::PhysicsJointType::Revolute;
        joint.id          = base::RandomString(10);
        joint.src_node_anchor_point = glm::vec2(-1.0f, 2.0f);
        joint.dst_node_anchor_point = glm::vec2(2.0f, -1.0f);

        game::EntityClass::RevoluteJointParams params;
        params.enable_limit = true;
        params.enable_motor = true;
        params.lower_angle_limit = game::FRadians(1.0f);
        params.upper_angle_limit = game::FRadians(2.0f);
        params.motor_speed = 2.0f;
        params.motor_torque = 1.5f;
        joint.params = params;
        entity.AddJoint(std::move(joint));
    }

    // physics joint
    {
        game::EntityClass::PhysicsJoint joint;
        joint.name = "weld-joint";
        joint.dst_node_id = entity.GetNode(0).GetId();
        joint.src_node_id = entity.GetNode(1).GetId();
        joint.type        = game::EntityClass::PhysicsJointType::Weld;
        joint.id          = base::RandomString(10);
        joint.src_node_anchor_point = glm::vec2(-1.0f, 2.0f);
        joint.dst_node_anchor_point = glm::vec2(2.0f, -1.0f);

        game::EntityClass::WeldJointParams params;
        params.stiffness = 2.0f;
        params.damping = 1.5f;
        joint.params = params;
        entity.AddJoint(std::move(joint));
    }

    // physics joint
    {
        game::EntityClass::PhysicsJoint joint;
        joint.name = "prismatic-joint";
        joint.dst_node_id = entity.GetNode(0).GetId();
        joint.src_node_id = entity.GetNode(1).GetId();
        joint.type        = game::EntityClass::PhysicsJointType::Prismatic;
        joint.id          = base::RandomString(10);
        joint.src_node_anchor_point = glm::vec2(-1.0f, 2.0f);
        joint.dst_node_anchor_point = glm::vec2(2.0f, -1.0f);

        game::EntityClass::PrismaticJointParams params;
        params.enable_limit = true;
        params.enable_motor = true;
        params.direction_angle = game::FRadians(45.0f);
        params.motor_speed = 2.0f;
        params.motor_torque = 1.5f;
        params.lower_limit = 1.0f;
        params.upper_limit = 2.0f;
        joint.params = params;
        entity.AddJoint(std::move(joint));
    }

    // curve
    {
        game::CurveData curve;
        curve.AppendPoint(game::CurvePoint(game::Float3(0.0f,  0.0f, 0.0f), game::Float3(1.0f, 0.0f, 0.0f), game::Float2(0.0f, 0.0f), 0.1f));
        curve.AppendPoint(game::CurvePoint(game::Float3(1.0f, -1.0f, 0.0f), game::Float3(1.0f, 0.0f, 0.0f), game::Float2(0.5f, 0.0f), 0.2f));
        curve.AppendPoint(game::CurvePoint(game::Float3(2.0f,  0.0f, 0.0f), game::Float3(1.0f, 0.0f, 0.0f), game::Float2(1.0f, 0.0f), 0.3f));
        curve.AppendPoint(game::CurvePoint(game::Float3(3.0f, -1.0f, 0.0f), game::Float3(1.0f, 0.0f, 0.0f), game::Float2(1.0f, 1.0f), 0.4f));

        game::CurveClass klass;
        klass.SetName("curve");
        klass.SetCurveType(game::CurveClass::Type::Polyline);
        klass.SetJointStyle(game::CurveClass::JointStyle::Round);
        klass.SetEndCapStyle(game::CurveClass::EndCapStyle::Square);
        klass.SetWidthOverride(3.0f);
        klass.SetCurve(std::move(curve));
        entity.AddCurve(std::move(klass));
    }

    // joint property animator (needed for joint ID mapping on clone)
    {
        game::PropertyAnimatorClass prop;
        prop.SetJointId(entity.GetJoint(0).GetId());
        prop.SetName("Joint Animator");

        game::AnimationClass anim;
        anim.SetName("Joint Animation");
        anim.AddAnimator(prop);

        entity.AddAnimation(anim);

    }


    TEST_REQUIRE(entity.GetName() == "TestEntityClass");
    TEST_REQUIRE(entity.GetLifetime() == real::float32(5.0f));
    TEST_REQUIRE(entity.GetScriptFileId() == "script_123.lua");
    TEST_REQUIRE(entity.GetTag() == "foo bar");
    TEST_REQUIRE(entity.GetNumNodes() == 3);
    TEST_REQUIRE(entity.GetNode(0).GetName() == "root");
    TEST_REQUIRE(entity.GetNode(1).GetName() == "child_1");
    TEST_REQUIRE(entity.GetNode(2).GetName() == "child_2");
    TEST_REQUIRE(entity.FindNodeByName("root"));
    TEST_REQUIRE(entity.FindNodeByName("child_1"));
    TEST_REQUIRE(entity.FindNodeByName("child_2"));
    TEST_REQUIRE(entity.FindNodeByName("foobar") == nullptr);
    TEST_REQUIRE(entity.FindNodeById(entity.GetNode(0).GetId()));
    TEST_REQUIRE(entity.FindNodeById(entity.GetNode(1).GetId()));
    TEST_REQUIRE(entity.FindNodeById("asg") == nullptr);
    TEST_REQUIRE(entity.GetNumAnimations() == 3);
    TEST_REQUIRE(entity.FindAnimationByName("test1"));
    TEST_REQUIRE(entity.FindAnimationByName("sdgasg") == nullptr);
    TEST_REQUIRE(entity.GetIdleTrackId() == entity.GetAnimation(1).GetId());
    TEST_REQUIRE(entity.GetNumScriptVars() == 4);
    TEST_REQUIRE(entity.GetScriptVar(0).GetName() == "something");
    TEST_REQUIRE(entity.GetScriptVar(0).GetValue<int>() == 123);
    TEST_REQUIRE(entity.GetScriptVar(0).IsReadOnly() == true);
    TEST_REQUIRE(entity.GetScriptVar(0).IsArray() == false);
    TEST_REQUIRE(entity.GetScriptVar(1).GetName() == "other_thing");
    TEST_REQUIRE(entity.GetScriptVar(1).GetValue<std::string>() == "jallukola");
    TEST_REQUIRE(entity.GetScriptVar(1).IsReadOnly() == false);
    TEST_REQUIRE(entity.GetScriptVar(1).IsArray() == false);
    TEST_REQUIRE(entity.GetScriptVar(2).GetName() == "array");
    TEST_REQUIRE(entity.GetScriptVar(2).IsReadOnly() == false);
    TEST_REQUIRE(entity.GetScriptVar(2).IsArray() == true);
    TEST_REQUIRE(entity.FindScriptVarByName("foobar") == nullptr);
    TEST_REQUIRE(entity.FindScriptVarByName("something"));
    TEST_REQUIRE(entity.GetNumJoints() == 4);
    TEST_REQUIRE(entity.GetJoint(0).dst_node_id == entity.GetNode(0).GetId());
    TEST_REQUIRE(entity.GetJoint(0).src_node_id == entity.GetNode(1).GetId());
    TEST_REQUIRE(entity.GetNumCurves() == 1);
    TEST_REQUIRE(entity.GetCurve(0).GetName() == "curve");
    TEST_REQUIRE(entity.GetCurve(0).GetCurveType() == game::CurveClass::Type::Polyline);
    TEST_REQUIRE(entity.GetCurve(0).GetJointStyle() == game::CurveClass::JointStyle::Round);
    TEST_REQUIRE(entity.GetCurve(0).GetEndCapStyle() == game::CurveClass::EndCapStyle::Square);
    TEST_REQUIRE(entity.GetCurve(0).HasWidthOverride() == true);
    TEST_REQUIRE(entity.GetCurve(0).GetWidthOverride() == 3.0f);
    TEST_REQUIRE(entity.FindCurveByName("curve") == &entity.GetCurve(0));
    TEST_REQUIRE(entity.FindCurveByName("foobar") == nullptr);
    TEST_REQUIRE(entity.FindCurveById(entity.GetCurve(0).GetClassId()) == &entity.GetCurve(0));
    TEST_REQUIRE(entity.FindCurveById("foobar") == nullptr);
    TEST_REQUIRE(entity.HasStateController());
    TEST_REQUIRE(entity.GetStateController()->GetNumStates() == 2);
    TEST_REQUIRE(entity.GetStateController()->GetNumTransitions() == 1);
    TEST_REQUIRE(entity.GetStateController()->GetState(0).GetName() == "src_state");
    TEST_REQUIRE(entity.GetStateController()->GetState(1).GetName() == "dst_state");
    TEST_REQUIRE(entity.GetStateController()->GetTransition(0).GetSrcStateId() == "srcId");
    TEST_REQUIRE(entity.GetStateController()->GetTransition(0).GetDstStateId() == "dstId");

    // test linking.
    entity.LinkChild(nullptr, entity.FindNodeByName("root"));
    entity.LinkChild(entity.FindNodeByName("root"), entity.FindNodeByName("child_1"));
    entity.LinkChild(entity.FindNodeByName("root"), entity.FindNodeByName("child_2"));
    TEST_REQUIRE(WalkTree(entity) == "root child_1 child_2");

    // serialization
    {
        data::JsonObject json;
        entity.IntoJson(json);
        //std::cout << json.ToString();
        game::EntityClass ret;
        TEST_REQUIRE(ret.FromJson(json));
        TEST_REQUIRE(ret.GetName() == "TestEntityClass");
        TEST_REQUIRE(ret.GetNumNodes() == 3);
        TEST_REQUIRE(ret.GetNode(0).GetName() == "root");
        TEST_REQUIRE(ret.GetNode(1).GetName() == "child_1");
        TEST_REQUIRE(ret.GetNode(2).GetName() == "child_2");
        TEST_REQUIRE(ret.GetId() == entity.GetId());
        TEST_REQUIRE(ret.HasStateController());
        TEST_REQUIRE(ret.GetHash() == entity.GetHash());
        TEST_REQUIRE(ret.GetNumAnimations() == 3);
        TEST_REQUIRE(ret.FindAnimationByName("test1"));
        TEST_REQUIRE(ret.GetNumScriptVars() == 4);
        TEST_REQUIRE(ret.GetScriptVar(0).GetName() == "something");
        TEST_REQUIRE(ret.GetScriptVar(0).GetValue<int>() == 123);
        TEST_REQUIRE(ret.GetScriptVar(0).IsReadOnly() == true);
        TEST_REQUIRE(ret.GetScriptVar(0).IsArray() == false);
        TEST_REQUIRE(ret.GetScriptVar(1).GetName() == "other_thing");
        TEST_REQUIRE(ret.GetScriptVar(1).GetValue<std::string>() == "jallukola");
        TEST_REQUIRE(ret.GetScriptVar(1).IsReadOnly() == false);
        TEST_REQUIRE(ret.GetScriptVar(1).IsArray() == false);
        TEST_REQUIRE(ret.GetScriptVar(2).GetName() == "array");
        TEST_REQUIRE(ret.GetScriptVar(2).IsReadOnly() == false);
        TEST_REQUIRE(ret.GetScriptVar(2).IsArray() == true);
        TEST_REQUIRE(ret.GetNumJoints() == 4);

        {
            TEST_REQUIRE(ret.GetJoint(0).name == "distance-joint");
            TEST_REQUIRE(ret.GetJoint(0).dst_node_id == entity.GetNode(0).GetId());
            TEST_REQUIRE(ret.GetJoint(0).src_node_id == entity.GetNode(1).GetId());
            TEST_REQUIRE(ret.GetJoint(0).src_node_anchor_point == glm::vec2(-1.0f, 2.0f));
            TEST_REQUIRE(ret.GetJoint(0).dst_node_anchor_point == glm::vec2(2.0f, -1.0f));
            const auto* joint_params = std::get_if<game::EntityClass::DistanceJointParams>(&entity.GetJoint(0).params);
            TEST_REQUIRE(joint_params);

            TEST_REQUIRE(joint_params->damping == real::float32(2.0f));
            TEST_REQUIRE(joint_params->stiffness == real::float32(3.0f));
            TEST_REQUIRE(joint_params->min_distance.has_value());
            TEST_REQUIRE(joint_params->max_distance.has_value());
            TEST_REQUIRE(joint_params->min_distance.value() == real::float32(4.0f));
            TEST_REQUIRE(joint_params->max_distance.value() == real::float32(5.0f));
        }

        {
            TEST_REQUIRE(ret.GetJoint(1).name == "revolute-joint");
            TEST_REQUIRE(ret.GetJoint(1).dst_node_id == entity.GetNode(0).GetId());
            TEST_REQUIRE(ret.GetJoint(1).src_node_id == entity.GetNode(1).GetId());
            TEST_REQUIRE(ret.GetJoint(1).src_node_anchor_point == glm::vec2(-1.0f, 2.0f));
            TEST_REQUIRE(ret.GetJoint(1).dst_node_anchor_point == glm::vec2(2.0f, -1.0f));
            const auto* joint_params = std::get_if<game::EntityClass::RevoluteJointParams>(&entity.GetJoint(1).params);
            TEST_REQUIRE(joint_params);
            TEST_REQUIRE(joint_params->enable_limit == true);
            TEST_REQUIRE(joint_params->enable_motor == true);
            TEST_REQUIRE(joint_params->lower_angle_limit == game::FRadians(1.0f));
            TEST_REQUIRE(joint_params->upper_angle_limit == game::FRadians(2.0f));
            TEST_REQUIRE(joint_params->motor_speed  == real::float32(2.0f));
            TEST_REQUIRE(joint_params->motor_torque == real::float32(1.5f));
        }

        {
            TEST_REQUIRE(ret.GetJoint(2).name == "weld-joint");
            TEST_REQUIRE(ret.GetJoint(2).dst_node_id == entity.GetNode(0).GetId());
            TEST_REQUIRE(ret.GetJoint(2).src_node_id == entity.GetNode(1).GetId());
            TEST_REQUIRE(ret.GetJoint(2).dst_node_id == entity.GetNode(0).GetId());
            TEST_REQUIRE(ret.GetJoint(2).src_node_id == entity.GetNode(1).GetId());
            const auto* joint_params = std::get_if<game::EntityClass::WeldJointParams>(&entity.GetJoint(2).params);
            TEST_REQUIRE(joint_params);
            TEST_REQUIRE(joint_params->stiffness == real::float32(2.0f));
            TEST_REQUIRE(joint_params->damping == real::float32(1.5f));
        }

        {
            TEST_REQUIRE(ret.GetJoint(3).name == "prismatic-joint");
            TEST_REQUIRE(ret.GetJoint(3).dst_node_id == entity.GetNode(0).GetId());
            TEST_REQUIRE(ret.GetJoint(3).src_node_id == entity.GetNode(1).GetId());
            TEST_REQUIRE(ret.GetJoint(3).dst_node_id == entity.GetNode(0).GetId());
            TEST_REQUIRE(ret.GetJoint(3).src_node_id == entity.GetNode(1).GetId());
            const auto* joint_params = std::get_if<game::EntityClass::PrismaticJointParams>(&entity.GetJoint(3).params);
            TEST_REQUIRE(joint_params);
            TEST_REQUIRE(joint_params->enable_limit == true);
            TEST_REQUIRE(joint_params->enable_motor == true);
            TEST_REQUIRE(joint_params->direction_angle == game::FRadians(45.0f));
            TEST_REQUIRE(joint_params->motor_speed == real::float32(2.0f));
            TEST_REQUIRE(joint_params->motor_torque == real::float32(1.5f));
            TEST_REQUIRE(joint_params->lower_limit == real::float32(1.0f));
            TEST_REQUIRE(joint_params->upper_limit == real::float32(2.0f));

        }


        TEST_REQUIRE(ret.GetNumCurves() == 1);
        TEST_REQUIRE(ret.GetCurve(0).GetClassId() == entity.GetCurve(0).GetClassId());
        TEST_REQUIRE(ret.GetCurve(0).GetName() == "curve");
        TEST_REQUIRE(ret.GetCurve(0).GetCurveType() == game::CurveClass::Type::Polyline);
        TEST_REQUIRE(ret.GetCurve(0).GetJointStyle() == game::CurveClass::JointStyle::Round);
        TEST_REQUIRE(ret.GetCurve(0).GetEndCapStyle() == game::CurveClass::EndCapStyle::Square);
        TEST_REQUIRE(ret.GetCurve(0).GetCurve().GetHash() == entity.GetCurve(0).GetCurve().GetHash());
        TEST_REQUIRE(ret.GetCurve(0).GetHash() == entity.GetCurve(0).GetHash());

        TEST_REQUIRE(ret.HasStateController());
        TEST_REQUIRE(ret.GetStateController()->GetNumStates() == 2);
        TEST_REQUIRE(ret.GetStateController()->GetNumTransitions() == 1);
        TEST_REQUIRE(ret.GetStateController()->GetState(0).GetName() == "src_state");
        TEST_REQUIRE(ret.GetStateController()->GetState(1).GetName() == "dst_state");
        TEST_REQUIRE(ret.GetStateController()->GetTransition(0).GetSrcStateId() == "srcId");
        TEST_REQUIRE(ret.GetStateController()->GetTransition(0).GetDstStateId() == "dstId");
        TEST_REQUIRE(WalkTree(ret) == "root child_1 child_2");
    }

    // copy construction and assignment
    {
        auto copy(entity);
        TEST_REQUIRE(copy.GetId() == entity.GetId());
        TEST_REQUIRE(copy.GetHash() == entity.GetHash());
        TEST_REQUIRE(copy.GetNumAnimations() == 3);
        TEST_REQUIRE(copy.FindAnimationByName("test1"));
        TEST_REQUIRE(WalkTree(copy) == "root child_1 child_2");
        TEST_REQUIRE(copy.GetNumCurves() == 1);
        TEST_REQUIRE(copy.GetCurve(0).GetClassId() == entity.GetCurve(0).GetClassId());
        TEST_REQUIRE(copy.GetCurve(0).GetHash() == entity.GetCurve(0).GetHash());
        TEST_REQUIRE(&copy.GetCurve(0) != &entity.GetCurve(0));

        game::EntityClass temp;
        temp = entity;
        TEST_REQUIRE(temp.GetId() == entity.GetId());
        TEST_REQUIRE(temp.GetHash() == entity.GetHash());
        TEST_REQUIRE(temp.GetNumAnimations() == 3);
        TEST_REQUIRE(temp.FindAnimationByName("test1"));
        TEST_REQUIRE(WalkTree(temp) == "root child_1 child_2");
        TEST_REQUIRE(temp.GetNumCurves() == 1);
        TEST_REQUIRE(temp.GetCurve(0).GetClassId() == entity.GetCurve(0).GetClassId());
        TEST_REQUIRE(temp.GetCurve(0).GetHash() == entity.GetCurve(0).GetHash());
        TEST_REQUIRE(&temp.GetCurve(0) != &entity.GetCurve(0));
    }

    // curve set/delete
    {
        auto copy(entity);

        game::CurveClass curve(entity.GetCurve(0), "foobar");
        curve.SetName("other-curve");
        copy.AddCurve(curve);
        TEST_REQUIRE(copy.GetNumCurves() == 2);
        TEST_REQUIRE(copy.FindCurveById("foobar") == &copy.GetCurve(1));
        TEST_REQUIRE(copy.FindCurveByName("other-curve") == &copy.GetCurve(1));

        curve.SetName("set-curve");
        copy.SetCurve(1, curve);
        TEST_REQUIRE(copy.GetNumCurves() == 2);
        TEST_REQUIRE(copy.GetCurve(1).GetName() == "set-curve");
        TEST_REQUIRE(copy.FindCurveByName("other-curve") == nullptr);

        copy.DeleteCurveById("foobar");
        TEST_REQUIRE(copy.GetNumCurves() == 1);
        TEST_REQUIRE(copy.FindCurveById("foobar") == nullptr);
        TEST_REQUIRE(copy.GetCurve(0).GetName() == "curve");

        copy.DeleteCurve(0);
        TEST_REQUIRE(copy.GetNumCurves() == 0);
        TEST_REQUIRE(entity.GetNumCurves() == 1);
    }

    // clone
    {
        auto clone(entity.Clone());
        TEST_REQUIRE(clone.GetName() == "TestEntityClass");
        TEST_REQUIRE(clone.GetScriptFileId() == "script_123.lua");
        TEST_REQUIRE(clone.GetLifetime() == real::float32(5.0f));
        TEST_REQUIRE(clone.TestFlag(game::EntityClass::Flags::UpdateEntity) == false);
        TEST_REQUIRE(clone.TestFlag(game::EntityClass::Flags::WantsMouseEvents) == true);
        TEST_REQUIRE(clone.GetNumAnimations() == 3);
        TEST_REQUIRE(clone.FindAnimationByName("test1"));
        TEST_REQUIRE(clone.FindAnimationByName("test2"));
        TEST_REQUIRE(clone.GetIdleTrackId() == clone.GetAnimation(1).GetId());
        TEST_REQUIRE(clone.GetNumNodes() == 3);
        TEST_REQUIRE(clone.GetNode(0).GetName() == "root");
        TEST_REQUIRE(clone.GetNode(1).GetName() == "child_1");
        TEST_REQUIRE(clone.GetNode(2).GetName() == "child_2");
        TEST_REQUIRE(clone.GetId() != entity.GetId());
        TEST_REQUIRE(clone.GetHash() != entity.GetHash());
        TEST_REQUIRE(clone.GetNumAnimations() == 3);
        TEST_REQUIRE(clone.FindAnimationByName("test1"));
        TEST_REQUIRE(WalkTree(clone) == "root child_1 child_2");
        TEST_REQUIRE(clone.GetNumCurves() == 1);
        TEST_REQUIRE(clone.GetCurve(0).GetClassId() != entity.GetCurve(0).GetClassId());
        TEST_REQUIRE(clone.GetCurve(0).GetName() == "curve");
        TEST_REQUIRE(clone.GetCurve(0).GetCurveType() == game::CurveClass::Type::Polyline);
        TEST_REQUIRE(clone.GetCurve(0).GetCurve().GetHash() == entity.GetCurve(0).GetCurve().GetHash());

        TEST_REQUIRE(clone.GetNumJoints() == 4);
        {
            TEST_REQUIRE(clone.GetJoint(0).name == "distance-joint");
            TEST_REQUIRE(clone.GetJoint(0).dst_node_id == clone.GetNode(0).GetId());
            TEST_REQUIRE(clone.GetJoint(0).src_node_id == clone.GetNode(1).GetId());
            TEST_REQUIRE(clone.GetJoint(0).src_node_anchor_point == glm::vec2(-1.0f, 2.0f));
            TEST_REQUIRE(clone.GetJoint(0).dst_node_anchor_point == glm::vec2(2.0f, -1.0f));
            const auto* joint_params = std::get_if<game::EntityClass::DistanceJointParams>(&clone.GetJoint(0).params);;
            TEST_REQUIRE(joint_params);
            TEST_REQUIRE(joint_params->damping == real::float32(2.0f));
            TEST_REQUIRE(joint_params->stiffness == real::float32(3.0f));
            TEST_REQUIRE(joint_params->min_distance.has_value());
            TEST_REQUIRE(joint_params->max_distance.has_value());
            TEST_REQUIRE(joint_params->min_distance.value() == real::float32(4.0f));
            TEST_REQUIRE(joint_params->max_distance.value() == real::float32(5.0f));
        }
        {
            TEST_REQUIRE(clone.GetJoint(1).name == "revolute-joint");
            TEST_REQUIRE(clone.GetJoint(1).dst_node_id == clone.GetNode(0).GetId());
            TEST_REQUIRE(clone.GetJoint(1).src_node_id == clone.GetNode(1).GetId());
            TEST_REQUIRE(clone.GetJoint(1).src_node_anchor_point == glm::vec2(-1.0f, 2.0f));
            TEST_REQUIRE(clone.GetJoint(1).dst_node_anchor_point == glm::vec2(2.0f, -1.0f));
            const auto* joint_params = std::get_if<game::EntityClass::RevoluteJointParams>(&clone.GetJoint(1).params);
            TEST_REQUIRE(joint_params);
            TEST_REQUIRE(joint_params->enable_limit == true);
            TEST_REQUIRE(joint_params->enable_motor == true);
            TEST_REQUIRE(joint_params->lower_angle_limit == game::FRadians(1.0f));
            TEST_REQUIRE(joint_params->upper_angle_limit == game::FRadians(2.0f));
            TEST_REQUIRE(joint_params->motor_speed  == real::float32(2.0f));
            TEST_REQUIRE(joint_params->motor_torque == real::float32(1.5f));
        }

        const auto* joint_animation = clone.FindAnimationByName("Joint Animation");
        TEST_REQUIRE(joint_animation);
        TEST_REQUIRE(joint_animation->GetNumAnimators() == 1);
        const auto* joint_animator = game::AsPropertyAnimatorClass(&joint_animation->GetAnimatorClass(0));
        TEST_REQUIRE(joint_animator);
        TEST_REQUIRE(joint_animator->GetJointId() == clone.GetJoint(0).GetId());

        const auto* node = clone.FindNodeByName("child_2");
        const auto& var = clone.GetScriptVar(3);
        TEST_REQUIRE(var.GetType() == game::ScriptVar::Type::EntityNodeReference);
        TEST_REQUIRE(var.GetValue<game::ScriptVar::EntityNodeReference>().id == node->GetId());
    }

    // remember, the shape is aligned around the position

    // hit testing
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({0.0f, 0.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.empty());
        TEST_REQUIRE(hitpos.empty());

        entity.CoarseHitTest({6.0f, 6.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(hits[0]->GetName() == "root");
        TEST_REQUIRE(math::equals(1.0f, hitpos[0].x));
        TEST_REQUIRE(math::equals(1.0f, hitpos[0].y));

        hits.clear();
        hitpos.clear();
        entity.CoarseHitTest({20.0f, 20.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(hits[0]->GetName() == "child_1");
        TEST_REQUIRE(math::equals(1.0f, hitpos[0].x));
        TEST_REQUIRE(math::equals(1.0f, hitpos[0].y));
    }

    // whole bounding box.
    {
        const auto& box = entity.GetBoundingRect();
        TEST_REQUIRE(math::equals(-11.0f, box.GetX()));
        TEST_REQUIRE(math::equals(-11.0f, box.GetY()));
        TEST_REQUIRE(math::equals(32.0f, box.GetWidth()));
        TEST_REQUIRE(math::equals(32.0f, box.GetHeight()));
    }

    // node bounding rect/box
    {
        const auto* node = entity.FindNodeByName("root");
        const auto& rect = entity.FindNodeBoundingRect(node);
        TEST_REQUIRE(math::equals(5.0f, rect.GetX()));
        TEST_REQUIRE(math::equals(5.0f, rect.GetY()));
        TEST_REQUIRE(math::equals(10.0f, rect.GetWidth()));
        TEST_REQUIRE(math::equals(10.0f, rect.GetHeight()));

        const auto& box = entity.FindNodeBoundingBox(node);
        TEST_REQUIRE(box.GetTopLeft() == glm::vec2(5.0f, 5.0f));
        TEST_REQUIRE(math::equals(10.0f, box.GetWidth()));
        TEST_REQUIRE(math::equals(10.0f, box.GetHeight()));

        auto ret = entity.MapCoordsToNodeBox({10.0f, 10.0f}, node);
        TEST_REQUIRE(ret == glm::vec2(5.0f, 5.0f));
        ret = entity.MapCoordsToNodeBox({5.0f, 5.0f}, node);
        TEST_REQUIRE(ret == glm::vec2(0.0f, 0.0f));
        ret = entity.MapCoordsToNodeBox({15.0f, 15.0f}, node);
        TEST_REQUIRE(ret == glm::vec2(10.0f, 10.0f));

        ret = entity.MapCoordsFromNodeBox({5.0f, 5.0f}, node);
        TEST_REQUIRE(ret == glm::vec2(10.0f, 10.0f));

        ret = entity.MapCoordsFromNodeBox({0.0f, 0.0f}, node);
        TEST_REQUIRE(ret == glm::vec2(5.0f, 5.0f));

    }

    // node bounding box
    {
        const auto* node = entity.FindNodeByName("child_1");
        const auto box = entity.FindNodeBoundingRect(node);
        TEST_REQUIRE(math::equals(19.0f, box.GetX()));
        TEST_REQUIRE(math::equals(19.0f, box.GetY()));
        TEST_REQUIRE(math::equals(2.0f, box.GetWidth()));
        TEST_REQUIRE(math::equals(2.0f, box.GetHeight()));
    }

    // coordinate mapping
    {
        const auto* node = entity.FindNodeByName("child_1");
        auto vec = entity.MapCoordsFromNodeBox({1.0f, 1.0f}, node);
        TEST_REQUIRE(math::equals(20.0f, vec.x));
        TEST_REQUIRE(math::equals(20.0f, vec.y));

        // inverse operation to MapCoordsFromNodeBox
        vec = entity.MapCoordsToNodeBox({20.0f, 20.0f}, node);
        TEST_REQUIRE(math::equals(1.0f, vec.x));
        TEST_REQUIRE(math::equals(1.0f, vec.y));
    }

    // test delete node
    {
        TEST_REQUIRE(entity.GetNumNodes() == 3);
        entity.DeleteNode(entity.FindNodeByName("child_2"));
        TEST_REQUIRE(entity.GetNumNodes() == 2);
        entity.DeleteNode(entity.FindNodeByName("root"));
        TEST_REQUIRE(entity.GetNumNodes() == 0);
    }
}


void unit_test_entity_instance()
{
    TEST_CASE(test::Type::Feature)

    game::EntityClass klass;
    {
        game::EntityNodeClass node;
        node.SetName("root");
        node.SetTranslation(glm::vec2(10.0f, 10.0f));
        node.SetSize(glm::vec2(10.0f, 10.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        klass.AddNode(std::move(node));
    }
    {
        game::EntityNodeClass node;
        node.SetName("child_1");
        node.SetTranslation(glm::vec2(10.0f, 10.0f));
        node.SetSize(glm::vec2(2.0f, 2.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        klass.AddNode(std::move(node));
    }
    {
        game::EntityNodeClass node;
        node.SetName("child_2");
        node.SetTranslation(glm::vec2(-20.0f, -20.0f));
        node.SetSize(glm::vec2(2.0f, 2.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        klass.AddNode(std::move(node));
    }
    {
        game::EntityNodeClass node;
        node.SetName("child_3");
        node.SetTranslation(glm::vec2(-20.0f, -20.0f));
        node.SetSize(glm::vec2(2.0f, 2.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        klass.AddNode(std::move(node));
    }
    {
        game::ScriptVar foo("foo", 123, game::ScriptVar::ReadWrite);
        game::ScriptVar bar("bar", 1.0f, game::ScriptVar::ReadOnly);
        klass.AddScriptVar(foo);
        klass.AddScriptVar(std::move(bar));
    }

    klass.LinkChild(nullptr, klass.FindNodeByName("root"));
    klass.LinkChild(klass.FindNodeByName("root"), klass.FindNodeByName("child_1"));
    klass.LinkChild(klass.FindNodeByName("root"), klass.FindNodeByName("child_2"));
    klass.LinkChild(klass.FindNodeByName("child_1"), klass.FindNodeByName("child_3"));
    TEST_REQUIRE(WalkTree(klass) == "root child_1 child_3 child_2");


    // create entity instance

    // test initial state.
    game::Entity instance(klass);
    TEST_REQUIRE(instance.GetNumNodes() == 4);
    TEST_REQUIRE(instance.GetNode(0).GetName() == "root");
    TEST_REQUIRE(instance.GetNode(1).GetName() == "child_1");
    TEST_REQUIRE(instance.GetNode(2).GetName() == "child_2");
    TEST_REQUIRE(instance.GetNode(3).GetName() == "child_3");
    TEST_REQUIRE(WalkTree(instance) == "root child_1 child_3 child_2");

    TEST_REQUIRE(instance.FindScriptVarByName("foo"));
    TEST_REQUIRE(instance.FindScriptVarByName("bar"));
    TEST_REQUIRE(instance.FindScriptVarByName("foo")->IsReadOnly() == false);
    TEST_REQUIRE(instance.FindScriptVarByName("bar")->IsReadOnly() == true);
    instance.FindScriptVarByName("foo")->SetValue(444);
    TEST_REQUIRE(instance.FindScriptVarByName("foo")->GetValue<int>() == 444);

    // todo: test more of the instance api
}

void unit_test_entity_clone_track_bug()
{
    TEST_CASE(test::Type::Feature)

    // cloning an entity class with animation track requires
    // remapping the node ids.
    game::EntityNodeClass node;
    node.SetName("root");

    game::TransformAnimatorClass actuator;
    actuator.SetNodeId(node.GetId());

    game::AnimationClass track;
    track.SetName("test1");
    track.AddAnimator(actuator);

    game::EntityClass klass;
    klass.AddNode(std::move(node));
    klass.AddAnimation(track);

    {
        auto clone = klass.Clone();
        const auto& cloned_node = clone.GetNode(0);
        const auto& cloned_track = clone.GetAnimation(0);
        TEST_REQUIRE(cloned_track.GetAnimatorClass(0).GetNodeId() == cloned_node.GetId());
    }
}

void unit_test_entity_class_coords()
{
    TEST_CASE(test::Type::Feature)

    game::EntityClass entity;
    entity.SetName("test");

    {
        game::EntityNodeClass node;
        node.SetName("node0");
        node.SetSize(glm::vec2(10.0f, 10.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);
        entity.LinkChild(nullptr,entity.AddNode(std::move(node)));
    }
    {
        game::EntityNodeClass node;
        node.SetName("node1");
        node.SetTranslation(glm::vec2(100.0f, 100.0f));
        node.SetSize(glm::vec2(50.0f, 10.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(math::Pi*0.5);
        entity.LinkChild(entity.FindNodeByName("node0"), entity.AddNode(std::move(node)));
    }

    // the hit coordinate is in the *model* space with the
    // top left corner of the model itself being at 0,0
    // and then extending to the width and height of the node's
    // width and height.
    // so anything that falls outside the range of x >= 0 && x <= width
    // and y >= 0 && y <= height is not within the model itself.
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({0.0f, 0.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(math::equals(5.0f, hitpos[0].x));
        TEST_REQUIRE(math::equals(5.0f, hitpos[0].y));
    }
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({-5.0f, -5.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(math::equals(0.0f, hitpos[0].x));
        TEST_REQUIRE(math::equals(0.0f, hitpos[0].y));
    }
    {
        // expected: outside the box.
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({-6.0f, -5.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 0);
    }
    {
        // expected: outside the box
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({-5.0f, -6.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 0);
    }
    {
        // expected: outside the box
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({6.0f, 0.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 0);
    }
    {
        // expected: outside the box
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({0.0f, 6.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 0);
    }

    // node1's transform is relative to node0
    // since they're linked together, remember it's rotated by 90deg
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({100.0f, 100.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(math::equals(25.0f, hitpos[0].x));
        TEST_REQUIRE(math::equals(5.0f, hitpos[0].y));
    }
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({100.0f, 75.0f}, &hits, &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(math::equals(0.0f, hitpos[0].x));
        TEST_REQUIRE(math::equals(5.0f, hitpos[0].y));
    }
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({105.0f , 75.0f}, &hits , &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(math::equals(0.0f , hitpos[0].x));
        TEST_REQUIRE(math::equals(0.0f , hitpos[0].y));
    }
    {
        std::vector<game::EntityNodeClass*> hits;
        std::vector<glm::vec2> hitpos;
        entity.CoarseHitTest({105.0f , 124.0f}, &hits , &hitpos);
        TEST_REQUIRE(hits.size() == 1);
        TEST_REQUIRE(hitpos.size() == 1);
        TEST_REQUIRE(math::equals(49.0f , hitpos[0].x));
        TEST_REQUIRE(math::equals(0.0f , hitpos[0].y));
    }

    // map coords to/from entity node's model
    // the coordinates that go in are in the entity coordinate space.
    // the coordinates that come out are relative to the nodes model
    // coordinate space. The model itself has width/size extent in this
    // space thus any results that fall outside x < 0 && x width or
    // y < 0 && y > height are not within the model's extents.
    {
        auto vec = entity.MapCoordsToNodeBox({0.0f, 0.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(5.0f, vec.x));
        TEST_REQUIRE(math::equals(5.0f, vec.y));
        vec = entity.MapCoordsFromNodeBox({5.0f, 5.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(0.0f, vec.x));
        TEST_REQUIRE(math::equals(0.0f, vec.y));

        vec = entity.MapCoordsToNodeBox({-5.0f, -5.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(0.0f, vec.x));
        TEST_REQUIRE(math::equals(0.0f, vec.y));
        vec = entity.MapCoordsFromNodeBox({0.0f, 0.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(-5.0f, vec.x));
        TEST_REQUIRE(math::equals(-5.0f, vec.y));

        vec = entity.MapCoordsToNodeBox({5.0f, 5.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(10.0f, vec.x));
        TEST_REQUIRE(math::equals(10.0f, vec.y));
        vec = entity.MapCoordsFromNodeBox({10.0f, 10.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(5.0f, vec.x));
        TEST_REQUIRE(math::equals(5.0f, vec.y));

        vec = entity.MapCoordsToNodeBox({15.0f, 15.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(20.0f, vec.x));
        TEST_REQUIRE(math::equals(20.0f, vec.y));
        vec = entity.MapCoordsFromNodeBox({20.0f, 20.0f}, entity.FindNodeByName("node0"));
        TEST_REQUIRE(math::equals(15.0f, vec.x));
        TEST_REQUIRE(math::equals(15.0f, vec.y));
    }
    {
        auto vec = entity.MapCoordsToNodeBox({100.0f, 100.0f}, entity.FindNodeByName("node1"));
        TEST_REQUIRE(math::equals(25.0f, vec.x));
        TEST_REQUIRE(math::equals(5.0f, vec.y));
        vec = entity.MapCoordsFromNodeBox({25.0f, 5.0f}, entity.FindNodeByName("node1"));
        TEST_REQUIRE(math::equals(100.0f, vec.x));
        TEST_REQUIRE(math::equals(100.0f, vec.y));

        vec = entity.MapCoordsToNodeBox({105.0f, 75.0f}, entity.FindNodeByName("node1"));
        TEST_REQUIRE(math::equals(0.0f, vec.x));
        TEST_REQUIRE(math::equals(0.0f, vec.y));
    }

}

// test the precision of the entity (node) transformations.
void unit_test_entity_transformation_precision()
{
    TEST_CASE(test::Type::Feature)

    game::EntityClass entity;

    // first node has a transformation without rotation.
    {
        game::EntityNodeClass node;
        node.SetName("first");
        node.SetSize(glm::vec2(200.0f, 200.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f); // radians
        entity.LinkChild(nullptr, entity.AddNode(std::move(node)));
    }
    // second node has a transformation with rotation.
    // the transformation relative to the parent should be such that
    // this node completely covers the first node.
    {
        game::EntityNodeClass node;
        node.SetName("second");
        node.SetSize(glm::vec2(200.0f, 200.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(math::Pi); // Pi radians, i.e. 180 degrees.
        entity.LinkChild(nullptr, entity.AddNode(std::move(node)));
    }

    // checking the node bounding rect (AABB)
    // note that this also really checks the matrix transforms
    // since the AABB computation is based on matrix transforms.
    {
        const auto& first = entity.FindNodeBoundingRect(entity.FindNodeByName("first"));
        const auto& second = entity.FindNodeBoundingRect(entity.FindNodeByName("second"));
        TEST_REQUIRE(first == second);
    }
}


void unit_test_entity_animation_state()
{
    TEST_CASE(test::Type::Feature)

    game::EntityClass entity_class;
    entity_class.SetName("entity");

    {
        game::EntityStateControllerClass klass;

        game::EntityStateClass idle;
        idle.SetName("idle");
        klass.AddState(idle);

        game::EntityStateClass run;
        run.SetName("run");
        klass.AddState(run);

        game::EntityStateClass jump;
        jump.SetName("jump");
        klass.AddState(jump);

        game::EntityStateTransitionClass idle_to_run;
        idle_to_run.SetName("idle to run");
        idle_to_run.SetSrcStateId(idle.GetId());
        idle_to_run.SetDstStateId(run.GetId());
        klass.AddTransition(idle_to_run);

        game::EntityStateTransitionClass run_to_idle;
        run_to_idle.SetName("run to idle");
        run_to_idle.SetSrcStateId(run.GetId());
        run_to_idle.SetDstStateId(idle.GetId());
        run_to_idle.SetDuration(1.0f);
        klass.AddTransition(run_to_idle);

        game::EntityStateTransitionClass idle_to_jump;
        idle_to_jump.SetName("idle to jump");
        idle_to_jump.SetSrcStateId(idle.GetId());
        idle_to_jump.SetDstStateId(jump.GetId());
        klass.AddTransition(idle_to_jump);

        game::EntityStateTransitionClass jump_to_idle;
        jump_to_idle.SetName("jump to idle");
        jump_to_idle.SetSrcStateId(jump.GetId());
        jump_to_idle.SetDstStateId(idle.GetId());
        klass.AddTransition(jump_to_idle);

        klass.SetInitialStateId(idle.GetId());

        entity_class.SetStateController(std::move(klass));
    }

    auto entity = game::CreateEntityInstance(entity_class);

    std::vector<game::Entity::EntityStateUpdate> actions;

    TEST_REQUIRE(entity->HasStateController());
    entity->UpdateStateController(1.0/60.0f, &actions);
    TEST_REQUIRE(actions.size() == 4);
    TEST_REQUIRE(std::get_if<game::EntityStateController::EnterState>(&actions[0]));
    TEST_REQUIRE(std::get_if<game::EntityStateController::UpdateState>(&actions[1]));
    TEST_REQUIRE(std::get_if<game::EntityStateController::EvalTransition>(&actions[2])->from->GetName() == "idle");
    TEST_REQUIRE(std::get_if<game::EntityStateController::EvalTransition>(&actions[2])->to->GetName() == "run");
    TEST_REQUIRE(std::get_if<game::EntityStateController::EvalTransition>(&actions[3])->from->GetName() == "idle");
    TEST_REQUIRE(std::get_if<game::EntityStateController::EvalTransition>(&actions[3])->to->GetName() == "jump");
}

void unit_test_entity_args()
{
    TEST_CASE(test::Type::Feature)

    game::ScriptVar some_int("int", 0, game::ScriptVar::ReadWrite);
    game::ScriptVar some_float("float", 1.0f, game::ScriptVar::ReadWrite);

    auto node = std::make_unique<game::EntityNodeClass>();
    node->SetName("body");

    auto entity = std::make_shared<game::EntityClass>();
    entity->SetName("bullet");
    entity->AddScriptVar(some_int);
    entity->AddScriptVar(some_float);
    entity->AddNode(std::move(node));
    entity->LinkChild(nullptr, entity->FindNodeByName("body"));

    game::EntityArgs args;
    args.klass         = entity;
    args.position      = glm::vec2 { 100.0f, -50.0f};
    args.scale         = glm::vec2 { -2.0f, -1.0f};
    args.name          = "instance-name";
    args.id            = "instance-id";
    args.rotation      = 2.0f;
    args.render_layer  = 100;
    args.vars["int"]   = 123;
    args.vars["float"] = 50.0f;
    auto instance = game::CreateEntityInstance(args);

    TEST_REQUIRE(instance->GetName()  == "instance-name");
    TEST_REQUIRE(instance->GetId()    == "instance-id");
    TEST_REQUIRE(instance->GetRenderLayer() == 100);
    TEST_REQUIRE(instance->GetNumNodes() == 1);
    TEST_REQUIRE(instance->FindScriptVarByName("int")->GetValue<int>() == 123);
    TEST_REQUIRE(instance->FindScriptVarByName("float")->GetValue<float>() == 50.0f);
    TEST_REQUIRE(instance->GetNode(0).GetTranslation() == glm::vec2(100.0f, -50.0f));
    TEST_REQUIRE(instance->GetNode(0).GetScale()       == glm::vec2(-2.0f, -1.0f));
    TEST_REQUIRE(instance->GetNode(0).GetRotation()    == 2.0f);

}

void unit_test_entity_node_spline_mover()
{
    TEST_CASE(test::Type::Feature)

    // initialize some spline points.
    game::CurveData points;
    glm::vec2 point = {0.0f, 0.0f};
    for(unsigned i=0; i<=4; ++i)
    {
        game::SplinePoint p;
        p.SetPosition(point);

        points.AppendPoint(p.ToCurvePoint());
        point += glm::vec2{100.0f, 0.0f};
    }

    // test that the velocity is approx constant.
    {
        game::CurveClass curve_class;
        curve_class.SetCurve(game::CurveData(std::move(points)));
        curve_class.SetCurveType(game::CurveClass::Type::Polyline);

        game::Curve curve(curve_class);
        TEST_REQUIRE(curve.PrepareCurve());

        game::SplineMoverClass spline;
        spline.SetSpeed(100.0f); // 100 u/s
        spline.SetIterationMode(game::SplineMoverClass::IterationMode::Once);

        game::EntityNodeClass node_class;
        node_class.SetSplineMover(spline);

        game::EntityNode node(node_class);
        TEST_REQUIRE(node.HasSplineMover());

        auto* mover = node.GetSplineMover();
        mover->Initialize(&curve);

        mover->TransformObject(0.0f, node);
        TEST_REQUIRE(node.GetTranslation().x == 0.0f);
        TEST_REQUIRE(node.GetTranslation().y == 0.0f);

        mover->TransformObject(0.5f, node);
        TEST_REQUIRE(math::equals(node.GetTranslation().x, 50.0f, 1.0f));
        TEST_REQUIRE(node.GetTranslation().y == 0.0f);

        mover->TransformObject(0.5f, node);
        TEST_REQUIRE(math::equals(node.GetTranslation().x, 100.0f, 1.0f));
        TEST_REQUIRE(node.GetTranslation().y == 0.0f);

        mover->TransformObject(1.0f, node);
        TEST_REQUIRE(math::equals(node.GetTranslation().x, 200.0f, 1.0f));
        TEST_REQUIRE(node.GetTranslation().y == 0.0f);

        const auto ret = mover->TransformObject(2.0f, node);
        TEST_REQUIRE(math::equals(node.GetTranslation().x, 400.0f, 1.0f));
        TEST_REQUIRE(ret.state == game::SplineMover::TransformResult::State::Complete);
    }
}

void unit_test_entity_curve_mapping()
{
    TEST_CASE(test::Type::Feature)

    // curves that are created for a spline mover can be shared
    // across multiple drawables.
    // f the node that owns the spline mover is deleted the
    // drawables that refer to it are reset to nothing (no curve set)
    {
        auto entity = std::make_shared<game::EntityClass>();
        game::CurveClass curve;
        curve.SetCurveSource(game::CurveClass::CurveSource::SplineMover);
        curve.SetName("mover curve");

        game::EntityNodeClass mover_node;
        mover_node.SetName("mover node");
        mover_node.CreateSplineMover();
        mover_node.GetSplineMover()->SetCurveId(curve.GetClassId());

        game::EntityNodeClass draw_node;
        draw_node.SetName("draw node");
        draw_node.CreateDrawable();
        draw_node.GetDrawable()->SetCurveId(curve.GetClassId());

        const auto* c = entity->AddCurve(std::move(curve));
        auto* n0 = entity->AddNode(std::move(mover_node));
        auto* n1 = entity->AddNode(std::move(draw_node));
        TEST_REQUIRE(entity->FindCurveOwner(c) == n0);

        entity->DeleteNode(n0);
        TEST_REQUIRE(entity->GetNumCurves() == 0);
        TEST_REQUIRE(entity->FindCurveByName("mover curve") == nullptr);
        TEST_REQUIRE(n1->GetDrawable()->HasCurve() == false);
    }

    // any curve that is created for a drawable cannot be shared
    // and when the drawable for which the curve was created is
    // deleted also the curve is deleted.
    {
        auto entity = std::make_shared<game::EntityClass>();
        game::CurveClass mover_curve;
        mover_curve.SetCurveSource(game::CurveClass::CurveSource::SplineMover);
        mover_curve.SetName("mover curve");

        game::CurveClass drawable_curve;
        drawable_curve.SetCurveSource(game::CurveClass::CurveSource::Drawable);
        drawable_curve.SetName("draw curve");

        game::EntityNodeClass mover_node;
        mover_node.SetName("mover node");
        mover_node.CreateSplineMover();
        mover_node.GetSplineMover()->SetCurveId(mover_curve.GetClassId());

        game::EntityNodeClass draw_node;
        draw_node.SetName("draw node");
        draw_node.CreateDrawable();
        draw_node.GetDrawable()->SetCurveId(drawable_curve.GetClassId());

        const auto* c0 = entity->AddCurve(std::move(mover_curve));
        const auto* c1 = entity->AddCurve(std::move(drawable_curve));
        auto* n0 = entity->AddNode(std::move(mover_node));
        auto* n1 = entity->AddNode(std::move(draw_node));
        TEST_REQUIRE(entity->FindCurveOwner(c0) == n0);
        TEST_REQUIRE(entity->FindCurveOwner(c1) == n1);

        entity->DeleteNode(n0);
        TEST_REQUIRE(entity->GetNumCurves() == 1);
        TEST_REQUIRE(entity->FindCurveByName("mover curve") == nullptr);
        TEST_REQUIRE(entity->FindCurveByName("draw curve") != nullptr);
        TEST_REQUIRE(n1->GetDrawable()->HasCurve() == true);
        TEST_REQUIRE(n1->GetDrawable()->GetCurveId() == c1->GetClassId());
    }

    {
        auto entity = std::make_shared<game::EntityClass>();
        game::CurveClass mover_curve;
        mover_curve.SetCurveSource(game::CurveClass::CurveSource::SplineMover);
        mover_curve.SetName("mover curve");

        game::EntityNodeClass mover_node;
        mover_node.SetName("mover node");
        mover_node.CreateSplineMover();
        mover_node.GetSplineMover()->SetCurveId(mover_curve.GetClassId());

        entity->AddCurve(std::move(mover_curve));

        auto* n0 = entity->AddNode(std::move(mover_node));
        auto* n1 = entity->DuplicateNode(n0);

        TEST_REQUIRE(entity->GetNumCurves() == 2);
        TEST_REQUIRE(n0->GetSplineMover()->GetCurveId() == entity->GetCurve(0).GetClassId());
        TEST_REQUIRE(n1->GetSplineMover()->GetCurveId() == entity->GetCurve(1).GetClassId());
    }

    // dupe node
    {
        auto entity = std::make_shared<game::EntityClass>();
        game::CurveClass mover_curve;
        mover_curve.SetCurveSource(game::CurveClass::CurveSource::SplineMover);
        mover_curve.SetName("mover curve");

        game::EntityNodeClass mover_node;
        mover_node.SetName("mover node");
        mover_node.CreateSplineMover();
        mover_node.GetSplineMover()->SetCurveId(mover_curve.GetClassId());

        game::EntityNodeClass draw_node;
        draw_node.SetName("draw node");
        draw_node.CreateDrawable();
        draw_node.GetDrawable()->SetCurveId(mover_curve.GetClassId());

        const auto* c0 = entity->AddCurve(std::move(mover_curve));
        auto* n0 = entity->AddNode(std::move(mover_node));
        auto* n1 = entity->AddNode(std::move(draw_node));
        auto* n2 = entity->DuplicateNode(n0);

        TEST_REQUIRE(entity->FindCurveOwner(c0) == n0);

        TEST_REQUIRE(entity->GetNumCurves() == 2);
        TEST_REQUIRE(n0->GetSplineMover()->GetCurveId() == entity->GetCurve(0).GetClassId());
        TEST_REQUIRE(n1->GetDrawable()->GetCurveId() == entity->GetCurve(0).GetClassId());
        TEST_REQUIRE(n2->GetSplineMover()->GetCurveId() == entity->GetCurve(1).GetClassId());
    }

    {
        auto entity = std::make_shared<game::EntityClass>();
        game::CurveClass mover_curve;
        mover_curve.SetCurveSource(game::CurveClass::CurveSource::SplineMover);
        mover_curve.SetName("mover curve");

        game::EntityNodeClass mover_node;
        mover_node.SetName("mover node");
        mover_node.CreateSplineMover();
        mover_node.CreateDrawable();
        mover_node.GetSplineMover()->SetCurveId(mover_curve.GetClassId());
        mover_node.GetDrawable()->SetCurveId(mover_curve.GetClassId());

        entity->AddCurve(std::move(mover_curve));
        auto* n0 = entity->AddNode(std::move(mover_node));
        auto* n1 = entity->DuplicateNode(n0);

        TEST_REQUIRE(entity->GetNumCurves() == 2);
        TEST_REQUIRE(entity->FindCurveOwner(&entity->GetCurve(0)) == n0);
        TEST_REQUIRE(entity->FindCurveOwner(&entity->GetCurve(1)) == n1);

        TEST_REQUIRE(n0->GetSplineMover()->GetCurveId() == entity->GetCurve(0).GetClassId());
        TEST_REQUIRE(n0->GetDrawable()->GetCurveId() == entity->GetCurve(0).GetClassId());
        TEST_REQUIRE(n1->GetSplineMover()->GetCurveId() == entity->GetCurve(1).GetClassId());
    }

}

struct PerfTestDrawableTag{};

namespace mem {
    template<>
    struct AllocatorInstance<PerfTestDrawableTag> {
        static mem::Allocator& Get() noexcept {
            using Allocator = mem::MemoryPool<game::DrawableItem>;
            static Allocator allocator(512);
            return allocator;
        }
    };

    template<>
    struct AllocatorInstance<mem::DefaultAllocatorTag<game::RigidBody>> {
        static mem::Allocator& Get() noexcept {
            using AllocatorType = mem::MemoryPool<game::RigidBody>;
            static AllocatorType allocator(512);
            return allocator;
        }
    };
    template<>
    struct AllocatorInstance<mem::DefaultAllocatorTag<game::EntityNode>> {
        static mem::Allocator& Get() noexcept {
            using AllocatorType = mem::MemoryPool<game::EntityNode>;
            static AllocatorType allocator(512);
            return allocator;
        }
    };

} // mem

void measure_item_allocation_time()
{
    TEST_CASE(test::Type::Other)

    auto item = std::make_shared<game::DrawableItemClass>();
    item->SetDrawableId("rectangle");
    item->SetMaterialId("test");
    item->SetRenderPass(game::DrawableItemClass::RenderPass::MaskCover);

    auto std_ret = test::TimedTest(1000, [&item]() {
        for (size_t i=0; i<1000; ++i) {
            auto instance = std::make_unique<game::DrawableItem>(item);
        }
    });
    test::PrintTestTimes("standard alloc", std_ret);

    auto mem_ret = test::TimedTest(1000, [&item]() {
        for (size_t i=0; i<1000; ++i) {
            auto instance = mem::make_unique<game::DrawableItem, PerfTestDrawableTag>(item);
        }
    });
    test::PrintTestTimes("pooled alloc", mem_ret);
}

void measure_entity_allocation_time()
{
    TEST_CASE(test::Type::Other)

    auto entity = std::make_shared<game::EntityClass>();
    entity->SetName("TestEntityClass");
    entity->SetLifetime(5.0f);
    entity->SetFlag(game::EntityClass::Flags::UpdateEntity, false);
    entity->SetFlag(game::EntityClass::Flags::WantsMouseEvents, true);
    entity->SetScriptFileId("script_123.lua");
    entity->SetTag("foo bar");
    {
        game::EntityNodeClass node;
        node.SetName("body");
        node.SetTranslation(glm::vec2(10.0f, 10.0f));
        node.SetSize(glm::vec2(10.0f, 10.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);

        game::DrawableItemClass draw;
        draw.SetDrawableId("rectangle");
        draw.SetMaterialId("test");
        draw.SetRenderPass(game::DrawableItemClass::RenderPass::MaskCover);
        node.SetDrawable(draw);

        game::RigidBodyClass body;
        body.SetCollisionShape(game::RigidBodyClass::CollisionShape::Circle);
        body.SetSimulation(game::RigidBodyClass::Simulation::Dynamic);
        body.SetFlag(game::RigidBodyClass::Flags::Bullet, true);
        body.SetFriction(2.0f);
        node.SetRigidBody(body);

        entity->LinkChild(nullptr, entity->AddNode(std::move(node)));
    }

    auto std_ret = test::TimedTest(1000, [&entity]() {
        for (size_t i = 0; i < 1000; ++i)
        {
            auto instance = std::make_unique<game::Entity>(entity);
        }
    });
    test::PrintTestTimes("standard alloc", std_ret);
}

// simulate entity update in a tight loop
void measure_entity_update_time()
{
    TEST_CASE(test::Type::Other)

    auto entity = std::make_shared<game::EntityClass>();
    entity->SetName("TestEntityClass");
    entity->SetLifetime(5.0f);
    entity->SetFlag(game::EntityClass::Flags::UpdateEntity, false);
    entity->SetFlag(game::EntityClass::Flags::WantsMouseEvents, true);
    entity->SetScriptFileId("script_123.lua");
    entity->SetTag("foo bar");
    {
        game::EntityNodeClass node;
        node.SetName("body");
        node.SetTranslation(glm::vec2(10.0f, 10.0f));
        node.SetSize(glm::vec2(10.0f, 10.0f));
        node.SetScale(glm::vec2(1.0f, 1.0f));
        node.SetRotation(0.0f);

        game::DrawableItemClass draw;
        draw.SetDrawableId("rectangle");
        draw.SetMaterialId("test");
        draw.SetRenderPass(game::DrawableItemClass::RenderPass::MaskCover);
        node.SetDrawable(draw);

        entity->LinkChild(nullptr, entity->AddNode(std::move(node)));
    }

    // create the entities
    std::vector<std::unique_ptr<game::Entity>> entities;
    for (size_t i=0; i<10000; ++i)
    {
        entities.emplace_back(new game::Entity(entity));
    }

    auto ret = test::TimedTest(1000, [&entities]() {
        for (auto& entity : entities) {
            auto* body = entity->FindNodeByClassName("body");
            body->Translate(0.01f, 0.01f);
        }
    });
    test::PrintTestTimes("node update", ret);
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_entity_node();
    unit_test_entity_class();
    unit_test_entity_instance();
    unit_test_entity_clone_track_bug();
    unit_test_entity_class_coords();
    unit_test_entity_transformation_precision();
    unit_test_entity_animation_state();
    unit_test_entity_args();
    unit_test_entity_node_spline_mover();
    unit_test_entity_curve_mapping();

    measure_item_allocation_time();
    measure_entity_allocation_time();
    measure_entity_update_time();
    return 0;
}
) // TEST_MAIN
