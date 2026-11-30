R"CPP_RAW_STRING(//"
// Copyright (c) 2020-2024 Sami Väisänen
// Tilemap shader that renders based on a tilemap texture with
// regular grid layout. Each tile rectangle is indicated by
// an incoming tile index that is then used to sample the
// texture by mapping the the tile index to a tile row and col
// and then mapping those to actual texture coordinates.

#version 300 es

precision highp float;

// @uniforms

uniform uint kMaterialFlags;

// Tilemap texture
uniform sampler2D kTexture;

// The texture sub-rectangle inside a potentially
// bigger potentially texture. Used when dealing with
// textures packed inside other textures (atlasses)
uniform vec4 kTextureBox;

// The base color used to modulate the outgoing color value.
uniform vec4 kBaseColor;

// Alpha cutoff for controllling when to discard the fragment.
// This is useful for using "opaque" rendering with alpha
// cutout sprites.
uniform float kAlphaCutoff;

// Current material time in seconds.
uniform float kTime;

#if defined(GEOMETRY_IS_TILE_BATCH)
  // Tile data texture. One texel per tile, the texel layout depends
  // on the data format. The tile data is always unsigned integers
  // and the sign extension for signed values is done in the shader.
  uniform highp usampler2D kTileDataTexture;
  // The tile data format. Matches gfx::TileBatchTileFormat.
  uniform highp uint kTileDataFormat;
  // The tile palette maps the palette index to the tile index. 256 entries
  // of 16bit tile indices packed two per uint. See gfx::TilePalette.
  layout (std140) uniform TilePalette {
      highp uvec4 kTilePalette[32];
  };
#endif

#if !defined(GEOMETRY_IS_TILE_BILLBOARD) && !defined(GEOMETRY_IS_TILE_BATCH)
  // Specific tile index or 0.0 to use the per vertex tile data.
  // This is used to visualize the tile in cases where there's
  // no actual tile vertex data.
  uniform float kTileIndex;
  uniform float kTileData;
#endif

// Tile size (width, height) in pixels (texels).
uniform vec2 kTileSize;

// The x,y offset into the texture where the actual tile
// data begins.
uniform vec2 kTileOffset;

// The extra space in pixels around each tile.
uniform vec2 kTileSpacing;

// @varyings
// Incoming per vertex tile data.
#ifdef GEOMETRY_IS_TILE_BILLBOARD
  flat in vec2 vTileData;
#endif


// Sign extend a value that has the given number of bits.
//
// NOTE: this is the first function in the shader and must come before any
// conditionally compiled code. The shader source parser treats everything
// before the first code line as declarations and puts the preprocessor
// conditionals there into a different place than the code that follows.
highp int SignExtend(highp uint value, highp uint bits) {
    highp uint sign_bit = 1u << (bits - 1u);
    return int((value ^ sign_bit) - sign_bit);
}

