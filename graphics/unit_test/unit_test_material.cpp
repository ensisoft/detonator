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

#include <iostream>

#include "base/test_minimal.h"
#include "base/test_float.h"
#include "base/test_help.h"
#include "data/json.h"
#include "graphics/types.h"
#include "graphics/material.h"
#include "graphics/bitmap.h"
#include "graphics/material_class.h"
#include "graphics/material_class_api.h"
#include "graphics/texture_bitmap_buffer_source.h"
#include "graphics/texture_file_source.h"

namespace {
// Build a tilesheet bitmap where each tile has a unique solid color
// and everything else (offset, spacing, trailing pixels) is transparent
// black. Returns the tilemap material class that uses the sheet as texture.
gfx::TilemapMaterialClass MakeTilesheet(unsigned image_width, unsigned image_height,
                                        unsigned tile_width, unsigned tile_height,
                                        unsigned offset_x, unsigned offset_y,
                                        unsigned spacing_x, unsigned spacing_y,
                                        unsigned num_cols, unsigned num_rows)
{
    gfx::RgbaBitmap bitmap(image_width, image_height);
    bitmap.Fill(gfx::Pixel_RGBA(0, 0, 0, 0));
    for (unsigned row=0; row<num_rows; ++row)
    {
        for (unsigned col=0; col<num_cols; ++col)
        {
            const auto x = offset_x + col * (tile_width + spacing_x);
            const auto y = offset_y + row * (tile_height + spacing_y);
            bitmap.Fill(gfx::URect(x, y, tile_width, tile_height),
                        gfx::Pixel_RGBA(10 + col * 20, 10 + row * 50, 200));
        }
    }
    TEST_REQUIRE(offset_x + (num_cols-1) * (tile_width + spacing_x) + tile_width <= image_width);
    TEST_REQUIRE(offset_y + (num_rows-1) * (tile_height + spacing_y) + tile_height <= image_height);

    gfx::TextureMap2D map;
    map.SetNumTextures(1);
    map.SetTextureSource(0, std::make_unique<gfx::TextureBitmapBufferSource>(std::move(bitmap)));
    map.SetSamplerName("kTexture");
    map.SetName("Tilemap");

    gfx::TilemapMaterialClass tilemap;
    tilemap.SetNumTextureMaps(1);
    tilemap.SetTextureMap(0, map);
    tilemap.SetTileSize(glm::vec2(tile_width, tile_height));
    tilemap.SetTileOffset(glm::vec2(offset_x, offset_y));
    tilemap.SetTileSpacing(glm::vec2(spacing_x, spacing_y));
    return tilemap;
}

void CheckTilesheet(const gfx::TilemapMaterialClass& tilemap,
                    unsigned tile_width, unsigned tile_height,
                    unsigned num_cols, unsigned num_rows)
{
    // the last tile on the last row/col must be counted.
    TEST_REQUIRE(tilemap.GetTileCount() == num_cols * num_rows);

    for (unsigned row=0; row<num_rows; ++row)
    {
        for (unsigned col=0; col<num_cols; ++col)
        {
            const auto index = row * num_cols + col;
            const auto tile = tilemap.ExtractTile(index);
            TEST_REQUIRE(tile != nullptr);
            TEST_REQUIRE(tile->GetWidth() == tile_width);
            TEST_REQUIRE(tile->GetHeight() == tile_height);

            // the tile is a solid color, check every pixel to make sure
            // that no spacing/offset/neighboring tile pixels were extracted.
            const auto* pixels = static_cast<const gfx::Pixel_RGBA*>(tile->GetDataPtr());
            const gfx::Pixel_RGBA expected(10 + col * 20, 10 + row * 50, 200);
            for (unsigned i=0; i<tile_width * tile_height; ++i)
                TEST_REQUIRE(pixels[i] == expected);
        }
    }
    // one past the last tile doesn't exist.
    TEST_REQUIRE(tilemap.ExtractTile(num_cols * num_rows) == nullptr);
}

} // namespace

