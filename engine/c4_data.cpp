// Copyright (C) 2020-2026 Sami Väisänen
// Copyright (C) 2020-2026 Ensisoft http://www.ensisoft.com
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

#include "warnpush.h"
#  include <glm/glm.hpp>
#include "warnpop.h"

#include <iterator>
#include <memory>
#include <string>
#include <tuple>

#include "base/color4f.h"
#include "base/logging.h"
#include "base/types.h"
#include "base/utility.h"
#include "data/io.h"
#include "data/json.h"
#include "data/reader.h"
#include "data/writer.h"
#include "engine/c4_glue.h"
#include "script/native.h"

// The data library of the engine for the C4 scripts, the counterpart of lua_data.cpp.
//
// The C++ JsonObject is a reader and a writer at the same time. The scripts have three classes that are not related:
// Reader, Writer and JsonObject. The conversion is done here: JsonObject:AsReader() and JsonObject:AsWriter() give the
// object as the interface that is wanted. Reader and Writer are scoped (valid only in the function that got them, a script
// cannot keep one in a variable), the JsonObject is the one that the script owns and keeps. There is only one kind of data
// object (JSON), so there is no ReadFile or CreateWriter: a script makes a JsonObject (data.NewJsonObject()) and parses
// into it (ParseString, ReadFile) or writes to it.
//
// The names of the values are strings of the script (the C++ has const char*, that the binder doesn't take).
namespace engine {
namespace {

// --- Reader ---
// (the functions are templates of the object, they are bound for the Reader and for the JsonObject, that has the
// whole API of the reader and the writer too for convenience. The object is the Reader or the JsonObject.)
template<typename Object, typename T>
std::tuple<bool, T> ReaderRead(const Object& object, const std::string& name)
{ return static_cast<const data::Reader&>(object).template Read<T>(name.c_str()); }

// the value or the default that the script gave, the first value tells which
template<typename Object, typename T>
std::tuple<bool, T> ReaderReadDefault(const Object& object, const std::string& name, const T& value)
{ return static_cast<const data::Reader&>(object).template Read<T>(name.c_str(), value); }

template<typename Object>
bool ReaderHasChunk(const Object& object, const std::string& name)
{ return static_cast<const data::Reader&>(object).HasChunk(name.c_str()); }
template<typename Object>
bool ReaderIsEmpty(const Object& object)
{ return static_cast<const data::Reader&>(object).IsEmpty(); }
template<typename Object>
unsigned ReaderGetNumChunks(const Object& object, const std::string& name)
{ return static_cast<const data::Reader&>(object).GetNumChunks(name.c_str()); }

// HasValue is in both interfaces (the reader and the writer say the same)
template<typename Object>
bool HasValue(const Object& object, const std::string& name)
{ return static_cast<const data::Reader&>(object).HasValue(name.c_str()); }
bool WriterHasValue(const data::Writer& writer, const std::string& name)
{ return writer.HasValue(name.c_str()); }

// The chunk of the reader. It is a JsonObject (the only data object there is) that the script owns: the
// script converts it with AsReader() to read it.
template<typename Object>
std::unique_ptr<data::JsonObject> ReaderGetReadChunk(const Object& object, const std::string& name, unsigned index)
{
    const auto& reader = static_cast<const data::Reader&>(object);
    if (index >= reader.GetNumChunks(name.c_str()))
        script::RaiseError("GetReadChunk: the chunk index " + std::to_string(index) + " is out of range");
    auto chunk = reader.GetReadChunk(name.c_str(), index);
    auto* json = dynamic_cast<data::JsonObject*>(chunk.get());
    if (!json)
        return nullptr;
    chunk.release();
    return std::unique_ptr<data::JsonObject>(json);
}

// --- Writer ---
template<typename Object, typename T>
void WriterWrite(Object& object, const std::string& name, const T& value)
{ static_cast<data::Writer&>(object).Write(name.c_str(), value); }

template<typename Object>
std::unique_ptr<data::JsonObject> WriterNewWriteChunk(const Object& object)
{
    auto chunk = static_cast<const data::Writer&>(object).NewWriteChunk();
    auto* json = dynamic_cast<data::JsonObject*>(chunk.get());
    if (!json)
        return nullptr;
    chunk.release();
    return std::unique_ptr<data::JsonObject>(json);
}
// (the chunk is a writer, or a JsonObject that is the chunk)
template<typename Object, typename Chunk>
void WriterAppendChunk(Object& object, const std::string& name, const Chunk& chunk)
{ static_cast<data::Writer&>(object).AppendChunk(name.c_str(), static_cast<const data::Writer&>(chunk)); }

// the file, the object is a writer or a JsonObject
template<typename Object>
std::tuple<bool, std::string> DataWriteFile(const Object& object, const std::string& file)
{ return data::WriteFile(static_cast<const data::Writer&>(object), file); }

// --- JsonObject ---
script::scoped_ptr<data::Reader> JsonAsReader(data::JsonObject& json)
{ return static_cast<data::Reader*>(&json); }
script::scoped_ptr<data::Writer> JsonAsWriter(data::JsonObject& json)
{ return static_cast<data::Writer*>(&json); }

// The text is parsed into the object, true when it was JSON. The text of the error is logged (a script can
// get the text wrong, that is content, it is not an error of the script).
bool JsonParseString(data::JsonObject& json, const std::string& text)
{
    const auto [ok, error] = json.ParseString(text);
    if (!ok)
        ERROR("JsonObject.ParseString failed. [error='%1']", error);
    return ok;
}
bool ReadJsonInto(data::JsonObject& json, const std::string& file, const char* who)
{
    auto io = base::OpenBinaryInputStream(file);
    if (!io.is_open())
    {
        ERROR("%1 failed to open a file. [file='%2']", who, file);
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(io)), std::istreambuf_iterator<char>());
    const auto [ok, error] = json.ParseString(text);
    if (!ok)
        ERROR("%1 failed. [file='%2', error='%3']", who, file, error);
    return ok;
}
bool JsonReadFile(data::JsonObject& json, const std::string& file)
{ return ReadJsonInto(json, file, "JsonObject.ReadFile"); }

// The object is written to the file, true when it was. The text of the error is logged.
bool JsonWriteFile(const data::JsonObject& json, const std::string& file)
{
    const auto [ok, error] = data::WriteFile(json, file);
    if (!ok)
        ERROR("JsonObject.WriteFile failed. [file='%1', error='%2']", file, error);
    return ok;
}
std::string JsonToString(const data::JsonObject& json)
{ return json.ToString(); }

std::unique_ptr<data::JsonObject> DataNewJsonObject()
{ return std::make_unique<data::JsonObject>(); }

// A new object from the file, or nil when the file cannot be read or is not JSON (the error is logged). Lua gives the
// text of the error as a second value, a tuple cannot have an owned object yet.
std::unique_ptr<data::JsonObject> DataReadJsonFile(const std::string& file)
{
    auto json = std::make_unique<data::JsonObject>();
    if (!ReadJsonInto(*json, file, "data.ReadJsonFile"))
        return nullptr;
    return json;
}

// A new object from the text, or nil when the text is not JSON (the error is logged). Lua gives the text of the error
// as a second value, a tuple cannot have an owned object yet.
std::unique_ptr<data::JsonObject> DataParseJsonString(const std::string& text)
{
    auto json = std::make_unique<data::JsonObject>();
    const auto [ok, error] = json->ParseString(text);
    if (!ok)
    {
        ERROR("data.ParseJsonString failed. [error='%1']", error);
        return nullptr;
    }
    return json;
}

template<typename Object>
void BindReaderApi(script::Registry& registry, const std::string& cls)
{
    const auto name = [&](const char* method) { return cls + "." + method; };
    registry.BindMethod<&ReaderRead<Object, float>>(name("ReadFloat"));
    registry.BindMethod<&ReaderRead<Object, int>>(name("ReadInt"));
    registry.BindMethod<&ReaderRead<Object, bool>>(name("ReadBool"));
    registry.BindMethod<&ReaderRead<Object, std::string>>(name("ReadString"));
    registry.BindMethod<&ReaderRead<Object, glm::vec2>>(name("ReadVec2"));
    registry.BindMethod<&ReaderRead<Object, glm::vec3>>(name("ReadVec3"));
    registry.BindMethod<&ReaderRead<Object, glm::vec4>>(name("ReadVec4"));
    registry.BindMethod<&ReaderRead<Object, base::FRect>>(name("ReadFRect"));
    registry.BindMethod<&ReaderRead<Object, base::FPoint>>(name("ReadFPoint"));
    registry.BindMethod<&ReaderRead<Object, base::FSize>>(name("ReadFSize"));
    registry.BindMethod<&ReaderRead<Object, base::Color4f>>(name("ReadColor4f"));
    // Read(name, default): the type of the default selects the type of the value
    registry.BindMethod<&ReaderReadDefault<Object, float>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, int>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, bool>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, std::string>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, glm::vec2>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, glm::vec3>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, glm::vec4>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, base::FRect>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, base::FPoint>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, base::FSize>>(name("Read"));
    registry.BindMethod<&ReaderReadDefault<Object, base::Color4f>>(name("Read"));
    registry.BindMethod<&ReaderHasChunk<Object>>(name("HasChunk"));
    registry.BindMethod<&ReaderIsEmpty<Object>>(name("IsEmpty"));
    registry.BindMethod<&ReaderGetNumChunks<Object>>(name("GetNumChunks"));
    registry.BindMethod<&ReaderGetReadChunk<Object>>(name("GetReadChunk"));
}

template<typename Object>
void BindWriterApi(script::Registry& registry, const std::string& cls)
{
    const auto name = [&](const char* method) { return cls + "." + method; };
    registry.BindMethod<&WriterWrite<Object, int>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, float>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, bool>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, std::string>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, glm::vec2>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, glm::vec3>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, glm::vec4>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, base::FRect>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, base::FPoint>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, base::FSize>>(name("Write"));
    registry.BindMethod<&WriterWrite<Object, base::Color4f>>(name("Write"));
    registry.BindMethod<&WriterNewWriteChunk<Object>>(name("NewWriteChunk"));
    registry.BindMethod<&WriterAppendChunk<Object, data::Writer>>(name("AppendChunk"));
}

} // namespace

