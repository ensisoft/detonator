cmake_minimum_required(VERSION 3.5)

# some cmake yak yak about msvc CRT libs
cmake_policy(SET CMP0091 NEW)

project(DETONATOR2D)

option(USE_MOLD_LINKER "Use mold linker. https://github.com/rui314/mold" OFF)
option(BUILD_QT_STUFF "Build the editor (and other Qt dependant components" ON)

# On linux we have the problem that transitive dependencies can (and WILL) cause
# problems. For example the stuff we depend on depends on libpng x.y.z but the
# system also has libpng installed just that it's got a version z.y.x.
# Typical example is a random crash in some a library that makes no sense
# such as libpng crashing when opening the Qt file dialog. This happens
# because Qt links against the *system* libpng and the libpng symbols got
# mangled with the symbols from the libpng that we linked against (conan libs)
option(PREFER_SYSTEM_PACKAGES "Use system packages instead of Conan packages on Linux" ON)

# define this on the command line when building a release package.
# cmake ...  -DAPP_VERSION="rel-xxx"
set(APP_VERSION "rel-???" CACHE STRING "Application version")

if (WIN32)
    set(PREFER_SYSTEM_PACKAGES OFF)
endif()

message(STATUS "
            ~~ DETONATOR 2D ~~

    \\\\o Brought to you by Ensisoft o//
        http://www.ensisoft.com
    Copyright (c) 2019-2026 Sami Väisänen
                Ensisoft

    https://github.com/ensisoft/detonator

")

# conan2 doesn't provide CONAN_LIBS anymore, so we'll setup our own array var
# for the same purpose
set(CONAN_LIBS)
if (PREFER_SYSTEM_PACKAGES)
    list(APPEND CONAN_LIBS harfbuzz freetype mpg123 z assimp)
    include_directories("/usr/include/harfbuzz")
    include_directories("/usr/include/freetype2")
else()
    find_package(ZLIB     REQUIRED)
    find_package(HARFBUZZ REQUIRED)
    find_package(FREETYPE REQUIRED)
    find_package(MPG123   REQUIRED)
    find_package(Boost    REQUIRED)
    find_package(assimp   REQUIRED)

    list(APPEND CONAN_LIBS "harfbuzz::harfbuzz")
    list(APPEND CONAN_LIBS "Freetype::Freetype")
    list(APPEND CONAN_LIBS "mpg123::mpg123")
    list(APPEND CONAN_LIBS "ZLIB::ZLIB")
    list(APPEND CONAN_LIBS "assimp::assimp")

    # play  stupid games, win stupid prices.  shove this shit here to make the headers
    # found same like before conan -> conan2 upgrade
    include_directories(${Boost_INCLUDE_DIRS})
    include_directories(${harfbuzz_INCLUDE_DIRS})
    include_directories(${freetype_INCLUDE_DIRS})
    include_directories(${zlib_INCLUDE_DIRS})
endif()

# set variables that are useful when building game specific
# engine libraries. See blast demo for an example of how to
# build a native, game specific, game engine.
set(ENGINE_SRC "${CMAKE_CURRENT_LIST_DIR}/engine")
set(ENGINE_LIBS GameLib EngineLib GfxLib AudioLib UiLib DataLib BaseLib Lua ${CONAN_LIBS} wdk_system)
set(ENGINE_INC
    "${CMAKE_CURRENT_LIST_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}/wdk"
    "${CMAKE_CURRENT_LIST_DIR}/third_party"
    "${CMAKE_CURRENT_LIST_DIR}/third_party/glm"
    "${CMAKE_CURRENT_LIST_DIR}/third_party/box2d/include")
set(ENGINE_DEF)
set(ENGINE_COMPILE_OPTIONS)
set(ENGINE_LINK_OPTIONS)

# https://cmake.org/cmake/help/latest/module/FetchContent.html#examples
# https://jonathanhamberg.com/post/cmake-embedding-git-hash/
include(FetchContent)
FetchContent_Declare(cmake_git_version_tracking
  GIT_REPOSITORY https://github.com/ensisoft/cmake-git-version-tracking.git
  GIT_TAG d7b1e24eadcb60937c1a3615e31f599b2c57b48f
)
FetchContent_MakeAvailable(cmake_git_version_tracking)

# wdk
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/wdk)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/third_party)
# current version is 0.2.1
#add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/third_party/libsamplerate)
# current version is 1.0.31
#add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/third_party/libsndfile)
# current version 2.4.1
#add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/third_party/box2d)

# build game specific native engines. see blast demo for an example
# In a nutshell: the game specific engine needs a custom CMakeLists.txt
# which is invoked by this CMakeLists.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/editor/dist/demos/blast/cpp)

include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/wdk")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party/glm")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party/Khronos")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party/libsamplerate/include")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party/libsndfile/include")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party/lua/src")
include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/third_party/box2d/include")

# this is only for CLion right now
if (UNIX)
    include_directories(BEFORE "${CMAKE_CURRENT_LIST_DIR}/emsdk/upstream/emscripten/system/include")
endif()

# see this bug report about C++14 and Qt
# https://bugreports.qt.io/browse/QTBUG-53002
set(CMAKE_CXX_STANDARD 17)

if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(STATUS "Building with Clang")
    # in case of using something like Ninja we need this explicitly.
    # https://medium.com/@alasher/colored-c-compiler-output-with-ninja-clang-gcc-10bfe7f2b949
    add_compile_options (-fcolor-diagnostics)

    # neargye magic-enum exceeds maximum expression nesting limit
    add_compile_options(-fbracket-depth=1024)

    if (USE_MOLD_LINKER)
        message(STATUS "Using mold linker https://github.com/rui314/mold")
        #set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}" "-fuse-ld=/usr/bin/mold")
        add_link_options(-fuse-ld=mold)
    endif()

elseif (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(STATUS "Building with GCC")
    # in case of using something like Ninja we need this explicitly.
    # https://medium.com/@alasher/colored-c-compiler-output-with-ninja-clang-gcc-10bfe7f2b949
    add_compile_options(-fdiagnostics-color=always)
    # globally enable address sanitizing here
    #add_link_options(-fsanitize=address)

    # iterator debugging. otherwise it's also possible to use the debug containers
    # https://gcc.gnu.org/onlinedocs/libstdc++/manual/debug_mode_using.html#debug_mode.using.specific
    #add_compile_definitions(-D_GLIBCXX_DEBUG)

    # and just like so, suddenly GCC no longer compiles the project after a Linux upgrade!
    add_compile_options(-Wno-changes-meaning)

elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    message(STATUS "Building with MSVC")
    # /wd4251 Qt dll interface crap
    # /wd4275 Qt dll interface crap again
    # /wd4018 signed/unsigned mismatch
    # /wd4244 conversion from double to float
    # /wd4305 truncation from double to float
    # /wd4267 conversion from size_t to int (Qt uses ints extensively)
    add_definitions("/wd4251 /wd4275 /wd4018 /wd4244 /wd4305 /wd4267")

    # generate debugging .pdb files for Release builds on MSVS
    if (CMAKE_BUILD_TYPE MATCHES "Release")
        #  /Zi turns on the .pdb generation. We want this for the release build
        # so that we can do post-mortem debugging with the minidump (from the crash)
        # and the pdb file.
        # /FS is needed for parallel build. It forces data to be written
        # through a serialized surrogate process.
        # NOTE that the /Zi names the .pdb file as vcx0.pdb where the x is
        # the version number. So for example vc120.pdb
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zi")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /FS")
        # http://www.wintellect.com/devcenter/jrobbins/correctly-creating-native-c-release-build-pdbs
        # need to tell the linker also about the debug data.
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /DEBUG")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /OPT:REF")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /OPT:ICF")
        set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /DEBUG")
        set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /OPT:REF")
        set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /OPT:ICF")
    endif()
endif()

# we also need Qt for the time being
if (WIN32)
    set(CMAKE_PREFIX_PATH "C:/Qt/5.15.2/msvc2019_64")
endif()