#if defined(GEOMETRY_IS_TILE_BATCH)
  // The unpacked tile data of the tile that the current fragment is on.
  // The values are set by ResolveTileBatchFragment.
  highp uint  gTileIndex = 0u;
  highp int   gTileData  = 0;
  // The fragment's texture coordinates relative to the tile, [0.0, 1.0]
  vec2 gTileCoords = vec2(0.0);
  // True when there's no tile for the fragment.
  bool gTileIsEmpty = false;
  // The screen space derivatives of the fragment's tile coordinates. These
  // are computed from the continuous coordinates over the whole tile grid. The
  // fract() that makes the coordinates relative to the tile jumps from 1.0 to 0.0
  // at the tile edges which would make the hardware derivatives huge there
  // and select the wrong mip level (a seam along the tile edges).
  vec2 gTileCoordsDx = vec2(0.0);
  vec2 gTileCoordsDy = vec2(0.0);

  // Find the tile for the current fragment from the tile data texture, unpack
  // the tile data from the texel and map the palette index to the tile index.
  void ResolveTileBatchFragment() {
      highp ivec2 data_size = textureSize(kTileDataTexture, 0);

      // the quad's texture coordinates go over the whole tile data texture
      // so the integer part is the tile column and row and the fractional part
      // is the position inside the tile. The first row of the data is the top row.
      vec2 map_coords = GetTextureCoords() * vec2(data_size);
      highp ivec2 tile_xy = clamp(ivec2(floor(map_coords)), ivec2(0), data_size - ivec2(1));

      gTileCoords = fract(map_coords);

      // NOTE: derivatives must be computed in uniform control flow, i.e. before
      // any of the (data dependent) branches/discards.
      gTileCoordsDx = dFdx(map_coords);
      gTileCoordsDy = dFdy(map_coords);

      // tile data is always read as unsigned. the tile type memory layout is
      // little endian so the palette index is in the lowest 4/8 bits.
      highp uvec4 texel = texelFetch(kTileDataTexture, tile_xy, 0);

      // the maximum palette index means "no tile". The maximum depends on
      // how many bits the format has for the palette index.
      highp uint max_index = TILE_MAX_PALETTE_INDEX_8BIT;
      // the palette index is what's packed in the tile data. the palette
      // then maps it to the tile index in the tilemap texture.
      highp uint palette_index = 0u;

      if (kTileDataFormat == TILE_DATA_FORMAT_RENDER) {
          palette_index = texel.r;
          gTileData     = 0;
      } else if (kTileDataFormat == TILE_DATA_FORMAT_RENDER_DATA_UINT4) {
          max_index     = TILE_MAX_PALETTE_INDEX_4BIT;
          palette_index = texel.r & TILE_MAX_PALETTE_INDEX_4BIT;
          gTileData     = int(texel.r >> 4u);
      } else if (kTileDataFormat == TILE_DATA_FORMAT_RENDER_DATA_SINT4) {
          max_index     = TILE_MAX_PALETTE_INDEX_4BIT;
          palette_index = texel.r & TILE_MAX_PALETTE_INDEX_4BIT;
          gTileData     = SignExtend(texel.r >> 4u, 4u);
      } else if (kTileDataFormat == TILE_DATA_FORMAT_RENDER_DATA_UINT8) {
          palette_index = texel.r;
          gTileData     = int(texel.g);
      } else if (kTileDataFormat == TILE_DATA_FORMAT_RENDER_DATA_SINT8) {
          palette_index = texel.r;
          gTileData     = SignExtend(texel.g, 8u);
      } else if (kTileDataFormat == TILE_DATA_FORMAT_RENDER_DATA_UINT24) {
          palette_index = texel.r;
          gTileData     = int(texel.g | (texel.b << 8u) | (texel.a << 16u));
      } else if (kTileDataFormat == TILE_DATA_FORMAT_RENDER_DATA_SINT24) {
          palette_index = texel.r;
          gTileData     = SignExtend(texel.g | (texel.b << 8u) | (texel.a << 16u), 24u);
      }

      gTileIsEmpty = (palette_index == max_index);
      if (gTileIsEmpty)
          return;

      // 16bit tile indices packed two per uint, 8 per uvec4. see gfx::TilePalette.
      highp uint word = kTilePalette[palette_index >> 3u][(palette_index >> 1u) & 3u];
      gTileIndex = ((palette_index & 1u) == 0u) ? (word & 0xffffu) : (word >> 16u);
  }
#endif // GEOMETRY_IS_TILE_BATCH

uint GetTileIndex() {
    // to help debugging the material in the editor we're checking the flag
    // here whether we're editing or not and then either return a tile index
    // based on a uniform or a "real" tile index based on tile data.
#if defined(GEOMETRY_IS_TILE_BILLBOARD)
    return uint(vTileData.x);
#elif defined(GEOMETRY_IS_TILE_BATCH)
    return gTileIndex;
#else
    return uint(kTileIndex);
#endif
}

int GetTileData() {
#if defined(GEOMETRY_IS_TILE_BILLBOARD)
    return int(vTileData.y);
#elif defined(GEOMETRY_IS_TILE_BATCH)
    return gTileData;
#else
    return int(kTileData);
#endif
}