void unit_test_maps()
{
    TEST_CASE(test::Type::Feature)

    {
        gfx::TextureMap texture;
        texture.SetName("hehe");
        texture.SetType(gfx::TextureMap::Type::Texture2D);
        texture.SetNumTextures(1);
        texture.SetTextureSource(0, gfx::LoadTextureFromFile("file.png"));
        texture.SetTextureRect(0, gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));
        texture.SetSamplerName("kFoobar", 0);
        texture.SetRectUniformName("kFoobarRect", 0);

        data::JsonObject json;
        texture.IntoJson(json);

        gfx::TextureMap other;
        other.FromJson(json);
        TEST_REQUIRE(other.GetHash() == texture.GetHash());
        TEST_REQUIRE(other.GetName() == "hehe");
        TEST_REQUIRE(other.GetSamplerName(0) == "kFoobar");
        TEST_REQUIRE(other.GetRectUniformName(0) == "kFoobarRect");
        TEST_REQUIRE(other.GetTextureRect(0) == gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));

        gfx::TextureMap copy(other);
        TEST_REQUIRE(copy.GetHash() == texture.GetHash());
        TEST_REQUIRE(copy.GetName() == "hehe");
        TEST_REQUIRE(copy.GetSamplerName(0) == "kFoobar");
        TEST_REQUIRE(copy.GetRectUniformName(0) == "kFoobarRect");
        TEST_REQUIRE(copy.GetTextureRect(0) == gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));

        copy = texture;
        TEST_REQUIRE(copy.GetHash() == texture.GetHash());
        TEST_REQUIRE(copy.GetName() == "hehe");
        TEST_REQUIRE(copy.GetSamplerName(0) == "kFoobar");
        TEST_REQUIRE(copy.GetRectUniformName(0) == "kFoobarRect");
        TEST_REQUIRE(copy.GetTextureRect(0) == gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));

        copy = std::move(texture);
        TEST_REQUIRE(copy.GetHash() == texture.GetHash());
        TEST_REQUIRE(copy.GetName() == "hehe");
        TEST_REQUIRE(copy.GetSamplerName(0) == "kFoobar");
        TEST_REQUIRE(copy.GetRectUniformName(0) == "kFoobarRect");
        TEST_REQUIRE(copy.GetTextureRect(0) == gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));
    }

    {
        gfx::TextureMap sprite;
        sprite.SetName("sprite0");
        sprite.SetType(gfx::TextureMap::Type::Sprite);
        sprite.SetNumTextures(2);
        sprite.SetTextureSource(0, gfx::LoadTextureFromFile("frame_0.png"));
        sprite.SetTextureSource(1, gfx::LoadTextureFromFile("frame_1.png"));
        sprite.SetSamplerName("kTexture0", 0);
        sprite.SetSamplerName("kTexture1", 1);
        sprite.SetRectUniformName("kTextureRect0", 0);
        sprite.SetRectUniformName("kTextureRect1", 1);
        sprite.SetSpriteFrameRate(10.0f);

        data::JsonObject json;
        sprite.IntoJson(json);

        gfx::TextureMap other;
        TEST_REQUIRE(other.FromJson(json));
        TEST_REQUIRE(other.GetName() == "sprite0");
        TEST_REQUIRE(other.GetHash() == sprite.GetHash());
        TEST_REQUIRE(other.GetSpriteFrameRate() == real::float32(10.0f));
        TEST_REQUIRE(other.GetSamplerName(0) == "kTexture0");
        TEST_REQUIRE(other.GetSamplerName(1) == "kTexture1");
        TEST_REQUIRE(other.GetRectUniformName(0) == "kTextureRect0");
        TEST_REQUIRE(other.GetRectUniformName(1) == "kTextureRect1");
        TEST_REQUIRE(other.GetNumTextures() == 2);
        TEST_REQUIRE(other.GetTextureSource(0)->GetSourceType() == gfx::TextureSource::Source::Filesystem);
        TEST_REQUIRE(other.GetTextureSource(1)->GetSourceType() == gfx::TextureSource::Source::Filesystem);

        gfx::TextureMap copy(other);
        TEST_REQUIRE(copy.GetHash() == sprite.GetHash());
        TEST_REQUIRE(copy.GetSpriteFrameRate() == real::float32(10.0f));
        TEST_REQUIRE(copy.GetSamplerName(0) == "kTexture0");
        TEST_REQUIRE(copy.GetSamplerName(1) == "kTexture1");
        TEST_REQUIRE(copy.GetRectUniformName(0) == "kTextureRect0");
        TEST_REQUIRE(copy.GetRectUniformName(1) == "kTextureRect1");
        TEST_REQUIRE(copy.GetNumTextures() == 2);
        TEST_REQUIRE(copy.GetTextureSource(0)->GetSourceType() == gfx::TextureSource::Source::Filesystem);
        TEST_REQUIRE(copy.GetTextureSource(1)->GetSourceType() == gfx::TextureSource::Source::Filesystem);

        copy = sprite;
        TEST_REQUIRE(copy.GetHash() == sprite.GetHash());
        TEST_REQUIRE(copy.GetSpriteFrameRate() == real::float32(10.0f));
        TEST_REQUIRE(copy.GetSamplerName(0) == "kTexture0");
        TEST_REQUIRE(copy.GetSamplerName(1) == "kTexture1");
        TEST_REQUIRE(copy.GetRectUniformName(0) == "kTextureRect0");
        TEST_REQUIRE(copy.GetRectUniformName(1) == "kTextureRect1");
        TEST_REQUIRE(copy.GetNumTextures() == 2);
        TEST_REQUIRE(copy.GetTextureSource(0)->GetSourceType() == gfx::TextureSource::Source::Filesystem);
        TEST_REQUIRE(copy.GetTextureSource(1)->GetSourceType() == gfx::TextureSource::Source::Filesystem);

        auto x = sprite.Copy();
        TEST_REQUIRE(x->GetHash() == sprite.GetHash());
        x = sprite.Clone();
        TEST_REQUIRE(x->GetHash() != sprite.GetHash());
        TEST_REQUIRE(x->GetSpriteFrameRate() == real::float32(10.0f));
        TEST_REQUIRE(x->GetSamplerName(0) == "kTexture0");
        TEST_REQUIRE(x->GetSamplerName(1) == "kTexture1");
        TEST_REQUIRE(x->GetRectUniformName(0) == "kTextureRect0");
        TEST_REQUIRE(x->GetRectUniformName(1) == "kTextureRect1");
        TEST_REQUIRE(x->GetNumTextures() == 2);
        TEST_REQUIRE(x->GetTextureSource(0)->GetSourceType() == gfx::TextureSource::Source::Filesystem);
        TEST_REQUIRE(x->GetTextureSource(1)->GetSourceType() == gfx::TextureSource::Source::Filesystem);
    }
}