void BindC4Data(script::Registry& registry)
{
    using script::Usage;

    // The API of the reader and of the writer. It is bound on the Reader and the Writer and then again on the JsonObject
    // (that is both of them) so that the script doesn't have to convert it for every call: json:ReadInt('x').
    registry.BindClass<data::Reader>("Reader", Usage::Ref | Usage::Scoped);
    registry.BindClass<data::Writer>("Writer", Usage::Ref | Usage::Scoped);
    registry.BindClass<data::JsonObject>("JsonObject", Usage::Ref);
    BindReaderApi<data::Reader>(registry, "Reader");
    BindReaderApi<data::JsonObject>(registry, "JsonObject");
    BindWriterApi<data::Writer>(registry, "Writer");
    BindWriterApi<data::JsonObject>(registry, "JsonObject");
    // HasValue is the same in the reader and the writer, so the JsonObject has one
    registry.BindMethod<&WriterHasValue>("Writer.HasValue");
    registry.BindMethod<&HasValue<data::Reader>>("Reader.HasValue");
    registry.BindMethod<&HasValue<data::JsonObject>>("JsonObject.HasValue");
    // a chunk of a JsonObject can be appended as the object that it is
    registry.BindMethod<&WriterAppendChunk<data::JsonObject, data::JsonObject>>("JsonObject.AppendChunk");

    // --- JsonObject ---
    registry.BindMethod<&JsonAsReader>("JsonObject.AsReader");
    registry.BindMethod<&JsonAsWriter>("JsonObject.AsWriter");
    registry.BindMethod<&JsonParseString>("JsonObject.ParseString");
    registry.BindMethod<&JsonReadFile>("JsonObject.ReadFile");
    registry.BindMethod<&JsonWriteFile>("JsonObject.WriteFile");
    registry.BindMethod<&JsonToString>("JsonObject.ToString");

    // --- the library ---
    registry.BindFunction<&DataNewJsonObject>("data", "NewJsonObject");
    // JsonObjectRef json = data.ParseJsonString('{ "a": 1 }'), nil when the text is not JSON
    registry.BindFunction<&DataParseJsonString>("data", "ParseJsonString");
    // JsonObjectRef json = data.ReadJsonFile('a.json'), nil when the file cannot be read or is not JSON
    registry.BindFunction<&DataReadJsonFile>("data", "ReadJsonFile");
    // bool ok, string error = data.WriteFile(json:AsWriter(), 'file.json')
    registry.BindFunction<&DataWriteFile<data::Writer>>("data", "WriteFile");
    // (the JsonObject is a writer, data.WriteFile(json, 'a.json') works too)
    registry.BindFunction<&DataWriteFile<data::JsonObject>>("data", "WriteFile");
}

} // namespace engine
