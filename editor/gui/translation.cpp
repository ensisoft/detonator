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

#include "config.h"

#include "base/assert.h"
#include "graphics/texture_source.h"
#include "editor/gui/translation.h"

namespace app
{
std::string TranslateEnum(Workspace::ProjectSettings::CanvasPresentationMode mode)
{
    using M = Workspace::ProjectSettings::CanvasPresentationMode;
    if (mode == M::Normal)
        return "Present as HTML element";
    else if (mode == M::FullScreen)
        return "Present in Fullscreen";
    else BUG("Missing translation");
    return "???";
}
std::string TranslateEnum(Workspace::ProjectSettings::CanvasFullScreenStrategy strategy)
{
    using S = Workspace::ProjectSettings::CanvasFullScreenStrategy;
    if (strategy == S::SoftFullScreen)
        return "Maximize Element on Page";
    else if (strategy == S::RealFullScreen)
        return "Use The Entire Screen";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(Workspace::ProjectSettings::PowerPreference power)
{
    using P = Workspace::ProjectSettings::PowerPreference;
    if (power == P::Default)
        return "Browser Default";
    else if (power == P::HighPerf)
        return "High Performance";
    else if (power == P::LowPower)
        return "Battery Saving";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(Workspace::ProjectSettings::WindowMode wm)
{
    using M = Workspace::ProjectSettings::WindowMode;
    if (wm == M::Windowed)
        return "Present in Window";
    else if (wm == M::Fullscreen)
        return "Present in Fullscreen";
    else BUG("Missing translation");
    return "???";
}

} // namespace

namespace engine
{

std::string TranslateEnum(FileResourceLoader::DefaultAudioIOStrategy strategy)
{
    using S = FileResourceLoader::DefaultAudioIOStrategy;
    if (strategy == S::Automatic)
        return "Automatic";
    else if (strategy == S::Memmap)
        return "Memory Mapping";
    else if (strategy == S::Stream)
        return "File Streaming";
    else if (strategy == S::Buffer)
        return "Memory Buffering";
    else BUG("Missing translation");
    return "???";
}

} // namespace

namespace game {

std::string TranslateEnum(SceneClass::BasicFogMode mode)
{
    using M = SceneClass::BasicFogMode;
    if (mode == M::Linear)
        return "Strong Fog";
    else if (mode == M::None)
        return "No Fog";
    else if (mode == M::Exp1)
        return "Medium Fog";
    else if (mode == M::Exp2)
        return "Soft Fog";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(SceneProjection projection)
{
    using P = SceneClass::SceneProjection;
    if (projection == P::AxisAlignedOrthographic)
        return "2D Axis Aligned (Orthographic)";
    else if (projection == P::AxisAlignedPerspective)
        return "2D Axis Aligned (Perspective)";
    else if (projection == P::Dimetric)
        return "2.5D Dimetric";
    else if (projection == P::Isometric)
        return "2.5D Isometric";
    else if (projection == P::Oblique60)
        return "2.5D Oblique 60° (3/4 Top Down)";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(SceneClass::SceneShadingMode mode)
{
    using M = SceneClass::SceneShadingMode;
    if (mode == M::Flat)
        return "Flat Color";
    else if (mode == M::BasicLight)
        return "Basic Light";
    else BUG("Bug on translation");
    return "???";
}
std::string TranslateEnum(AnimatorClass::Type type)
{
    using T = AnimatorClass::Type;
    if (type == T::TransformAnimator)
        return "Transform Animator";
    else if (type == T::KinematicAnimator)
        return "Kinematic Animator";
    else if (type == T::PropertyAnimator)
        return "Property Animator";
    else if (type == T::BooleanPropertyAnimator)
        return "Property Animator (Boolean)";
    else if (type == T::MaterialAnimator)
        return "Material Animator";
    else BUG("Missing translation");
    return "???";
}
std::string TranslateEnum(PropertyAnimatorClass::PropertyName name)
{
    using P = PropertyAnimatorClass::PropertyName;
    if (name == P::Drawable_TimeScale)
        return "Drawable Time Scale";
    else if (name == P::Drawable_RotationX)
        return "Drawable Rotation Around X Axis";
    else if (name == P::Drawable_RotationY)
        return "Drawable Rotation Around Y Axis";
    else if (name == P::Drawable_RotationZ)
        return "Drawable Rotation Around Z Axis";
    else if (name == P::Drawable_TranslationX)
        return "Drawable Translation Along X Axis";
    else if (name == P::Drawable_TranslationY)
        return "Drawable Translation Along Y Axis";
    else if (name == P::Drawable_TranslationZ)
        return "Drawable Translation Along Z Axis";
    else if (name == P::Drawable_SizeZ)
        return "Drawable Size in Z Dimension";
    else if (name == P::RigidBody_LinearVelocityX)
        return "Rigid Body Linear Velocity on X Axis";
    else if (name == P::RigidBody_LinearVelocityY)
        return "Rigid Body Linear Velocity on Y Axis";
    else if (name == P::RigidBody_LinearVelocity)
        return "Rigid Body Linear Velocity";
    else if (name == P::RigidBody_AngularVelocity)
        return "Rigid Body Angular Velocity";
    else if (name == P::TextItem_Text)
        return "Text String";
    else if (name == P::TextItem_Color)
        return "Text Color";
    else if (name == P::LinearMover_LinearVelocity)
        return "Linear Mover Linear Velocity";
    else if (name == P::LinearMover_LinearVelocityX)
        return "Linear Mover Linear Velocity on X Axis";
    else if (name == P::LinearMover_LinearVelocityY)
        return "Linear Mover Linear Velocity on Y Axis";
    else if (name == P::LinearMover_LinearAcceleration)
        return "Linear Mover Linear Acceleration";
    else if (name == P::LinearMover_LinearAccelerationX)
        return "Linear Mover Linear Acceleration on X Axis";
    else if (name == P::LinearMover_LinearAccelerationY)
        return "Linear Mover Linear Acceleration on Y Axis";
    else if (name == P::LinearMover_AngularVelocity)
        return "Linear Mover Angular Velocity";
    else if (name == P::LinearMover_AngularAcceleration)
        return "Linear Mover Angular Acceleration";
    else if (name == P::RigidBodyJoint_MotorTorque)
        return "Rigid Body Joint Motor Torque";
    else if (name == P::RigidBodyJoint_MotorSpeed)
        return "Rigid Body Joint Motor Speed";
    else if (name == P::RigidBodyJoint_MotorForce)
        return "Rigid Body Joint Motor Force";
    else if (name == P::RigidBodyJoint_Damping)
        return "Rigid Body Joint Damping";
    else if (name == P::RigidBodyJoint_Stiffness)
        return "Rigid Body Joint Stiffness";
    else if (name == P::BasicLight_Direction)
        return "Basic Light Direction";
    else if (name == P::BasicLight_Translation)
        return "Basic Light Translation";
    else if (name == P::BasicLight_AmbientColor)
        return "Basic Light Ambient Color";
    else if (name == P::BasicLight_DiffuseColor)
        return "Basic Light Diffuse Color";
    else if (name == P::BasicLight_SpecularColor)
        return "Basic Light Specular Color";
    else if (name == P::BasicLight_SpotHalfAngle)
        return "Basic Light Spot Half-Angle";
    else if (name == P::BasicLight_LinearAttenuation)
        return "Basic Light Linear Attenuation";
    else if (name == P::BasicLight_ConstantAttenuation)
        return "Basic Light Constant Attenuation";
    else if (name == P::BasicLight_QuadraticAttenuation)
        return "Basic Light Quadratic Attenuation";
    else if (name == P::SplineMover_LinearAcceleration)
        return "Spline Mover Linear Acceleration";
    else if (name == P::SplineMover_LinearSpeed)
        return "Spline Mover Linear Speed";
    else BUG("Missing translation");
    return "???";
}
std::string TranslateEnum(BooleanPropertyAnimatorClass::PropertyName name)
{
    using P = BooleanPropertyAnimatorClass::PropertyName;
    if (name == P::Drawable_VisibleInGame)
        return "Set Drawable Visible in Game";
    else if (name == P::Drawable_UpdateMaterial)
        return "Enable Drawable Material Update";
    else if (name == P::Drawable_UpdateDrawable)
        return "Enable Drawable Shape Update";
    else if (name == P::Drawable_Restart)
        return "Enable Drawable Auto-Restart";
    else if (name == P::Drawable_FlipHorizontally)
        return "Set Drawable Horizontal Flip";
    else if (name == P::Drawable_FlipVertically)
        return "Set Drawable Vertical Flip";
    else if (name == P::Drawable_DoubleSided)
        return "Set Drawable Double-Sided";
    else if (name == P::Drawable_DepthTest)
        return "Enable Depth Test for Drawable";
    else if (name == P::Drawable_PPEnableBloom)
        return "Enable Drawable Bloom";
    else if (name == P::RigidBody_Bullet)
        return "Enable Rigid Body as Bullet";
    else if (name == P::RigidBody_Sensor)
        return "Enable Rigid Body as Sensor";
    else if (name == P::RigidBody_Enabled)
        return "Enable Rigid Body Simulation";
    else if (name == P::RigidBody_CanSleep)
        return "Enable Rigid Body Sleeping";
    else if (name == P::RigidBody_DiscardRotation)
        return "Discard Rigid Body Rotation";
    else if (name == P::TextItem_VisibleInGame)
        return "Set Text Visible in Game";
    else if (name == P::TextItem_Blink)
        return "Enable Text Blinking";
    else if (name == P::TextItem_Underline)
        return "Enable Text Underlining";
    else if (name == P::TextItem_PPEnableBloom)
        return "Enable Text Bloom";
    else if (name == P::SpatialNode_Enabled)
        return "Enable Spatial Node";
    else if (name == P::LinearMover_Enabled)
        return "Enable Linear Mover";
    else if (name == P::LinearMover_RotateToDirection)
        return "Set Linear Mover Rotate to Direction";
    else if (name == P::RigidBodyJoint_EnableLimits)
        return "Enable Joint Limits";
    else if (name == P::RigidBodyJoint_EnableMotor)
        return "Enable Joint Motor";
    else if (name == P::BasicLight_Enabled)
        return "Enable Basic Light";
    else if (name == P::SplineMover_Enabled)
        return "Enable Spline Mover";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(KinematicAnimatorClass::Target target)
{
    if (target == KinematicAnimatorClass::Target::RigidBody)
        return "Rigid Body";
    else if (target == KinematicAnimatorClass::Target::LinearMover)
        return "Linear Mover";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(EntityStateControllerClass::StateTransitionMode mode)
{
    using M = EntityStateControllerClass::StateTransitionMode;
    if (mode == M::Continuous)
        return "Evaluate Continuously";
    else if (mode == M::OnTrigger)
        return "Evaluate on Request Only";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(BasicLightClass::LightType light)
{
    using L = BasicLightClass::LightType;
    if (light == L::Ambient)
        return "Ambient";
    else if (light == L::Directional)
        return "Directional";
    else if (light == L::Spot)
        return "Spot";
    else if (light == L::Point)
        return "Point";
    else BUG("Missing translation.");
    return "???";
}

std::string TranslateEnum(RenderPass pass)
{
    using P = RenderPass;
    if (pass == P::MaskExpose)
        return "Stencil Mask Expose";
    else if (pass == P::MaskCover)
        return "Stencil Mask Cover";
    else if (pass == P::DrawColor)
        return "Color Buffer Write";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(RenderView view)
{
    if (view == RenderView::AxisAligned)
        return "2D Axis Aligned";
    else if (view == RenderView::Dimetric)
        return "2.5D Dimetric";
    else if (view == RenderView::Isometric)
        return "2.5D Isometric";
    else if (view == RenderView::Oblique60)
        return "2.5D Oblique 60° (3/4 Top Down)";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(CoordinateSpace space)
{
    using S = CoordinateSpace;
    if (space == S::Scene)
        return "Scene Coordinate Space";
    else if (space == S::Camera)
        return "Camera Coordinate Space";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TileOcclusion occlusion)
{
    using O = TileOcclusion;
    if (occlusion == O::Top)
        return "Occlude Top";
    else if (occlusion == O::Left)
        return "Occlude Left";
    else if (occlusion == O::None)
        return "Occlude Nothing";
    else if (occlusion == O::Bottom)
        return "Occlude Bottom";
    else if (occlusion == O::Right)
        return "Occlude Right";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TilemapPaletteType palette)
{
    using P = game::TilemapLayerClass::PaletteType;
    if (palette == P::Tilemap)
        return "Tilemap Material with Tile Occlusion and Shape";
    else if (palette == P::PackedTilemap)
        return "Tilemap Material without Tile Occlusion or Shape";
    else if (palette == P::MultiMaterial)
        return "Independent Materials with Tile Occlusion and Shape";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TilemapLayerStorage storage)
{
    using S = game::TilemapLayerClass::Storage;
    if (storage == S::Dense)
        return "Dense Storage";
    else if (storage == S::Sparse)
        return "Sparse Storage";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TilemapLayerResolution res)
{
    using R = game::TilemapLayerClass::Resolution;
    if (res == R::Original)
        return "Original Map Resolution (1:1)";
    else if (res == R::DownScale2)
        return "Downscale by 2 (1:2)";
    else if (res == R::DownScale4)
        return "Downscale by 4 (1:4)";
    else if (res == R::DownScale8)
        return "Downscale by 8 (1:8)";
    else if (res == R::UpScale2)
        return "Upscale by 2 (2:1)";
    else if (res == R::UpScale4)
        return "Upscale by 4 (4:1)";
    else if (res == R::UpScale8)
        return "Upscale by 8 (8:1)";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TilemapLayerCache cache)
{
    using C = game::TilemapLayerClass::Cache;
    if (cache == C::Automatic)
        return "Automatic Cache Size";
    else if (cache == C::Cache8)
        return "Cache 8 Tiles";
    else if (cache == C::Cache16)
        return "Cache 16 Tiles";
    else if (cache == C::Cache32)
        return "Cache 32 Tiles";
    else if (cache == C::Cache64)
        return "Cache 64 Tiles";
    else if (cache == C::Cache128)
        return "Cache 128 Tiles";
    else if (cache == C::Cache256)
        return "Cache 256 Tiles";
    else if (cache == C::Cache512)
        return "Cache 512 Tiles";
    else if (cache == C::Cache1024)
        return "Cache 1024 Tiles";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TilemapLayerType type)
{
    using T = TilemapLayerType;
    if (type == T::Render)
        return "256 Material Render Layer";
    else if (type == T::Render_DataSInt4)
        return "16 Material Render Layer with 4bit Signed Integer Data";
    else if (type == T::Render_DataUInt4)
        return "16 Material Render Layer with 4bit Signed Integer Data";
    else if (type == T::Render_DataSInt8)
        return "256 Material Render Layer with 8bit Signed Integer Data";
    else if (type == T::Render_DataUInt8)
        return "256 Material Render Layer with 8bit Unsigned Integer Data";
    else if (type == T::Render_DataSInt24)
        return "256 Material Render Layer with 24bit Signed Integer Data";
    else if (type == T::Render_DataUInt24)
        return "256 Material Render Layer with 24bit Unsigned Integer Data";
    else if (type == T::DataSInt8)
        return "8bit Signed Integer Data Layer";
    else if (type == T::DataUInt8)
        return "8bit Unsigned Integer Data Layer";
    else if (type == T::DataSInt16)
        return "16bit Signed Integer Data Layer";
    else if (type == T::DataUInt16)
        return "16bit Unsigned Integer Data Layer";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(SplineMoverClass::PathCoordinateSpace mode)
{
    using P = SplineMoverClass::PathCoordinateSpace;
    if (mode == P::Parent)
        return "Relative to Parent";
    else if (mode == P::Local)
        return "Relative to Self";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(CurveClass::Type type)
{
    using T = CurveClass::Type;
    if (type == T::Polyline)
        return "Polyline";
    else if (type == T::CatmullRom)
        return "Catmull-Rom";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(CurveJointStyle style)
{
    using S = CurveJointStyle;
    if (style == S::Miter)
        return "Miter";
    else if (style == S::Bevel)
        return "Bevel";
    else if (style == S::Round)
        return "Round";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(CurveEndCapStyle style)
{
    using S = CurveEndCapStyle;
    if (style == S::Square)
        return "Square";
    else if (style == S::Round)
        return "Round";
    else if (style == S::Butt)
        return "Butt";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(SplineMoverClass::RotationMode mode)
{
    using M = SplineMoverClass::RotationMode;
    if (mode == M::ApplySplineRotation)
        return "Rotate Along Spline";
    else if (mode == M::IgnoreSplineRotation)
        return "Ignore Rotation from Spline";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(SplineMoverClass::IterationMode mode)
{
    using I = SplineMoverClass::IterationMode;
    if (mode == I::Once)
        return "Once";
    else if (mode == I::PingPong)
        return "Ping Pong";
    else if (mode == I::Loop)
        return "Loop";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TextItemClass::VerticalTextAlign align)
{
    using A = TextItemClass::VerticalTextAlign;
    if (align == A::Center)
        return "Align Vertical Center";
    else if (align == A::Top)
        return "Align Top";
    else if (align == A::Bottom)
        return "Align Bottom";
    else BUG("Missing translation");
    return "???";
}
std::string TranslateEnum(TextItemClass::HorizontalTextAlign align)
{
    using A = TextItemClass::HorizontalTextAlign;
    if (align == A::Center)
        return "Align Horizontal Center";
    if (align == A::Left)
        return "Align Left";
    else if (align == A::Right)
        return "Align Right";
    else BUG("Missing translation");
    return "???";
}

} // namespace

namespace easing
{
std::string TranslateEnum(Curve i)
{
    using I = Curve;

    if (i == I::StepStart)
        return "Step at Start";
    else if (i == I::Step)
        return "Step at Middle";
    else if (i == I::StepEnd)
        return "Step at End";
    else if (i == I::Linear)
        return "Linear";
    else if (i == I::Cosine)
        return "Cosine";
    else if (i == I::SmoothStep)
        return "Smooth Step";
    else if (i == I::Acceleration)
        return "Acceleration";
    else if (i == I::Deceleration)
        return "Deceleration";
    else if (i == I::EaseInSine)
        return "Ease in Sine";
    else if (i == I::EaseOutSine)
        return "Ease out Sine";
    else if (i == I::EaseInOutSine)
        return "Ease in out Sine";
    else if (i == I::EaseInQuadratic)
        return "Ease in Quadratic";
    else if (i == I::EaseOutQuadratic)
        return "Ease out Quadratic";
    else if (i == I::EaseInOutQuadratic)
        return "Ease in out Quadratic";
    else if (i == I::EaseInCubic)
        return "Ease in Cubic";
    else if (i == I::EaseOutCubic)
        return "Ease out Cubic";
    else if (i == I::EaseInOutCubic)
        return "Ease in out Cubic";
    else if (i == I::EaseInBack)
        return "Ease in Back";
    else if (i == I::EaseOutBack)
        return "Ease out Back";
    else if (i == I::EaseInOutBack)
        return "Ease in out Back";
    else if (i == I::EaseInElastic)
        return "Ease in Elastic";
    else if (i == I::EaseOutElastic)
        return "Ease out Elastic";
    else if (i == I::EaseInOutElastic)
        return "Ease in out Elastic";
    else if (i == I::EaseInBounce)
        return "Ease in Bounce";
    else if (i == I::EaseOutBounce)
        return "Ease out Bounce";
    else if (i == I::EaseInOutBounce)
        return "Ease in out Bounce";
    else BUG("Missing translation");
    return "???";
}
} // namespace

namespace gfx
{
std::string TranslateEnum(ParticleEngineClass::CoordinateSpace space)
{
    using S = ParticleEngineClass::CoordinateSpace;
    if (space == S::Global)
        return "Global Coordinate Space";
    else if (space == S::Local)
        return "Local Coordinate Space";
    else BUG("Missing translation");
    return "???";
}
std::string TranslateEnum(ParticleEngineClass::Motion motion)
{
    using M = ParticleEngineClass::Motion;
    if (motion == M::Linear)
        return "Kinematic Motion";
    else if (motion == M::Projectile)
        return "Projectile Motion";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(ParticleEngineClass::SpawnPolicy spawn)
{
    using S = ParticleEngineClass::SpawnPolicy;
    if (spawn == S::Once)
        return "Spawn Once";
    else if (spawn == S::Continuous)
        return "Spawn Continuously";
    else if (spawn == S::Maintain)
        return "Maintain Particle Count";
    else if (spawn == S::Command)
        return "Spawn On Command Only";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(MaterialClass::GradientType gradient)
{
    using T = MaterialClass::GradientType;
    if (gradient == T::Bilinear)
        return "Bilinear Gradient";
    else if (gradient == T::Radial)
        return "Radial Gradient";
    else if (gradient == T::Conical)
        return "Conical Gradient";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TextureMap::Type map)
{
    if (map == TextureMap::Type::Sprite)
        return "Sprite Cycle";
    else if (map == TextureMap::Type::Texture2D)
        return "Static Texture";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TextureSource::Source type)
{
    using T = TextureSource::Source;
    if (type == T::Filesystem)
        return "File";
    else if (type == T::TextBuffer)
        return "Text";
    else if (type == T::BitmapBuffer)
        return "Bitmap Buffer";
    else if (type == T::BitmapGenerator)
        return "Bitmap Generator";
    else if (type == T::Texture)
        return "Texture Handle";
    else BUG("Missing translation");
    return "???";
}

std::string TranslateEnum(TextBuffer::RasterFormat format)
{
    using F = TextBuffer::RasterFormat;
    if (format == F::Texture)
        return "FreeType";
    else if (format == F::Bitmap)
        return "Bitmap";
    else BUG("Missing translation");
    return "???";
}


} // namespace

namespace audio
{
std::string TranslateEnum(SampleType sampletype)
{
    if (sampletype == audio::SampleType::Float32)
        return "Float 32bits";
    else if (sampletype == audio::SampleType::Int16)
        return "Signed Int 16bit";
    else if (sampletype == audio::SampleType::Int32)
        return "Signed Int 32bit";
    else BUG("Missing translation");
    return "???";
}
std::string TranslateEnum(IOStrategy io)
{
    if (io == audio::IOStrategy::Stream)
        return "File Stream";
    else if (io == audio::IOStrategy::Automatic)
        return "Automatic";
    else if (io == audio::IOStrategy::Default)
        return "Project Default";
    else if (io == audio::IOStrategy::Buffer)
        return "Memory Buffer";
    else if (io == audio::IOStrategy::Memmap)
        return "Memory Map";
    else BUG("Missing translation");
    return "???";
}

} // audio


namespace engine
{

std::string TranslateEnum(RenderingStyle style)
{
    if (style == engine::RenderingStyle::FlatColor)
        return "Flat Color";
    else if (style == engine::RenderingStyle::BasicShading)
        return "Basic Shading";
    else if (style == engine::RenderingStyle::Wireframe)
        return "Wireframe";
    BUG("Missing translation");
    return "???";
}

} // namespace engine