void unit_test_material_class()
{
    TEST_CASE(test::Type::Feature)

    gfx::MaterialClass klass(gfx::MaterialClass::Type::Color);
    klass.SetStatic(false);
    klass.SetUniform<gfx::kBaseColor>(gfx::Color::HotPink);
    klass.SetUniform<gfx::kGradientColor0>(gfx::Color::DarkBlue);
    klass.SetUniform<gfx::kGradientColor1>(gfx::Color::DarkGreen);
    klass.SetUniform<gfx::kGradientColor2>(gfx::Color::DarkMagenta);
    klass.SetUniform<gfx::kGradientColor3>(gfx::Color::DarkGray);
    klass.SetSurfaceType(gfx::MaterialClass::SurfaceType::Emissive);
    klass.SetFlag(gfx::MaterialClass::Flags::PremultipliedAlpha, true);
    klass.SetTextureMinFilter(gfx::MaterialClass::MinTextureFilter::Trilinear);
    klass.SetTextureMagFilter(gfx::MaterialClass::MagTextureFilter::Nearest);
    klass.SetTextureWrapX(gfx::MaterialClass::TextureWrapping::Repeat);
    klass.SetTextureWrapY(gfx::MaterialClass::TextureWrapping::Repeat);
    klass.SetUniform<gfx::kTextureScale>({2.0f, 3.0f});
    klass.SetUniform<gfx::kTextureVelocity>({4.0f, 5.0f, -1.0f});
    klass.SetUniform<gfx::kTextureRotation>(2.5f);
    klass.SetName("my material");
    klass.SetShaderUri("my_shader.glsl");
    klass.SetShaderSrc("some shader source");
    klass.SetUniform("float", 56.0f);
    klass.SetUniform("int", 123);
    klass.SetUniform("vec2", glm::vec2(1.0f, 2.0f));
    klass.SetUniform("vec3", glm::vec3(1.0f, 2.0f, 3.0f));
    klass.SetUniform("vec4", glm::vec4(1.0f, 2.0f, 3.0f, 4.0f));
    klass.SetUniform("color", gfx::Color::DarkCyan);
    klass.SetUniform<gfx::kAmbientColor>(gfx::Color::Red);
    klass.SetUniform<gfx::kDiffuseColor>(gfx::Color::Green);
    klass.SetUniform<gfx::kSpecularColor>(gfx::Color::Blue);
    klass.SetUniform<gfx::kSpecularExponent>(128.0f);

    klass.SetActiveTextureMap("123abc");

    auto texture_file_source = std::make_unique<gfx::TextureFileSource>();
    texture_file_source->SetFileName("file.png");
    texture_file_source->SetName("file");
    auto texture_map = std::make_unique<gfx::TextureMap>();
    texture_map->SetName("sprite");
    texture_map->SetNumTextures(1);
    texture_map->SetTextureRect(0, gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));
    texture_map->SetTextureSource(0, std::move(texture_file_source));

    klass.SetNumTextureMaps(1);
    klass.SetTextureMap(0, std::move(texture_map));

    // serialization
    {
        data::JsonObject json;
        klass.IntoJson(json);
        //std::cout << json.ToString();
        auto ret = gfx::MaterialClass::ClassFromJson(json);
        TEST_REQUIRE(ret);
        TEST_REQUIRE(ret->GetName() == klass.GetName());
        TEST_REQUIRE(ret->GetId()   == klass.GetId());
        TEST_REQUIRE(ret->GetHash() == klass.GetHash());
        TEST_REQUIRE(ret->GetUniformValue<gfx::kBaseColor>()        == gfx::Color::HotPink);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kGradientColor0>()   == gfx::Color::DarkBlue);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kGradientColor1>()   == gfx::Color::DarkGreen);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kGradientColor2>()   == gfx::Color::DarkMagenta);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kGradientColor3>()   == gfx::Color::DarkGray);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kTextureScale>()     == glm::vec2(2.0f, 3.0f));
        TEST_REQUIRE(ret->GetUniformValue<gfx::kTextureVelocity>()  == glm::vec3(4.0f, 5.0f, -1.0f));
        TEST_REQUIRE(ret->GetUniformValue<gfx::kTextureRotation>()  == real::float32(2.5f));
        TEST_REQUIRE(ret->GetUniformValue<gfx::kAmbientColor>()     == gfx::Color::Red);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kDiffuseColor>()     == gfx::Color::Green);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kSpecularColor>()    == gfx::Color::Blue);
        TEST_REQUIRE(ret->GetUniformValue<gfx::kSpecularExponent>() == 128.0f);
        TEST_REQUIRE(ret->IsStatic()            == false);
        TEST_REQUIRE(ret->GetSurfaceType()      == gfx::MaterialClass::SurfaceType::Emissive);
        TEST_REQUIRE(ret->GetTextureMinFilter() == gfx::MaterialClass::MinTextureFilter::Trilinear);
        TEST_REQUIRE(ret->GetTextureMagFilter() == gfx::MaterialClass::MagTextureFilter::Nearest);
        TEST_REQUIRE(ret->GetTextureWrapX()     == gfx::MaterialClass::TextureWrapping::Repeat);
        TEST_REQUIRE(ret->GetTextureWrapY()     == gfx::MaterialClass::TextureWrapping::Repeat);
        TEST_REQUIRE(ret->GetShaderUri() == "my_shader.glsl");
        TEST_REQUIRE(ret->GetShaderSrc() == "some shader source");
        TEST_REQUIRE(ret->GetActiveTextureMap() == "123abc");
        TEST_REQUIRE(*ret->FindUniformValue<int>("int") == 123);
        TEST_REQUIRE(*ret->FindUniformValue<float>("float") == real::float32(56.0f));
        TEST_REQUIRE(*ret->FindUniformValue<glm::vec2>("vec2") == glm::vec2(1.0f, 2.0f));
        TEST_REQUIRE(*ret->FindUniformValue<glm::vec3>("vec3") == glm::vec3(1.0f, 2.0f, 3.0f));
        TEST_REQUIRE(*ret->FindUniformValue<glm::vec4>("vec4") == glm::vec4(1.0f, 2.0f, 3.0f, 4.0f));
        TEST_REQUIRE(*ret->FindUniformValue<gfx::Color4f>("color") == gfx::Color::DarkCyan);

        TEST_REQUIRE(ret->GetNumTextureMaps()   == 1);
        const auto* map = ret->GetTextureMap(0);
        TEST_REQUIRE(map->GetNumTextures()  == 1);
        TEST_REQUIRE(map->GetTextureRect(0) == gfx::FRect(0.5f, 0.6f, 0.7f, 0.8f));
        TEST_REQUIRE(map->GetTextureSource(0)->GetSourceType() == gfx::TextureSource::Source::Filesystem);

    }
    // copy and assignment
    {
        gfx::MaterialClass copy(klass);
        TEST_REQUIRE(copy.GetHash() == klass.GetHash());
        TEST_REQUIRE(copy.GetId() == klass.GetId());

        gfx::MaterialClass temp(gfx::MaterialClass::Type::Color);
        temp =  klass;
        TEST_REQUIRE(temp.GetHash() == klass.GetHash());
        TEST_REQUIRE(temp.GetId() == klass.GetId());

        temp = std::move(klass);
        TEST_REQUIRE(temp.GetHash() == klass.GetHash());
        TEST_REQUIRE(temp.GetId() == klass.GetId());

    }
    // clone
    {
        auto clone = klass.Clone();
        TEST_REQUIRE(clone->GetHash() != klass.GetHash());
        TEST_REQUIRE(clone->GetId() != klass.GetId());
        TEST_REQUIRE(clone->GetSurfaceType() == gfx::MaterialClass::SurfaceType::Emissive);
        TEST_REQUIRE(clone->GetUniformValue<gfx::kBaseColor>() == gfx::Color::HotPink);
        TEST_REQUIRE(clone->IsStatic() == false);
    }
}