#ifndef CUSTOM_FRAGMENT_MAIN
void FragmentShaderMain() {
    // the tile rendering can provide geometry also through GL_POINTS.
    // that means we must then use gl_PointCoord as the texture coordinates
    // for the fragment.
#if defined(GEOMETRY_IS_TILE_BATCH)
    // find the tile for the fragment and unpack the tile data. The
    // texture coordinates are then relative to the tile.
    ResolveTileBatchFragment();
    if (gTileIsEmpty)
        discard;
    vec2 frag_texture_coords = gTileCoords;
#else
    vec2 frag_texture_coords = GetTextureCoords();
#endif

    // compensate a few pixels for texture sampling looking
    // at the neighboring pixels. When we're at the border of
    // the tile we don't want the empty pixels (padding pixels)
    // to get filtered in causing artifacts.
    const vec2 oversampling_margin = vec2(2.0, 2.0);

    // apply texture box transformation
    vec2 texture_box_size      = kTextureBox.zw;
    vec2 texture_box_translate = kTextureBox.xy;

    vec2 texture_size = vec2(textureSize(kTexture, 0));

    vec2 tile_texture_offset   = kTileOffset / texture_size;
    vec2 tile_texture_size     = (kTileSize - 2.0*oversampling_margin) / texture_size;
    vec2 tile_texture_padding  = kTileSpacing / texture_size;
    vec2 tile_texture_box_size = (kTileSize + kTileSpacing) / texture_size;
    vec2 tile_texture_margin   = oversampling_margin / texture_size;

    vec2 tile_map_size = texture_box_size - tile_texture_offset;
    vec2 tile_map_dims = (tile_map_size + tile_texture_padding) / tile_texture_box_size; // rows and cols

    uint tile_index = GetTileIndex();
    uint tile_cols = uint(round(tile_map_dims.x));
    uint tile_rows = uint(round(tile_map_dims.y));
    uint tile_row = tile_index / tile_cols;
    uint tile_col = tile_index - (tile_row * tile_cols);

    if (tile_cols == uint(0)) {
        fs_out.color = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }

    if (tile_rows == uint(0)) {
        fs_out.color = vec4(0.0, 1.0, 0.0, 1.0);
        return;
    }

    // build the final texture coordinate by successively adding offsets
    // in order to map the frag coord to the right texture position inside
    // the tile, inside the tile region of the tile-texture inside the
    // texture box inside the texture atlas.
    vec2 texture_coords = vec2(0.0, 0.0);

    // add texture box offset inside the texture.
    texture_coords += texture_box_translate;

    // add the tile offset inside the texture box to get to the tiles
    texture_coords += tile_texture_offset;

    // add the tile base coord to get to the top-left of
    // the tile coordinate.
    texture_coords += vec2(float(tile_col), float(tile_row)) * tile_texture_box_size;

    // go over the padding (transparent pixels around the tile)
    //texture_coords += tile_texture_padding;

    // offset some more in order to compensate for texture
    // filtering artifacts where texture filtering causes
    // neighboring pixels to be mixed in the. essentially
    // if we're sampling a pixel at the tile border and right
    // next to it we have an "empty" pixel this empty pixel
    // can get mixed in with the real pixel. This will cause
    // artifacts.
    texture_coords += tile_texture_margin;

    // add the frag coordinate relative to the tile's top left
    texture_coords += tile_texture_size * frag_texture_coords;

#if defined(GEOMETRY_IS_TILE_BATCH)
    // sample with explicit derivatives so that the mip level selection doesn't
    // see the jump in the tile coordinates at the tile edges.
    vec4 texture_sample = textureGrad(kTexture, texture_coords,
                                      gTileCoordsDx * tile_texture_size,
                                      gTileCoordsDy * tile_texture_size);
#else
    vec4 texture_sample = texture(kTexture, texture_coords);
#endif

    // produce color value.
    vec4 color = texture_sample * kBaseColor;

    if (color.a <= kAlphaCutoff)
        discard;

    fs_out.color = color;
    fs_out.flags = kMaterialFlags;
}
#endif // CUSTOM_FRAGMENT_MAIN
)CPP_RAW_STRING"