find_package(Qt5Widgets)
find_package(Qt5OpenGL)
find_package(Qt5Network)
find_package(Qt5Svg)
find_package(Qt5Xml)
if (NOT Qt5Widgets_FOUND)
    message("
Qt5 was not found. Editor will not be built. If you want to build the editor too
you must install Qt5 SDK. Follow the instructions in BUILDING.md. Good luck!
")
    set(BUILD_QT_STUFF OFF)
else()
    message("
Qt ${Qt5Widgets_VERSION} was found and build is configured to build components that
depend on Qt SDK including the amazing DETONATOR editor.
You can turn these components off with the BUILD_QT_STUFF option.
")
endif()

if (BUILD_QT_STUFF)
    message("You've opted to build the amazing DETONATOR editor. Good Choice!
")
else()
    message("Skipping Qt build. No amazing DETONATOR editor for you! Boo.
But let's get those custom game engines built!
")
endif()

if (PREFER_SYSTEM_PACKAGES)
    message("Using system packages. Good luck!")
else()
    message("Using conan packages. God bless!")
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
# this tells cmake to include our *current* directory which is our build directory
# in which the Qt tools (moc and uic) will spit out their generated files.
# so for example when you have "include ui_foobar.h" in your code the
# ui_foobar.h is generated by UIC and will be placed in the current dir.
set(CMAKE_INCLUDE_CURRENT_DIR ON)
# Disable any prefix on debug libraries. This should make it easier to
# switch between debug/release versions when loading the game engine library.
# I.e the way the library is loaded based on its configured name doesn't
# need to change from release to debug.
set(CMAKE_DEBUG_POSTFIX "")

# combine as many translation units as possible into static libraries
# in order to reduce the build times by not repeatedly building a translation
# unit when it's possible to use a library
add_library(BaseLib
    base/assert.cpp
    base/format.cpp
    base/logging.cpp
    base/json.cpp
    base/utility.cpp
    base/trace.cpp
    base/memory.cpp
    base/threadpool.cpp)
add_library(AudioLib
    audio/format.cpp
    audio/loader.cpp
    audio/sndfile.cpp
    audio/mpg123.cpp
    audio/pulseaudio.cpp
    audio/sdl.cpp
    audio/sokol.cpp
    audio/waveout.cpp
    audio/openal.cpp
    audio/audio_graph_source.cpp
    audio/audio_file_source.cpp
    audio/thread_proxy_source.cpp
    audio/player.cpp
    audio/element.cpp
    audio/elements/delay.cpp
    audio/elements/effect.cpp
    audio/elements/file_source.cpp
    audio/elements/gain.cpp
    audio/elements/graph.cpp
    audio/elements/graph_class.cpp
    audio/elements/mixer.cpp
    audio/elements/mixer_source.cpp
    audio/elements/playlist.cpp
    audio/elements/queue.cpp
    audio/elements/resampler.cpp
    audio/elements/sine_source.cpp
    audio/elements/splitter.cpp
    audio/elements/stereo_joiner.cpp
    audio/elements/stereo_maker.cpp
    audio/elements/stereo_splitter.cpp
    audio/elements/stream_source.cpp
    audio/elements/zero_source.cpp)
add_library(DataLib
    data/json.cpp
    data/io.cpp)
add_library(GfxLib
    device/opengles.cpp
    device/vertex.cpp
    graphics/bitmap.cpp
    graphics/bitmap_noise.cpp
    graphics/curve.cpp
    graphics/debug_drawable.cpp
    graphics/effect_drawable.cpp
    graphics/drawable_effect.cpp
    graphics/drawable_geometry.cpp
    graphics/device.cpp
    graphics/device_algo.cpp
    graphics/device_framebuffer.cpp
    graphics/device_geometry.cpp
    graphics/device_instance.cpp
    graphics/device_program.cpp
    graphics/device_shader.cpp
    graphics/device_texture.cpp
    graphics/device_uniform_buffer.cpp
    graphics/drawcall.cpp
    graphics/drawable.cpp
    graphics/drawcmd.cpp
    graphics/drawing.cpp
    graphics/generic_shader_program.cpp
    graphics/geometry.cpp
    graphics/guidegrid.cpp
    graphics/image.cpp
    graphics/linebatch.cpp
    graphics/loader.cpp
    graphics/material.cpp
    graphics/material_class.cpp
    graphics/material_class_api.cpp
    graphics/material_instance.cpp
    graphics/painter.cpp
    graphics/paint_context.cpp
    graphics/particle_engine.cpp
    graphics/pixel.cpp
    graphics/polygon_mesh.cpp
    graphics/renderpass.cpp
    graphics/shader_code.cpp
    graphics/shader_program.cpp
    graphics/shader_source.cpp
    graphics/simple_shape.cpp
    graphics/simple_shape_base.cpp
    graphics/text_buffer.cpp
    graphics/text_font.cpp
    graphics/text_material.cpp
    graphics/texture_bitmap_buffer_source.cpp
    graphics/texture_bitmap_generator_source.cpp
    graphics/texture_file_source.cpp
    graphics/texture_map.cpp
    graphics/texture_text_buffer_source.cpp
    graphics/texture_texture_source.cpp
    graphics/tilebillboard.cpp
    graphics/tilebatch.cpp
    graphics/tilepalette.cpp
    graphics/utility.cpp
    graphics/vertex.cpp
    graphics/vertex_buffer.cpp
    graphics/tool/polygon.cpp
    third_party/stb/stb_image.c
    third_party/stb/stb_image_write.c
    third_party/base64/base64.cpp)
add_library(GameLib
    game/curve.cpp
    game/curve_types.cpp
    game/timeline_animation.cpp
    game/timeline_animator.cpp
    game/entity.cpp
    game/entity_class.cpp
    game/entity_node.cpp
    game/entity_node_drawable_item.cpp
    game/entity_node_fixture.cpp
    game/entity_node_light.cpp
    game/entity_node_rigid_body.cpp
    game/entity_node_rigid_body_joint.cpp
    game/entity_node_spatial_node.cpp
    game/entity_node_text_item.cpp
    game/entity_node_tilemap_node.cpp
    game/entity_node_linear_mover.cpp
    game/entity_node_spline_mover.cpp
    game/entity_node_mesh_effect.cpp
    game/entity_placement.cpp
    game/entity_state.cpp
    game/entity_state_controller.cpp
    game/timeline_kinematic_animator.cpp
    game/timeline_material_animator.cpp
    game/timeline_property_animator.cpp
    game/timeline_animation_trigger.cpp
    game/scene.cpp
    game/scene_class.cpp
    game/scriptvar.cpp
    game/spline.cpp
    game/tilemap.cpp
    game/tilemap_class.cpp
    game/tilemap_layer.cpp
    game/tilemap_layer_class.cpp
    game/timeline_transform_animator.cpp)
add_library(EngineLib
    engine/audio.cpp
    engine/c4_base.cpp
    engine/c4_data.cpp
    engine/c4_game_runtime.cpp
    engine/c4_gfx.cpp
    engine/c4_glue.cpp
    engine/c4_uik.cpp
    engine/c4_util.cpp
    engine/c4_wdk.cpp
    engine/camera.cpp
    engine/context.cpp
    engine/cpp_game_runtime.cpp
    engine/engine-logo.cpp
    engine/engine.cpp
    engine/graphics.cpp
    engine/loader.cpp
    engine/lua_base.cpp
    engine/lua_data.cpp
    engine/lua_game.cpp
    engine/lua_game_runtime.cpp
    engine/lua_gfx.cpp
    engine/lua_glm.cpp
    engine/lua_uik.cpp
    engine/lua_util.cpp
    engine/lua_wdk.cpp
    engine/physics.cpp
    engine/renderer.cpp
    engine/state.cpp
    engine/ui.cpp)
add_library(UiLib
    uikit/animation.cpp
    uikit/layout.cpp
    uikit/widget.cpp
    uikit/window.cpp)
add_library(ScriptLib
    script/assembler.cpp
    script/builtin/math.cpp
    script/ast.cpp
    script/compiler.cpp
    script/compiler_array.cpp
    script/compiler_dict.cpp
    script/compiler_vector.cpp
    script/allocator.cpp
    script/intrinsic.cpp
    script/lexer.cpp
    script/opcode.cpp
    script/parser.cpp
    script/verify.cpp
    script/vm.cpp)

target_include_directories(AudioLib  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(BaseLib   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(DataLib   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(GameLib   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(GfxLib    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(EngineLib PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(UiLib     PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_include_directories(ScriptLib PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
# the engine runs C4 scripts
target_link_libraries(EngineLib PUBLIC ScriptLib)
if (UNIX)
    target_compile_options(AudioLib  PRIVATE -fPIC)
    target_compile_options(DataLib   PRIVATE -fPIC)
    target_compile_options(GameLib   PRIVATE -fPIC)
    target_compile_options(BaseLib   PRIVATE -fPIC)
    target_compile_options(GfxLib    PRIVATE -fPIC)
    target_compile_options(EngineLib PRIVATE -fPIC)
    target_compile_options(UiLib     PRIVATE -fPIC)
    target_compile_options(ScriptLib PRIVATE -fPIC)

    target_link_libraries(AudioLib INTERFACE pulse)
    target_link_libraries(AudioLib INTERFACE pthread)
    target_link_libraries(AudioLib INTERFACE samplerate)
    target_link_libraries(AudioLib INTERFACE sndfile)
endif()
if (MSVC)
   target_compile_options(EngineLib  PRIVATE /bigobj)

   target_link_libraries(AudioLib INTERFACE samplerate)
   target_link_libraries(AudioLib INTERFACE sndfile)
endif()

target_link_libraries(EngineLib INTERFACE box2d)
# somehow this shit is now needed with conan2 deps...
target_link_libraries(AudioLib      PUBLIC ${CONAN_LIBS})
target_link_libraries(DataLib       PUBLIC ${CONAN_LIBS})
target_link_libraries(BaseLib       PUBLIC ${CONAN_LIBS})
target_link_libraries(GameLib       PUBLIC ${CONAN_LIBS})
target_link_libraries(GfxLib        PUBLIC ${CONAN_LIBS})
target_link_libraries(EngineLib     PUBLIC ${CONAN_LIBS})
target_link_libraries(UiLib         PUBLIC ${CONAN_LIBS})

if (BUILD_QT_STUFF)

    add_library(QuaZip
        third_party/quazip/quazip/unzip.c
        third_party/quazip/quazip/zip.c
        third_party/quazip/quazip/JlCompress.cpp
        third_party/quazip/quazip/qioapi.cpp
        third_party/quazip/quazip/quaadler32.cpp
        third_party/quazip/quazip/quachecksum32.cpp
        third_party/quazip/quazip/quacrc32.cpp
        third_party/quazip/quazip/quagzipfile.cpp
        third_party/quazip/quazip/quaziodevice.cpp
        third_party/quazip/quazip/quazip.cpp
        third_party/quazip/quazip/quazipdir.cpp
        third_party/quazip/quazip/quazipfile.cpp
        third_party/quazip/quazip/quazipfileinfo.cpp
        third_party/quazip/quazip/quazipnewinfo.cpp)
    target_compile_definitions(QuaZip PUBLIC QUAZIP_STATIC)
    target_link_libraries(QuaZip Qt5::Core)
    if (NOT PREFER_SYSTEM_PACKAGES)
        target_link_libraries(QuaZip ZLIB::ZLIB)
    endif()


    add_library(QtColorWidgets
            third_party/Qt-Color-Widgets/src/abstract_widget_list.cpp
            third_party/Qt-Color-Widgets/src/bound_color_selector.cpp
            third_party/Qt-Color-Widgets/src/color_2d_slider.cpp
            third_party/Qt-Color-Widgets/src/color_delegate.cpp
            third_party/Qt-Color-Widgets/src/color_dialog.cpp
            third_party/Qt-Color-Widgets/src/color_dialog.ui
            third_party/Qt-Color-Widgets/src/color_line_edit.cpp
            third_party/Qt-Color-Widgets/src/color_list_widget.cpp
            third_party/Qt-Color-Widgets/src/color_names.cpp
            third_party/Qt-Color-Widgets/src/color_palette.cpp
            third_party/Qt-Color-Widgets/src/color_palette_model.cpp
            third_party/Qt-Color-Widgets/src/color_palette_widget.cpp
            third_party/Qt-Color-Widgets/src/color_palette_widget.ui
            third_party/Qt-Color-Widgets/src/color_preview.cpp
            third_party/Qt-Color-Widgets/src/color_selector.cpp
            third_party/Qt-Color-Widgets/src/color_utils.cpp
            third_party/Qt-Color-Widgets/src/color_wheel.cpp
            third_party/Qt-Color-Widgets/src/color_widgets.qrc
            third_party/Qt-Color-Widgets/src/gradient_slider.cpp
            third_party/Qt-Color-Widgets/src/hue_slider.cpp
            third_party/Qt-Color-Widgets/src/swatch.cpp
            third_party/Qt-Color-Widgets/include/abstract_widget_list.hpp
            third_party/Qt-Color-Widgets/include/bound_color_selector.hpp
            third_party/Qt-Color-Widgets/include/color_2d_slider.hpp
            third_party/Qt-Color-Widgets/include/color_delegate.hpp
            third_party/Qt-Color-Widgets/include/color_dialog.hpp
            third_party/Qt-Color-Widgets/include/color_line_edit.hpp
            third_party/Qt-Color-Widgets/include/color_list_widget.hpp
            third_party/Qt-Color-Widgets/include/color_names.hpp
            third_party/Qt-Color-Widgets/include/color_palette.hpp
            third_party/Qt-Color-Widgets/include/color_palette_model.hpp
            third_party/Qt-Color-Widgets/include/color_palette_widget.hpp
            third_party/Qt-Color-Widgets/include/color_preview.hpp
            third_party/Qt-Color-Widgets/include/color_selector.hpp
            third_party/Qt-Color-Widgets/include/color_wheel.hpp
            third_party/Qt-Color-Widgets/include/colorwidgets_global.hpp
            third_party/Qt-Color-Widgets/include/gradient_slider.hpp
            third_party/Qt-Color-Widgets/include/hue_slider.hpp
            third_party/Qt-Color-Widgets/include/swatch.hpp)
    target_include_directories(QtColorWidgets PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/Qt-Color-Widgets/include")
    target_compile_definitions(QtColorWidgets PRIVATE "QTCOLORWIDGETS_LIBRARY")
    target_link_libraries(QtColorWidgets Qt5::Widgets Qt5::Core Qt5::CorePrivate)
    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # suppress some noise coming from Qt (Qt-Color-Widgets)
        target_compile_options(QtColorWidgets PRIVATE -Wno-deprecated-declarations)
    endif()

    add_library(tree-sitter third_party/tree-sitter/src/lib.c
            third_party/tree-sitter/lua/parser.c
            third_party/tree-sitter/lua/scanner.c
            script/tree-sitter-c4/src/parser.c)
    target_include_directories(tree-sitter PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/tree-sitter/include"
            "${CMAKE_CURRENT_LIST_DIR}/third_party/tree-sitter/src"
            "${CMAKE_CURRENT_LIST_DIR}/third_party/tree-sitter/lua")

    if(WIN32)
        set(ICON_SOURCE "editor/resource/icon.rc")
    endif()

    # Editor application.
    add_executable(Detonator
        audio/format.cpp
        audio/loader.cpp
        audio/sndfile.cpp
        audio/mpg123.cpp
        audio/pulseaudio.cpp
        audio/sdl.cpp
        audio/sokol.cpp
        audio/waveout.cpp
        audio/openal.cpp
        audio/audio_graph_source.cpp
        audio/audio_file_source.cpp
        audio/thread_proxy_source.cpp
        audio/player.cpp
        audio/element.cpp
        audio/elements/delay.cpp
        audio/elements/effect.cpp
        audio/elements/file_source.cpp
        audio/elements/gain.cpp
        audio/elements/graph.cpp
        audio/elements/graph_class.cpp
        audio/elements/mixer.cpp
        audio/elements/mixer_source.cpp
        audio/elements/playlist.cpp
        audio/elements/queue.cpp
        audio/elements/resampler.cpp
        audio/elements/sine_source.cpp
        audio/elements/splitter.cpp
        audio/elements/stereo_joiner.cpp
        audio/elements/stereo_maker.cpp
        audio/elements/stereo_splitter.cpp
        audio/elements/stream_source.cpp
        audio/elements/zero_source.cpp
        base/wavefront.cpp
        graphics/tool/polygon.cpp
        graphics/format.cpp
        graphics/wavefront_mesh.cpp
        editor/app/import.h
        editor/app/import.cpp
        editor/app/event.h
        editor/app/eventlog.h
        editor/app/eventlog.cpp
        editor/app/window-eventlog.h
        editor/app/window-eventlog.cpp
        editor/app/format.h
        editor/app/format.cpp
        editor/app/packing.h
        editor/app/packing.cpp
        editor/app/platform.h
        editor/app/platform.cpp
        editor/app/utility.h
        editor/app/utility.cpp
        editor/app/workspace.h
        editor/app/workspace.cpp
        editor/app/project_settings.cpp
        editor/app/workspace_resource_packer.cpp
        editor/app/zip_archive.cpp
        editor/app/zip_archive_exporter.cpp
        editor/app/zip_archive_importer.cpp
        editor/app/buffer.h
        editor/app/buffer.cpp
        editor/app/packing.cpp
        editor/app/process.h
        editor/app/process.cpp
        editor/app/ipc.cpp
        editor/app/claude-script.cpp
        editor/app/resource.cpp
        editor/app/resource_cache.cpp
        editor/app/lua-tools.cpp
        editor/app/c4-tools.cpp
        editor/app/lua-doc.cpp
        editor/app/code-theme.cpp
        editor/app/code-tools.cpp
        editor/gui/audiowidget.h
        editor/gui/audiowidget.ui
        editor/gui/audiowidget.cpp
        editor/gui/animationtrackwidget.h
        editor/gui/animationtrackwidget.ui
        editor/gui/animationtrackwidget.cpp
        editor/gui/childwindow.h
        editor/gui/childwindow.cpp
        editor/gui/childwindow.ui
        editor/gui/fudialog.h
        editor/gui/fudialog.cpp
        editor/gui/completer.ui
        editor/gui/codewidget.h
        editor/gui/codewidget.cpp
        editor/gui/drawing.cpp
        editor/gui/playwindow.h
        editor/gui/playwindow.cpp
        editor/gui/playwindow.ui
        editor/gui/dlganimator.h
        editor/gui/dlganimator.ui
        editor/gui/dlganimator.cpp
        editor/gui/dlgeventlog.h
        editor/gui/dlgeventlog.ui
        editor/gui/dlgeventlog.cpp
        editor/gui/dlgvcs.h
        editor/gui/dlgvcs.ui
        editor/gui/dlgvcs.cpp
        editor/gui/dlgsvg.h
        editor/gui/dlgsvg.ui
        editor/gui/dlgsvg.cpp
        editor/gui/dlgabout.h
        editor/gui/dlgabout.ui
        editor/gui/dlgabout.cpp
        editor/gui/dlgcomplete.h
        editor/gui/dlgcomplete.ui
        editor/gui/dlgcomplete.cpp
        editor/gui/dlgcurveparams.h
        editor/gui/dlgcurveparams.ui
        editor/gui/dlgcurveparams.cpp
        editor/gui/dlgjoint.h
        editor/gui/dlgjoint.ui
        editor/gui/dlgjoint.cpp
        editor/gui/dlgsettings.h
        editor/gui/dlgsettings.ui
        editor/gui/dlgsettings.cpp
        editor/gui/dlgfindentity.ui
        editor/gui/dlgentity.h
        editor/gui/dlgentity.ui
        editor/gui/dlgentity.cpp
        editor/gui/dlgbitmap.h
        editor/gui/dlgbitmap.cpp
        editor/gui/dlgtext.h
        editor/gui/dlgtext.cpp
        editor/gui/dlgtext.ui
        editor/gui/dlgfont.h
        editor/gui/dlgfont.ui
        editor/gui/dlgfont.cpp
        editor/gui/dlgtexturerect.h
        editor/gui/dlgtexturerect.ui
        editor/gui/dlgtexturerect.cpp
        editor/gui/dlgimgview.h
        editor/gui/dlgimgview.ui
        editor/gui/dlgimgview.cpp
        editor/gui/dlgimgpack.ui
        editor/gui/dlgimgpack.h
        editor/gui/dlgimgpack.cpp
        editor/gui/dlgparticle.h
        editor/gui/dlgparticle.ui
        editor/gui/dlgparticle.cpp
        editor/gui/dlgmaterial.h
        editor/gui/dlgmaterial.ui
        editor/gui/dlgmaterial.cpp
        editor/gui/dlgmaterialparams.h
        editor/gui/dlgmaterialparams.ui
        editor/gui/dlgmaterialparams.cpp
        editor/gui/dlgmodelimport.h
        editor/gui/dlgmodelimport.ui
        editor/gui/dlgmodelimport.cpp
        editor/gui/dlgpackage.h
        editor/gui/dlgpackage.ui
        editor/gui/dlgpackage.cpp
        editor/gui/dlgprogress.h
        editor/gui/dlgprogress.ui
        editor/gui/dlgprogress.cpp
        editor/gui/dlgproject.h
        editor/gui/dlgproject.ui
        editor/gui/dlgproject.cpp
        editor/gui/dlgresdeps.h
        editor/gui/dlgresdeps.ui
        editor/gui/dlgresdeps.cpp
        editor/gui/dlgsave.h
        editor/gui/dlgsave.ui
        editor/gui/dlgsave.cpp
        editor/gui/dlgopen.h
        editor/gui/dlgopen.ui
        editor/gui/dlgopen.cpp
        editor/gui/dlgscriptvarname.h
        editor/gui/dlgscriptvarname.ui
        editor/gui/dlgscriptvarname.cpp
        editor/gui/dlgscriptvar.h
        editor/gui/dlgscriptvar.ui
        editor/gui/dlgscriptvar.cpp
        editor/gui/dlgstyleproperties.h
        editor/gui/dlgstyleproperties.ui
        editor/gui/dlgstyleproperties.cpp
        editor/gui/dlgtextedit.h
        editor/gui/dlgtextedit.ui
        editor/gui/dlgtextedit.cpp
        editor/gui/dlgwidgetlist.h
        editor/gui/dlgwidgetlist.ui
        editor/gui/dlgwidgetlist.cpp
        editor/gui/dlggradient.h
        editor/gui/dlggradient.ui
        editor/gui/dlgnew.h
        editor/gui/dlgnew.ui
        editor/gui/dlgtilemap.h
        editor/gui/dlgtilemap.ui
        editor/gui/dlgtilemap.cpp
        editor/gui/dlgfontmap.h
        editor/gui/dlgfontmap.ui
        editor/gui/dlgfontmap.cpp
        editor/gui/dlgtilelayer.h
        editor/gui/dlgtilelayer.ui
        editor/gui/dlgtileimport.h
        editor/gui/dlgtileimport.ui
        editor/gui/dlgtileimport.cpp
        editor/gui/dlgtiletool.h
        editor/gui/dlgtiletool.ui
        editor/gui/dlgtiletool.cpp
        editor/gui/dlgimport.h
        editor/gui/dlgimport.ui
        editor/gui/dlgimport.cpp
        editor/gui/dlgmigrationlog.h
        editor/gui/dlgmigrationlog.ui
        editor/gui/dlgmigrationlog.cpp
        editor/gui/gfxwidget.h
        editor/gui/gfxwidget.cpp
        editor/gui/gfxmenu.h
        editor/gui/gfxmenu.cpp
        editor/gui/mainwidget.h
        editor/gui/mainwindow.h
        editor/gui/mainwindow.cpp
        editor/gui/mainwindow.ui
        editor/gui/viewwindow.h
        editor/gui/viewwindow.ui
        editor/gui/viewwindow.cpp
        editor/gui/main.cpp
        editor/gui/particlewidget.h
        editor/gui/particlewidget.cpp
        editor/gui/particlewidget.ui
        editor/gui/polygonwidget.ui
        editor/gui/polygonwidget.h
        editor/gui/polygonwidget.cpp
        editor/gui/materialwidget.h
        editor/gui/materialwidget.cpp
        editor/gui/materialwidget.ui
        editor/gui/materialmapwidget.h
        editor/gui/materialmapwidget.ui
        editor/gui/materialmapwidget.cpp
        editor/gui/entitywidget.h
        editor/gui/entitywidget.ui
        editor/gui/entitywidget.cpp
        editor/gui/scenewidget.h
        editor/gui/scenewidget.ui
        editor/gui/scenewidget.cpp
        editor/gui/scriptwidget.h
        editor/gui/scriptwidget.ui
        editor/gui/scriptwidget.cpp
        editor/gui/settings.h
        editor/gui/settings.cpp
        editor/gui/doubleslider.h
        editor/gui/doubleslider.ui
        editor/gui/doubleslider.cpp
        editor/gui/spinboxwidget.h
        editor/gui/doublespinbox.ui
        editor/gui/spinboxwidget.cpp
        editor/gui/collapsible_widget.h
        editor/gui/collapsible_widget.ui
        editor/gui/collapsible_widget.cpp
        editor/gui/curvewidget.cpp
        editor/gui/curvewidget.h
        editor/gui/treewidget.h
        editor/gui/treewidget.cpp
        editor/gui/timelinewidget.h
        editor/gui/timelinewidget.cpp
        editor/gui/rangewidget.h
        editor/gui/rangewidget.cpp
        editor/gui/uiwidget.h
        editor/gui/uiwidget.ui
        editor/gui/uiwidget.cpp
        editor/gui/tileselection.h
        editor/gui/tileselection.cpp
        editor/gui/tilemapwidget.h
        editor/gui/tilemapwidget.ui
        editor/gui/tilemapwidget.cpp
        editor/gui/uniform.h
        editor/gui/uniform.ui
        editor/gui/uniform.cpp
        editor/gui/vector2.h
        editor/gui/vector2.ui
        editor/gui/vector2i.ui
        editor/gui/vector2.cpp
        editor/gui/vector3.h
        editor/gui/vector3.ui
        editor/gui/vector3i.ui
        editor/gui/vector3.cpp
        editor/gui/vector4.h
        editor/gui/vector4.ui
        editor/gui/vector4i.ui
        editor/gui/vector4.cpp
        editor/gui/palettematerial.h
        editor/gui/palettematerial.ui
        editor/gui/palettematerial.cpp
        editor/gui/sampler.h
        editor/gui/sampler.ui
        editor/gui/widgetstylewidget.h
        editor/gui/widgetstylewidget.ui
        editor/gui/widgetstylewidget.cpp
        editor/gui/timewidget.h
        editor/gui/timewidget.ui
        editor/gui/timewidget.cpp
        editor/gui/utility.cpp
        editor/gui/svg/svgview.h
        editor/gui/svg/svgview.cpp
        editor/gui/imgpack.cpp
        editor/gui/translation.h
        editor/gui/translation.cpp
        editor/gui/spritewidget.h
        editor/gui/spritewidget.ui
        editor/gui/spritewidget.cpp
        editor/resource/resource.qrc
        editor/welcome.qrc
        ${ICON_SOURCE}
        editor/gui/darkstyle/darkstyle.cpp
        editor/gui/darkstyle/darkstyle.h
        editor/gui/darkstyle/stylecommon.h
        editor/gui/darkstyle/stylecommon.cpp
        editor/gui/darkstyle/darkstyle.qrc

        editor/gui/framelesswindow/framelesswindow.h
        editor/gui/framelesswindow/framelesswindow.ui
        editor/gui/framelesswindow/framelesswindow.cpp
        editor/gui/framelesswindow/windowdragger.h
        editor/gui/framelesswindow/windowdragger.cpp
        editor/gui/framelesswindow/framelesswindow.qrc
    )
    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # suppress some noise coming from Qt (Qt-Color-Widgets)
        target_compile_options(Detonator PRIVATE -Wno-deprecated-declarations)
    endif()

    target_compile_definitions(Detonator PRIVATE APP_VERSION="${APP_VERSION}")
    target_compile_definitions(Detonator PRIVATE DETONATOR_EDITOR_BUILD)
    target_compile_definitions(Detonator PRIVATE "QTCOLORWIDGETS_LIBRARY")
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor")
    # add this include for the promoted widgets
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/gui")
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/gui/framelesswindow")
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/Qt-Color-Widgets/include")
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/quazip/")
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/tree-sitter/include")
    # support Clion finding the generated headers (see AUTOGEN_BUILD_DIR)
    target_include_directories(Detonator PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Editor_autogen/include")
    target_link_libraries(Detonator Qt5::Widgets Qt5::OpenGL Qt5::Core Qt5::CorePrivate Qt5::Network Qt5::Svg Qt5::Xml)
    target_link_libraries(Detonator EngineLib GameLib UiLib GfxLib DataLib BaseLib)
    target_link_libraries(Detonator Lua)
    target_link_libraries(Detonator QtColorWidgets)
    target_link_libraries(Detonator QuaZip)
    target_link_libraries(Detonator ${CONAN_LIBS})
    target_link_libraries(Detonator cmake_git_version_tracking)
    target_link_libraries(Detonator tree-sitter)
    target_link_libraries(Detonator samplerate)
    target_link_libraries(Detonator sndfile)
    if (UNIX)
        target_link_libraries(Detonator pulse)
        target_link_libraries(Detonator pthread)
    endif()
    install(TARGETS Detonator DESTINATION  "${CMAKE_CURRENT_LIST_DIR}/editor/dist")

    # game host application which provides a host process to load the game
    # libraries for playback.
    add_executable(EditorGameHost
        graphics/format.cpp
        editor/app/format.cpp
        editor/app/utility.cpp
        editor/app/eventlog.h
        editor/app/eventlog.cpp
        editor/app/packing.cpp
        editor/app/workspace.h
        editor/app/workspace.cpp
        editor/app/project_settings.cpp
        editor/app/workspace_resource_packer.cpp
        editor/app/zip_archive.cpp
        editor/app/zip_archive_exporter.cpp
        editor/app/zip_archive_importer.cpp
        editor/app/resource.cpp
        editor/app/buffer.cpp
        editor/app/window-eventlog.cpp
        editor/app/ipc.h
        editor/app/ipc.cpp
        editor/app/claude-script.h
        editor/app/claude-script.cpp
        editor/app/process.cpp
        editor/gui/host.cpp
        editor/gui/utility.h
        editor/gui/playwindow.h
        editor/gui/playwindow.ui
        editor/gui/playwindow.cpp
        editor/gui/dlgeventlog.h
        editor/gui/dlgeventlog.ui
        editor/gui/dlgeventlog.cpp
        editor/resource/resource.qrc
        ${ICON_SOURCE}
        editor/gui/darkstyle/darkstyle.cpp
        editor/gui/darkstyle/darkstyle.h
        editor/gui/darkstyle/stylecommon.h
        editor/gui/darkstyle/stylecommon.cpp
        editor/gui/darkstyle/darkstyle.qrc
    )
    target_compile_definitions(EditorGameHost PRIVATE APP_VERSION="${APP_VERSION}")
    target_compile_definitions(EditorGameHost PRIVATE DETONATOR_GAMEHOST_BUILD)
    target_include_directories(EditorGameHost PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor")
    target_include_directories(EditorGameHost PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/gui")
    target_include_directories(EditorGameHost PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/Qt-Color-Widgets/include")
    target_include_directories(EditorGameHost PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/quazip/")
    # support Clion finding the generated headers (see AUTOGEN_BUILD_DIR)
    target_include_directories(EditorGameHost PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/EditorGameHost_autogen/include")
    target_link_libraries(EditorGameHost Qt5::Widgets Qt5::OpenGL Qt5::Core Qt5::CorePrivate Qt5::Network)
    target_link_libraries(EditorGameHost GameLib EngineLib AudioLib UiLib GfxLib DataLib BaseLib)
    target_link_libraries(EditorGameHost QuaZip)
    target_link_libraries(EditorGameHost ${CONAN_LIBS})
    target_link_libraries(EditorGameHost cmake_git_version_tracking)
    install(TARGETS EditorGameHost DESTINATION  "${CMAKE_CURRENT_LIST_DIR}/editor/dist")

    # unit tests
    add_executable(unit_test_ipc
            editor/app/unit_test/unit_test_ipc.cpp
            editor/app/eventlog.cpp
            editor/app/format.cpp
            editor/app/utility.cpp
            editor/app/workspace.cpp
            editor/app/project_settings.cpp
            editor/app/workspace_resource_packer.cpp
            editor/app/zip_archive.cpp
            editor/app/zip_archive_exporter.cpp
            editor/app/zip_archive_importer.cpp
            editor/app/resource.cpp
            editor/app/buffer.cpp
            editor/app/ipc.cpp
            editor/app/packing.cpp
            editor/app/process.cpp)
    target_include_directories(unit_test_ipc PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/quazip/")
    target_include_directories(unit_test_ipc PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
    # FIX RANDOM RUNTIME GLIB VOMIT STATIC ASSERTION FAILURE BY RANDOMLY CHANGING THE
    # ORDER OF THE LIBRARIES HERE!
    target_link_libraries(unit_test_ipc GameLib EngineLib AudioLib UiLib GfxLib DataLib BaseLib ${CONAN_LIBS})
    target_link_libraries(unit_test_ipc Qt5::Widgets Qt5::OpenGL Qt5::Core Qt5::CorePrivate Qt5::Network)
    target_link_libraries(unit_test_ipc QuaZip)


    add_executable(unit_test_lua_tool
            editor/app/unit_test/unit_test_lua_tool.cpp
            editor/app/utility.cpp
            editor/app/lua-tools.cpp
            editor/app/c4-tools.cpp
            base/assert.cpp)
    target_include_directories(unit_test_lua_tool  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/tree-sitter/include")
    target_include_directories(unit_test_lua_tool  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
    target_link_libraries(unit_test_lua_tool Qt5::Widgets Qt5::Core tree-sitter)


    add_executable(unit_test_resource
            editor/app/unit_test/unit_test_resource.cpp
            editor/app/utility.cpp
            base/assert.cpp)
    target_include_directories(unit_test_resource  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
    target_link_libraries(unit_test_resource Qt5::Core Qt5::Widgets UiLib DataLib BaseLib)


    add_executable(unit_test_workspace
            editor/app/unit_test/unit_test_workspace.cpp
            engine/loader.cpp
            editor/app/utility.cpp
            editor/app/format.cpp
            editor/app/eventlog.cpp
            editor/app/workspace.cpp
            editor/app/project_settings.cpp
            editor/app/workspace_resource_packer.cpp
            editor/app/zip_archive.cpp
            editor/app/zip_archive_exporter.cpp
            editor/app/zip_archive_importer.cpp
            editor/app/resource.cpp
            editor/app/resource_cache.cpp
            editor/app/buffer.cpp
            editor/app/packing.cpp
            editor/app/process.cpp)
    target_include_directories(unit_test_workspace PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/quazip/")
    target_include_directories(unit_test_workspace PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
    target_link_libraries(unit_test_workspace GameLib EngineLib AudioLib UiLib GfxLib DataLib BaseLib)
    target_link_libraries(unit_test_workspace QuaZip)
    target_link_libraries(unit_test_workspace Qt5::Core Qt5::Widgets Qt5::CorePrivate Qt5::Network ${CONAN_LIBS})

    add_executable(unit_test_event_log
            editor/app/unit_test/unit_test_window-eventlog.cpp
            editor/app/window-eventlog.cpp)
    target_include_directories(unit_test_event_log PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
    target_link_libraries(unit_test_event_log Qt5::Core DataLib BaseLib)

    add_executable(unit_test_gui
            base/assert.cpp
            base/json.cpp
            base/utility.cpp
            data/json.cpp
            editor/app/utility.cpp
            editor/app/eventlog.cpp
            editor/gui/gfxwidget.cpp
            editor/gui/gfxmenu.cpp
            editor/gui/settings.cpp
            editor/gui/unit_test/unit_test.cpp
            editor/gui/collapsible_widget.h
            editor/gui/collapsible_widget.ui
            editor/gui/collapsible_widget.cpp
            editor/gui/tileselection.cpp
            third_party/base64/base64.cpp)
    target_compile_definitions(unit_test_gui PRIVATE "QTCOLORWIDGETS_LIBRARY")
    target_include_directories(unit_test_gui PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor")
    # add this include for the promoted widgets
    target_include_directories(unit_test_gui PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/gui")
    target_include_directories(unit_test_gui PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/Qt-Color-Widgets/include")
    target_include_directories(unit_test_gui PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
    # FIX RANDOM RUNTIME GLIB VOMIT STATIC ASSERTION FAILURE BY RANDOMLY CHANGING THE
    # ORDER OF THE LIBRARIES HERE!
    target_link_libraries(unit_test_gui GameLib EngineLib AudioLib UiLib GfxLib DataLib BaseLib ${CONAN_LIBS})
    target_link_libraries(unit_test_gui QtColorWidgets Qt5::Widgets Qt5::OpenGL Qt5::Core Qt5::CorePrivate Qt5::Network)

    add_test(NAME unit_test_ipc       COMMAND unit_test_ipc)
    add_test(NAME unit_test_lua_tool  COMMAND unit_test_lua_tool)
    add_test(NAME unit_test_resource  COMMAND unit_test_resource)
    add_test(NAME unit_test_workspace COMMAND unit_test_workspace)
    add_test(NAME unit_test_event_log COMMAND unit_test_event_log)
    add_test(NAME unit_test_gui       COMMAND unit_test_gui)

endif() # BUILD_QT_STUFF

# Copy the Python based http-server for serving the HTML5/WASM game locally
# with the right access policy headers for enabling some features such
# as the infamous SharedArrayBuffer
install(FILES "${CMAKE_CURRENT_LIST_DIR}/tools/http-server.py" DESTINATION "${CMAKE_CURRENT_LIST_DIR}/editor/dist")

# audio test application. Simple console application that plays
# OGG and WAV files in several different formats.
add_executable(audio_test
    audio/format.cpp
    audio/loader.cpp
    audio/sndfile.cpp
    audio/mpg123.cpp
    audio/pulseaudio.cpp
    audio/waveout.cpp
    audio/openal.cpp
    audio/sdl.cpp
    audio/sokol.cpp
    audio/audio_graph_source.cpp
    audio/audio_file_source.cpp
    audio/thread_proxy_source.cpp
    audio/player.cpp
    audio/element.cpp
    audio/elements/delay.cpp
    audio/elements/effect.cpp
    audio/elements/file_source.cpp
    audio/elements/gain.cpp
    audio/elements/graph.cpp
    audio/elements/graph_class.cpp
    audio/elements/mixer.cpp
    audio/elements/mixer_source.cpp
    audio/elements/playlist.cpp
    audio/elements/queue.cpp
    audio/elements/resampler.cpp
    audio/elements/sine_source.cpp
    audio/elements/splitter.cpp
    audio/elements/stereo_joiner.cpp
    audio/elements/stereo_maker.cpp
    audio/elements/stereo_splitter.cpp
    audio/elements/stream_source.cpp
    audio/elements/zero_source.cpp
    audio/test/main.cpp
)
target_include_directories(audio_test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/audio/test")
target_link_libraries(audio_test BaseLib)
target_link_libraries(audio_test ${CONAN_LIBS})
target_link_libraries(audio_test samplerate)
target_link_libraries(audio_test sndfile)
if (UNIX)
    target_link_libraries(audio_test pulse)
    target_link_libraries(audio_test pthread)
#    target_link_libraries(audio_test openal)
#    target_link_libraries(audio_test SDL2)
# for ALSA backend through sokol
#    target_link_libraries(audio_test asound)
endif()
install(TARGETS audio_test DESTINATION "${CMAKE_CURRENT_LIST_DIR}/audio/test/")

# graphics test application. Uses the graphics APIs to draw stuff.
# needs DETERMINISTIC_RANDOM flag
add_executable(graphics_test
    base/wavefront.cpp
    graphics/wavefront_mesh.cpp
    graphics/test/main.cpp
)
target_include_directories(graphics_test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/test")
target_link_libraries(graphics_test GfxLib)
target_link_libraries(graphics_test BaseLib DataLib)
target_link_libraries(graphics_test ${CONAN_LIBS})
target_link_libraries(graphics_test wdk_system wdk_desktop_gl)
install(TARGETS graphics_test DESTINATION "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")

# main game runner application. The executable will read a
# config.json and create the window/context for the application as
# per the configuration. The game logic will be loaded from a .so or .dll
add_executable(GameMain engine/main/main.cpp)
target_include_directories(GameMain PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_link_libraries(GameMain DataLib BaseLib wdk_system wdk_desktop_gl)
target_link_libraries(GameMain cmake_git_version_tracking)
if (UNIX)
    target_link_libraries(GameMain dl pthread)
endif()
install(TARGETS GameMain DESTINATION "${CMAKE_CURRENT_LIST_DIR}/editor/dist")

# generic game engine library.
add_library(GameEngine SHARED engine/engine.cpp engine/game_dummy.cpp engine/library/library.cpp)
target_include_directories(GameEngine PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")
target_link_libraries(GameEngine PRIVATE GameLib EngineLib GfxLib AudioLib UiLib DataLib BaseLib)
target_link_libraries(GameEngine PRIVATE ${CONAN_LIBS})
target_link_libraries(GameEngine PRIVATE wdk_system)
target_link_libraries(GameEngine PRIVATE Lua)
install(TARGETS GameEngine DESTINATION "${CMAKE_CURRENT_LIST_DIR}/editor/dist")
# hide symbols on linux
if (UNIX)
    target_link_options(GameEngine PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/engine/library/library.txt")
endif()

# test engine
add_library(TestEngine SHARED engine/test/engine.cpp engine/library/library.cpp)
target_include_directories(TestEngine PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/test")
target_link_libraries(TestEngine PRIVATE GameLib EngineLib GfxLib AudioLib UiLib DataLib BaseLib GameLib)
target_link_libraries(TestEngine PRIVATE ${CONAN_LIBS})
install(TARGETS TestEngine GameMain DESTINATION "${CMAKE_CURRENT_LIST_DIR}/engine/test/dist")

# hide symbols on linux
if (UNIX)
    target_link_options(TestEngine PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/engine/library/library.txt")
endif()

# engine perf test app
add_executable(perf-test engine/test/perftest.cpp)
target_include_directories(perf-test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/test")
target_link_libraries(perf-test PRIVATE EngineLib GameLib GfxLib AudioLib UiLib DataLib BaseLib)
target_link_libraries(perf-test PRIVATE ${CONAN_LIBS})
target_link_libraries(perf-test PRIVATE wdk_system wdk_desktop_gl)
target_link_libraries(perf-test PRIVATE Lua)
install(TARGETS perf-test DESTINATION "${CMAKE_CURRENT_LIST_DIR}/engine/test/dist")

# simple standalone executable to play with lua and sol
# for testing c++/lua integration strategies.
add_executable(lua-test tools/test/luatest.cpp)
target_link_libraries(lua-test PRIVATE Lua ${CONAN_LIBS})

add_executable(glm-test tools/test/glmtest.cpp)
target_include_directories(glm-test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/glm")

# 3D/2D isometric projection test app.
add_executable(3d tools/test/3d/main.cpp)
target_link_libraries(3d PRIVATE  wdk_system wdk_desktop_gl GameLib EngineLib GfxLib UiLib DataLib BaseLib ${CONAN_LIBS})
target_include_directories(3d PRIVATE "${CMAKE_CURRENT_LIST_DIR}/tools/test/3d")
target_include_directories(3d PRIVATE "${CMAKE_CURRENT_LIST_DIR}/third_party/glm")
install(TARGETS 3d DESTINATION "${CMAKE_CURRENT_LIST_DIR}/tools/test/3d/dist")

# unit tests
enable_testing()

#data unit tests
add_executable(unit_test_data data/unit_test/unit_test.cpp data/json.cpp)
target_include_directories(unit_test_data PRIVATE "${CMAKE_CURRENT_LIST_DIR}/data/unit_test")
target_link_libraries(unit_test_data PRIVATE BaseLib)
add_test(NAME unit_test_data COMMAND unit_test_data)

#editor unit tests
add_executable(unit_test_imgpack
        editor/app/unit_test/unit_test_image_packing.cpp
        editor/app/packing.cpp
        base/assert.cpp
        graphics/bitmap.cpp
        graphics/bitmap_noise.cpp
        graphics/pixel.cpp
        third_party/stb/stb_image.c
        third_party/stb/stb_image_write.c)
target_include_directories(unit_test_imgpack   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/editor/app/unit_test")
add_test(NAME unit_test_imgpack   COMMAND unit_test_imgpack)

add_executable(unit_test_tree      game/unit_test/unit_test_tree.cpp)
add_executable(unit_test_anim      game/unit_test/unit_test_animation.cpp)
add_executable(unit_test_entity    game/unit_test/unit_test_entity.cpp)
add_executable(unit_test_scene     game/unit_test/unit_test_scene.cpp)
add_executable(unit_test_scriptvar game/unit_test/unit_test_scriptvar.cpp)
add_executable(unit_test_tilemap   game/unit_test/unit_test_tilemap.cpp)

# engine tests
add_executable(unit_test_settings engine/unit_test/unit_test_settings.cpp)
add_executable(unit_test_c4       engine/unit_test/unit_test_c4.cpp)
add_executable(unit_test_lua      engine/unit_test/unit_test_lua.cpp)
add_executable(unit_test_renderer engine/unit_test/unit_test_renderer.cpp)
add_executable(unit_test_ui       engine/unit_test/unit_test_ui.cpp)
if (MSVC)
    target_compile_options(unit_test_lua PRIVATE /bigobj)
endif()
target_link_libraries(unit_test_tilemap   GameLib DataLib BaseLib)
target_link_libraries(unit_test_scriptvar GameLib DataLib BaseLib)
target_link_libraries(unit_test_entity    GameLib DataLib BaseLib)
target_link_libraries(unit_test_scene     GameLib DataLib BaseLib)
target_link_libraries(unit_test_anim      GameLib DataLib BaseLib ${CONAN_LIBS})
target_link_libraries(unit_test_tree      GameLib DataLib BaseLib)
target_link_libraries(unit_test_lua       EngineLib GameLib GfxLib DataLib UiLib AudioLib BaseLib wdk_system Lua ${CONAN_LIBS})
target_link_libraries(unit_test_settings  EngineLib DataLib BaseLib UiLib)
target_link_libraries(unit_test_c4        EngineLib GameLib GfxLib DataLib UiLib AudioLib BaseLib wdk_system Lua ${CONAN_LIBS})
target_include_directories(unit_test_c4   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/unit_test")
target_compile_definitions(unit_test_c4   PRIVATE SCRIPT_EXAMPLES_DIR="${CMAKE_CURRENT_LIST_DIR}/script/examples")
add_test(NAME unit_test_c4        COMMAND unit_test_c4)
target_link_libraries(unit_test_renderer  EngineLib GameLib GfxLib DataLib BaseLib UiLib wdk_system wdk_desktop_gl ${CONAN_LIBS})
target_link_libraries(unit_test_ui        EngineLib GameLib GfxLib DataLib BaseLib UiLib wdk_system wdk_desktop_gl ${CONAN_LIBS})

target_include_directories(unit_test_tilemap   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/game/unit_test")
target_include_directories(unit_test_scriptvar PRIVATE "${CMAKE_CURRENT_LIST_DIR}/game/unit_test")
target_include_directories(unit_test_tree      PRIVATE "${CMAKE_CURRENT_LIST_DIR}/game/unit_test")
target_include_directories(unit_test_anim      PRIVATE "${CMAKE_CURRENT_LIST_DIR}/game/unit_test")
target_include_directories(unit_test_entity    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/game/unit_test")
target_include_directories(unit_test_scene     PRIVATE "${CMAKE_CURRENT_LIST_DIR}/game/unit_test")
target_include_directories(unit_test_settings  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/unit_test")
target_include_directories(unit_test_lua       PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/unit_test")
target_include_directories(unit_test_renderer  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/unit_test")
target_include_directories(unit_test_ui        PRIVATE "${CMAKE_CURRENT_LIST_DIR}/engine/unit_test")
# script (C4) tests and benchmark
add_executable(unit_test_script script/unit_test/unit_test_vm.cpp)
target_link_libraries(unit_test_script ScriptLib BaseLib)
target_include_directories(unit_test_script PRIVATE "${CMAKE_CURRENT_LIST_DIR}/script/unit_test")
add_test(NAME unit_test_script COMMAND unit_test_script)

add_executable(unit_test_script_parser script/unit_test/unit_test_parser.cpp)
target_link_libraries(unit_test_script_parser ScriptLib BaseLib)
target_include_directories(unit_test_script_parser PRIVATE "${CMAKE_CURRENT_LIST_DIR}/script/unit_test")
target_compile_definitions(unit_test_script_parser PRIVATE SCRIPT_EXAMPLES_DIR="${CMAKE_CURRENT_LIST_DIR}/script/examples")
add_test(NAME unit_test_script_parser COMMAND unit_test_script_parser)

add_executable(unit_test_script_compiler script/unit_test/unit_test_compiler.cpp)
target_link_libraries(unit_test_script_compiler ScriptLib BaseLib)
target_include_directories(unit_test_script_compiler PRIVATE "${CMAKE_CURRENT_LIST_DIR}/script/unit_test")
target_compile_definitions(unit_test_script_compiler PRIVATE SCRIPT_EXAMPLES_DIR="${CMAKE_CURRENT_LIST_DIR}/script/examples")
add_test(NAME unit_test_script_compiler COMMAND unit_test_script_compiler)

add_executable(bench_script script/bench/bench_script.cpp)
target_link_libraries(bench_script ScriptLib BaseLib Lua)
target_include_directories(bench_script PRIVATE "${CMAKE_CURRENT_LIST_DIR}/config")

add_test(NAME unit_test_tree      COMMAND unit_test_tree)
add_test(NAME unit_test_anim      COMMAND unit_test_anim)
add_test(NAME unit_test_settings  COMMAND unit_test_settings)
add_test(NAME unit_test_entity    COMMAND unit_test_entity)
add_test(NAME unit_test_scene     COMMAND unit_test_scene)
add_test(NAME unit_test_lua       COMMAND unit_test_lua)
add_test(NAME unit_test_rend      COMMAND unit_test_renderer)
add_test(NAME unit_test_ui        COMMAND unit_test_renderer)
add_test(NAME unit_test_scriptvar COMMAND unit_test_scriptvar)
add_test(NAME unit_test_tilemap   COMMAND unit_test_tilemap)

#UI kit tests
add_executable(unit_test_uikit
        uikit/unit_test/unit_test.cpp
        uikit/animation.cpp
        uikit/widget.cpp
        uikit/window.cpp)
target_include_directories(unit_test_uikit PRIVATE "${CMAKE_CURRENT_LIST_DIR}/uikit/unit_test")
target_link_libraries(unit_test_uikit DataLib BaseLib)
add_test(NAME unit_test_uikit COMMAND unit_test_uikit)

# audio tests
add_executable(unit_test_audio
        audio/unit_test/unit_test.cpp
        audio/sndfile.cpp
        audio/loader.cpp
        audio/format.cpp
        audio/pulseaudio.cpp
        audio/openal.cpp
        audio/waveout.cpp
        audio/sdl.cpp
        audio/sokol.cpp
        audio/player.cpp
        audio/thread_proxy_source.cpp)
target_include_directories(unit_test_audio PRIVATE "${CMAKE_CURRENT_LIST_DIR}/audio/test")
target_link_libraries(unit_test_audio BaseLib)
target_link_libraries(unit_test_audio sndfile)
if (UNIX)
    target_link_libraries(unit_test_audio pulse)
    target_link_libraries(unit_test_audio pthread)
#    target_link_libraries(unit_test_audio openal)
#    target_link_libraries(unit_test_audio SDL2)
# for ALSA backend through sokol
#    target_link_libraries(unit_test_audio asound)
endif()
add_executable(unit_test_audio_graph
        audio/unit_test/unit_test_graph.cpp
        audio/loader.cpp
        audio/mpg123.cpp
        audio/sndfile.cpp
        audio/element.cpp
        audio/audio_graph_source.cpp
        audio/elements/delay.cpp
        audio/elements/effect.cpp
        audio/elements/file_source.cpp
        audio/elements/gain.cpp
        audio/elements/graph.cpp
        audio/elements/graph_class.cpp
        audio/elements/mixer.cpp
        audio/elements/mixer_source.cpp
        audio/elements/playlist.cpp
        audio/elements/queue.cpp
        audio/elements/resampler.cpp
        audio/elements/sine_source.cpp
        audio/elements/splitter.cpp
        audio/elements/stereo_joiner.cpp
        audio/elements/stereo_maker.cpp
        audio/elements/stereo_splitter.cpp
        audio/elements/stream_source.cpp
        audio/elements/zero_source.cpp
        audio/format.cpp)
target_include_directories(unit_test_audio_graph PRIVATE "${CMAKE_CURRENT_LIST_DIR}/audio/test")
target_link_libraries(unit_test_audio_graph DataLib BaseLib samplerate sndfile ${CONAN_LIBS})

add_test(NAME unit_test_audio COMMAND unit_test_audio --disable-perf-test)
add_test(NAME unit_test_audio_graph COMMAND unit_test_audio_graph)

# base tests
add_executable(unit_test_thread  base/unit_test/unit_test_thread.cpp
        base/format.cpp
        base/assert.cpp
        base/logging.cpp
        base/trace.cpp
        base/threadpool.cpp
        base/memory.cpp
        base/utility.cpp)
add_executable(unit_test_grid    base/unit_test/unit_test_grid.cpp base/format.cpp)
add_executable(unit_test_mem     base/unit_test/unit_test_memory.cpp base/format.cpp)
add_executable(unit_test_math    base/unit_test/unit_test_math.cpp)
add_executable(unit_test_cmdline base/unit_test/unit_test_cmdline.cpp)
add_executable(unit_test_logging base/unit_test/unit_test_log.cpp)
add_executable(unit_test_base    base/unit_test/unit_test.cpp base/logging.cpp base/format.cpp)
add_executable(unit_test_scanf   base/unit_test/unit_test_scanf.cpp base/assert.cpp)
add_executable(unit_test_obj     base/unit_test/unit_test_wavefront.cpp base/wavefront.cpp base/assert.cpp)
target_include_directories(unit_test_thread  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_grid    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_mem     PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_base    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_logging PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_cmdline PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_scanf   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_obj     PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test/")
target_include_directories(unit_test_math    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/base/unit_test")
if (UNIX)
   target_link_libraries(unit_test_logging PRIVATE pthread)
endif()
add_test(NAME unit_test_thread  COMMAND unit_test_thread)
add_test(NAME unit_test_base    COMMAND unit_test_base)
add_test(NAME unit_test_grid    COMMAND unit_test_grid)
add_test(NAME unit_test_mem     COMMAND unit_test_mem)
add_test(NAME unit_test_math    COMMAND unit_test_math)
add_test(NAME unit_test_cmdline COMMAND unit_test_cmdline)
add_test(NAME unit_test_logging COMMAND unit_test_logging)
add_test(NAME unit_test_scanf   COMMAND unit_test_scanf)
add_test(NAME unit_test_obj     COMMAND unit_test_obj)

# gfx tests
add_executable(unit_test_bitmap   graphics/unit_test/unit_test_bitmap.cpp)
add_executable(unit_test_image    graphics/unit_test/unit_test_image.cpp)
add_executable(unit_test_graphics graphics/unit_test/unit_test.cpp)
add_executable(unit_test_device   graphics/unit_test/unit_test_device.cpp)
add_executable(unit_test_material graphics/unit_test/unit_test_material.cpp)
add_executable(unit_test_drawable graphics/unit_test/unit_test_drawable.cpp)
add_executable(unit_test_drawing  graphics/unit_test/unit_test_drawing.cpp)
add_executable(unit_test_shader   graphics/unit_test/unit_test_shader.cpp)

target_link_libraries(unit_test_image    GfxLib DataLib BaseLib)
target_link_libraries(unit_test_graphics GfxLib DataLib BaseLib)
target_link_libraries(unit_test_device   GfxLib DataLib BaseLib wdk_system wdk_desktop_gl ${CONAN_LIBS})
target_link_libraries(unit_test_material GfxLib DataLib BaseLib ${CONAN_LIBS})
target_link_libraries(unit_test_drawable GfxLib DataLib BaseLib ${CONAN_LIBS})
target_link_libraries(unit_test_bitmap   GfxLib DataLib BaseLib)
target_link_libraries(unit_test_drawing  GfxLib DataLib BaseLib ${CONAN_LIBS})
target_link_libraries(unit_test_shader   GfxLib DataLib BaseLib)

add_test(NAME unit_test_drawable COMMAND unit_test_drawable)
add_test(NAME unit_test_drawing  COMMAND unit_test_drawing)
add_test(NAME unit_test_material COMMAND unit_test_material)
add_test(NAME unit_test_bitmap   COMMAND unit_test_bitmap)
add_test(NAME unit_test_image    COMMAND unit_test_image)
add_test(NAME unit_test_graphics COMMAND unit_test_graphics)
add_test(NAME unit_test_shader   COMMAND unit_test_shader)
add_test(NAME unit_test_device_es2 COMMAND unit_test_device)
add_test(NAME unit_test_device_es3 COMMAND unit_test_device --es3)
target_include_directories(unit_test_bitmap   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_image    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_graphics PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_device   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_material PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_drawing  PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_drawable PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")
target_include_directories(unit_test_shader   PRIVATE "${CMAKE_CURRENT_LIST_DIR}/graphics/unit_test")

add_test(NAME gfx_test_es2_msaa0  COMMAND graphics_test --test          --no-user WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")
add_test(NAME gfx_test_es2_msaa4  COMMAND graphics_test --test --msaa4  --no-user WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")
add_test(NAME gfx_test_es2_msaa8  COMMAND graphics_test --test --msaa8  --no-user WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")
#add_test(NAME gfx_test_es2_msaa16 COMMAND graphics_test --test --msaa16 --no-user WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")

add_test(NAME gfx_test_es3_msaa0  COMMAND graphics_test --test          --no-user --es3 WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")
add_test(NAME gfx_test_es3_msaa4  COMMAND graphics_test --test --msaa4  --no-user --es3 WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")
add_test(NAME gfx_test_es3_msaa8  COMMAND graphics_test --test --msaa8  --no-user --es3 WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")
#add_test(NAME gfx_test_es3_msaa16 COMMAND graphics_test --test --msaa16 --no-user --es3 WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/graphics/test/dist")

add_test(NAME audio_test_loop_mp3  COMMAND audio_test --loops 4 --file MP3/Alarm_Loop_00.mp3 WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/audio/test")
add_test(NAME audio_test_loop_ogg  COMMAND audio_test --loops 4 --file OGG/Alarm_Loop_00.ogg WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/audio/test")
add_test(NAME audio_test_loop_wav  COMMAND audio_test --loops 4 --file WAV/Alarm_Loop_00.wav WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/audio/test")