// The number of tiles must be computed by taking into account that the
// last tile on a row/column doesn't have a spacing gap after it. I.e. the
// tile grid size is (image size - offset + spacing) / (tile size + spacing)
void unit_test_tilemap_tilecount_bug()
{
    TEST_CASE(test::Type::Feature)

    constexpr auto tile_size = 16u;

    // last tile is flush with the right and bottom image edges.
    // 4 cols, 2 rows: width  = 2 + 4*16 + 3*4 = 78
    //                 height = 2 + 2*16 + 1*4 = 38
    {
        const auto tilemap = MakeTilesheet(78, 38, tile_size, tile_size, 2, 2, 4, 4, 4, 2);
        CheckTilesheet(tilemap, tile_size, tile_size, 4, 2);
    }

    // symmetric padding of 2 around each tile (the legacy layout migrated
    // to offset=padding, spacing=2*padding). One row/col of padding trails
    // the last tile.
    // width = 4 * (16 + 4) = 80, height = 2 * (16 + 4) = 40
    {
        const auto tilemap = MakeTilesheet(80, 40, tile_size, tile_size, 2, 2, 4, 4, 4, 2);
        CheckTilesheet(tilemap, tile_size, tile_size, 4, 2);
    }

    // first tile at 0,0 with a gap between tiles, no margins at all.
    // width = 3*16 + 2*3 = 54, height = 3*16 + 2*3 = 54
    {
        const auto tilemap = MakeTilesheet(54, 54, tile_size, tile_size, 0, 0, 3, 3, 3, 3);
        CheckTilesheet(tilemap, tile_size, tile_size, 3, 3);
    }

    // different spacing/offset on x and y.
    // width = 5 + 3*16 + 2*2 = 57, height = 1 + 2*16 + 1*7 = 40
    {
        const auto tilemap = MakeTilesheet(57, 40, tile_size, tile_size, 5, 1, 2, 7, 3, 2);
        CheckTilesheet(tilemap, tile_size, tile_size, 3, 2);
    }

    // no spacing at all must keep working.
    {
        const auto tilemap = MakeTilesheet(64, 32, tile_size, tile_size, 0, 0, 0, 0, 4, 2);
        CheckTilesheet(tilemap, tile_size, tile_size, 4, 2);
    }
}


EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_maps();
    unit_test_material_class();
    unit_test_tilemap_tilecount_bug();
    return 0;
}
) // TEST_MAIN