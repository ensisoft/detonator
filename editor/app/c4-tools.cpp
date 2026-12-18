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
#  include <QString>
#  include <tree_sitter/api.h>
#include "warnpop.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_set>

#include "base/assert.h"
#include "base/utility.h"
#include "editor/app/utility.h"
#include "editor/app/c4-tools.h"

extern "C" TSLanguage* tree_sitter_c4();

namespace {

TSPoint PointFromOffset(const QByteArray& buffer, uint32_t start_offset, uint32_t end_offset)
{
    ASSERT(start_offset <= end_offset);
    ASSERT(end_offset <= (uint32_t)buffer.size());

    TSPoint point = {0, 0};
    for (uint32_t i=start_offset; i<end_offset; ++i)
    {
        if (buffer[i] == '\n') {
            point.row++;
            point.column = 0;
        } else {
            point.column++;
        }
    }
    return point;
}

TSPoint AddPoints(const TSPoint& lhs, const TSPoint& rhs)
{
    TSPoint ret;
    ret.column = lhs.column + rhs.column;
    ret.row    = lhs.row + rhs.row;
    return ret;
}

// The query for the syntax highlighting. The name of a capture is the kind of the
// highlight (see GetSyntaxType below). Every token should be captured once.
// The tree of a script can be printed with the tree-sitter command line tool
// (script/tree-sitter-c4/README.md) and the node and field names are in grammar.js.
const char* kSyntaxQuery = R"foo(
(comment) @comment

[
  "function" "end" "export" "include" "import" "as" "return" "struct"
  "if" "elseif" "else" "then"
  "while" "for" "in" "do"
  "and" "or" "not"
] @keyword

(break_statement) @keyword
(continue_statement) @keyword

;; the types: int, float, vec2, ... the containers, array<int, 4> vector<int> dict<string, int>,
;; and the types of the host, Entity, Entity.Flags ...
(builtin_type) @builtin
["array" "vector" "dict"] @builtin
(type_name) @builtin

[
  (nil)
  (true)
  (false)
  (number)
  (string)
] @literal

(function_declaration
  name: (identifier) @function_body)

;; MyFunction(), math.max(a, b), object:Method()
(function_call
  name: (identifier) @function_call)

(function_call
  name: (dot_index_expression
          field: (identifier) @function_call))

(function_call
  name: (method_index_expression
          method: (identifier) @method_call))

;; table.field. This is also a match for the name of a function in math.max()
;; that has a function_call capture so those are dropped when the matches are processed.
(dot_index_expression
  field: (identifier) @property)

;; the names in a struct and in a literal: struct S float x end, { x = 1.0 }
(struct_field
  name: (identifier) @property)
(field_initializer
  name: (identifier) @property)

;; (the dot of a type name, Entity.Flags, is a part of the type and is not captured again)
[ ";" ":" "," ] @punctuation
(dot_index_expression "." @punctuation)

[ "(" ")" "[" "]" "{" "}" ] @bracket

[
  "=" "+=" "-=" "*=" "/="
  "+" "-" "*" "/" "%" ".."
  "==" "~=" "<" "<=" ">" ">="
  "&" "|" "~" "<<" ">>"
] @operator
)foo";

const char* kSymbolQuery = R"foo(
(variable_declaration name: (identifier) @variable)
(parameter name: (identifier) @variable)
(for_statement name: (identifier) @variable)
(for_in_statement name: (identifier) @variable)
(for_in_statement value_name: (identifier) @variable)
(function_declaration name: (identifier) @function)
)foo";

TSQuery* MakeQuery(const char* source)
{
    uint32_t error_offset = 0;
    TSQueryError error_type = TSQueryErrorNone;
    TSQuery* query = ts_query_new(tree_sitter_c4(), source, strlen(source), &error_offset, &error_type);
    // for debugging/unit tests
    if (query == nullptr)
    {
        printf("C4 query error. [offset=%u, type=%d]\n", error_offset, (int)error_type);
        printf("error = %s\n", source + error_offset);
    }
    // A bad query is a bug in the query.
    ASSERT(query);
    return query;
}

std::string CaptureName(const TSQuery* query, uint32_t id)
{
    uint32_t length = 0;
    const char* name = ts_query_capture_name_for_id(query, id, &length);
    return std::string(name, length);
}

app::CodeKeyword GetSyntaxType(const std::string& capture)
{
    using K = app::CodeKeyword;
    if (capture == "keyword")       return K::Keyword;
    if (capture == "comment")       return K::Comment;
    if (capture == "builtin")       return K::BuiltIn;
    if (capture == "literal")       return K::Literal;
    if (capture == "function_body") return K::FunctionBody;
    if (capture == "function_call") return K::FunctionCall;
    if (capture == "method_call")   return K::MethodCall;
    if (capture == "property")      return K::Property;
    if (capture == "punctuation")   return K::Punctuation;
    if (capture == "bracket")       return K::Bracket;
    if (capture == "operator")      return K::Operator;
    BUG("Missing capture name.");
    return K::Other;
}

// True if the identifier is the field in a function call such as math.max(1, 2).
bool IsFunctionCallField(const TSNode& field)
{
    const TSNode index = ts_node_parent(field);
    if (ts_node_is_null(index))
        return false;
    const TSNode call = ts_node_parent(index);
    if (ts_node_is_null(call) || std::strcmp(ts_node_type(call), "function_call") != 0)
        return false;
    const TSNode name = ts_node_child_by_field_name(call, "name", 4);
    return ts_node_eq(name, index);
}

} // namespace

namespace app {

C4Parser::C4Parser()
{
    mParser = ts_parser_new();
    ts_parser_set_language(mParser, tree_sitter_c4());
}

C4Parser::~C4Parser()
{
    if (mTree)
        ts_tree_delete(mTree);
    if (mSyntaxQuery)
        ts_query_delete(mSyntaxQuery);
    if (mSymbolQuery)
        ts_query_delete(mSymbolQuery);
    if (mParser)
        ts_parser_delete(mParser);
}

const C4Parser::SyntaxBlock* C4Parser::FindBlock(uint32_t position) const noexcept
{
    // find first highlight with starting position equal or greater than position
    auto it = std::lower_bound(mBlocks.begin(), mBlocks.end(), position,
        [](const auto& block, uint32_t position) {
            return block.start < position;
        });
    if (it == mBlocks.end())
        return nullptr;

    if (it->start == position)
        return &(*it);

    while (it != mBlocks.begin())
    {
        const auto& hilight = *it;
        if (position >= hilight.start && position <= hilight.start + hilight.length)
            return &hilight;
        --it;
    }
    return nullptr;
}

C4Parser::BlockList C4Parser::FindBlocks(uint32_t position, uint32_t text_length) const noexcept
{
    // find first code block with start position greater than or equal to the
    // text position.
    auto it = std::lower_bound(mBlocks.begin(), mBlocks.end(), position,
        [](const auto& block, uint32_t start) {
            return block.start < start;
        });

    BlockList ret;

    // fetch blocks until block is beyond the current text range.
    for (; it != mBlocks.end(); ++it)
    {
        if (it->start >= position + text_length)
            break;
        ret.push_back(*it);
    }
    return ret;
}

void C4Parser::ClearParseState()
{
    mBlocks.clear();
    mSymbols.clear();
    if (mTree)
        ts_tree_delete(mTree);

    mTree = nullptr;
}

bool C4Parser::ParseSource(const QString& source)
{
    if (source.isEmpty())
        return false;

    ts_parser_reset(mParser);

    struct BufferReader {
        static const char* read(void* payload, uint32_t byte_index, TSPoint position, uint32_t* bytes_read)
        {
            auto* buffer = static_cast<QByteArray*>(payload);
            if (byte_index >= (uint32_t)buffer->size())
            {
                *bytes_read = 0;
                return "";
            }
            *bytes_read = buffer->size() - byte_index;
            return buffer->constData() + byte_index;
        }
    };

    // The tree-sitter offsets are offsets into the UTF8 buffer, see the LuaParser for the
    // problems with this. Text that is not ASCII isn't mapped to the QString positions.
    QByteArray buffer = source.toUtf8();

    TSInput input;
    input.encoding = TSInputEncodingUTF8;
    input.payload  = &buffer;
    input.read     = &BufferReader::read;
    input.decode   = nullptr;
    auto* tree = ts_parser_parse(mParser, mTree, input);
    if (tree == nullptr)
        return false;

    QuerySyntax(buffer, tree);
    QuerySymbols(buffer, tree);
    FindBuiltins(buffer);

    if (mTree)
        ts_tree_delete(mTree);
    mTree = tree;
    return true;
}

void C4Parser::EditSource(const Edit& edit)
{
    // the source must have been parsed already.
    ASSERT(mTree);

    ASSERT((edit.characters_added != 0 && edit.characters_removed == 0) ||
           (edit.characters_added == 0 && edit.characters_removed != 0));
    ASSERT(edit.position <= (uint32_t)edit.new_source->size());
    ASSERT(edit.position <= (uint32_t)edit.old_source->size());

    const QByteArray old_buffer = edit.old_source->toUtf8();
    const QByteArray new_buffer = edit.new_source->toUtf8();

    // starting point of the edit in rows and columns
    const TSPoint start_point = PointFromOffset(old_buffer, 0, edit.position);

    TSInputEdit ts_edit;
    ts_edit.start_byte   = edit.position;
    ts_edit.old_end_byte = edit.position + edit.characters_removed;
    ts_edit.new_end_byte = edit.position + edit.characters_added;
    ts_edit.start_point  = start_point;
    // the end points are found from the old and the new copy of the buffer data since
    // there's no Qt way of getting the change from the underlying document.
    ts_edit.old_end_point = AddPoints(start_point, PointFromOffset(old_buffer, ts_edit.start_byte, ts_edit.old_end_byte));
    ts_edit.new_end_point = AddPoints(start_point, PointFromOffset(new_buffer, ts_edit.start_byte, ts_edit.new_end_byte));

    ts_tree_edit(mTree, &ts_edit);
}

void C4Parser::QuerySyntax(const QByteArray& source, TSTree* ast)
{
    if (!mSyntaxQuery)
        mSyntaxQuery = MakeQuery(kSyntaxQuery);

    mBlocks.clear();

    TSNode root = ts_tree_root_node(ast);
    TSQueryCursor* cursor = ts_query_cursor_new();
    ts_query_cursor_exec(cursor, mSyntaxQuery, root);

    TSQueryMatch match;
    uint32_t capture_index = 0;
    while (ts_query_cursor_next_capture(cursor, &match, &capture_index))
    {
        const TSQueryCapture& capture = match.captures[capture_index];
        const auto type = GetSyntaxType(CaptureName(mSyntaxQuery, capture.index));
        if (type == CodeKeyword::Property && IsFunctionCallField(capture.node))
            continue;

        const auto start = ts_node_start_byte(capture.node);
        const auto end   = ts_node_end_byte(capture.node);

        SyntaxBlock block;
        block.type   = type;
        block.start  = start;
        block.length = end - start;

        // lower bound returns an iterator pointing to a first value in the range
        // such that the contained value is equal or greater than searched value
        // or end() when no such value is found.
        auto it = std::lower_bound(mBlocks.begin(), mBlocks.end(), start,
            [](const SyntaxBlock& other, uint32_t start) {
                return other.start < start;
            });
        mBlocks.insert(it, block);
    }

    ts_query_cursor_delete(cursor);
}

void C4Parser::QuerySymbols(const QByteArray& source, TSTree* ast)
{
    if (!mSymbolQuery)
        mSymbolQuery = MakeQuery(kSymbolQuery);

    mSymbols.clear();

    TSNode root = ts_tree_root_node(ast);
    TSQueryCursor* cursor = ts_query_cursor_new();
    ts_query_cursor_exec(cursor, mSymbolQuery, root);

    TSQueryMatch match;
    uint32_t capture_index = 0;
    while (ts_query_cursor_next_capture(cursor, &match, &capture_index))
    {
        const TSQueryCapture& capture = match.captures[capture_index];
        const auto start = ts_node_start_byte(capture.node);
        const auto end   = ts_node_end_byte(capture.node);

        Symbol s;
        s.start  = start;
        s.length = end - start;
        s.type   = CaptureName(mSymbolQuery, capture.index) == "function"
                   ? CodeSymbol::Function : CodeSymbol::LocalVariable;

        mSymbols[QString::fromUtf8(source.mid(start, end - start))] = s;
    }

    ts_query_cursor_delete(cursor);
}

void C4Parser::FindBuiltins(const QByteArray& source)
{
    // the functions of the language that are not bound by the host. (the math library
    // is called with math.sin() so that's a table function and not a builtin.)
    static const std::unordered_set<QString> builtin_functions = {
        "tostring",
        "format"
    };
    for (auto& block : mBlocks)
    {
        if (block.type != CodeKeyword::FunctionCall)
            continue;
        const auto& name = source.mid((int)block.start, (int)block.length);
        if (base::Contains(builtin_functions, QString::fromUtf8(name)))
            block.type = CodeKeyword::BuiltIn;
    }
}

} // namespace
