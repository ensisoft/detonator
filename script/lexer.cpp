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

#include <charconv>
#include <cstdio>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>

#include "script/lexer.h"

namespace script
{
namespace {

bool IsDigit(char c)      { return c >= '0' && c <= '9'; }
bool IsHexDigit(char c)   { return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool IsIdentStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool IsIdentChar(char c)  { return IsIdentStart(c) || IsDigit(c); }

// Read a floating point number that is the whole text [first, last). Returns false when the text
// is not a number or the number is out of the range of a double. Independent of the locale.
bool ParseDouble(const char* first, const char* last, double* value)
{
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    const auto result = std::from_chars(first, last, *value);
    return result.ec == std::errc() && result.ptr == last;
#else
    // The standard library doesn't have the floating point from_chars (the libc++ of
    // Emscripten doesn't).
    std::istringstream in(std::string(first, last));
    in.imbue(std::locale::classic());
    double number = 0.0;
    in >> number;
    if (in.fail() || in.peek() != std::char_traits<char>::eof())
        return false;
    *value = number;
    return true;
#endif
}

struct Keyword {
    const char* name;
    Tok kind;
};
const Keyword kKeywords[] = {
    {"and", Tok::And}, {"as", Tok::As}, {"break", Tok::Break}, {"continue", Tok::Continue}, {"do", Tok::Do}, {"else", Tok::Else},
    {"elseif", Tok::Elseif}, {"end", Tok::End}, {"false", Tok::False}, {"for", Tok::For},
    {"function", Tok::Function}, {"if", Tok::If}, {"nil", Tok::Nil}, {"not", Tok::Not},
    {"or", Tok::Or}, {"include", Tok::Include}, {"import", Tok::Import}, {"in", Tok::In}, {"export", Tok::Export}, {"return", Tok::Return}, {"struct", Tok::Struct}, {"then", Tok::Then}, {"true", Tok::True},
    {"while", Tok::While}, {"array", Tok::Array}, {"vector", Tok::Vector}, {"dict", Tok::Dict}
};

struct TypeKeyword {
    const char* name;
    Type type;
};
const TypeKeyword kTypeKeywords[] = {
    {"bool", Type::Bool}, {"int", Type::Int}, {"unsigned", Type::Unsigned}, {"float", Type::Float},
    {"double", Type::Double},
    {"string", Type::String}, {"vec2", Type::Vec2}, {"vec3", Type::Vec3}, {"vec4", Type::Vec4},
    {"mat2", Type::Mat2}, {"mat3", Type::Mat3}, {"mat4", Type::Mat4}
};

class Lexer
{
public:
    Lexer(std::string_view source, std::vector<Token>* tokens, Error* error)
      : mSource(source)
      , mTokens(tokens)
      , mError(error)
    {}

    bool Run()
    {
        mTokens->clear();
        for (;;)
        {
            if (!SkipSpaceAndComments())
                return false;
            if (AtEnd())
                break;
            if (!NextToken())
                return false;
        }
        Token eof;
        eof.kind = Tok::Eof;
        eof.loc  = Loc();
        mTokens->push_back(std::move(eof));
        return true;
    }
private:
    bool AtEnd() const
    { return mPos >= mSource.size(); }
    char Peek(size_t offset = 0) const
    { return mPos + offset < mSource.size() ? mSource[mPos + offset] : '\0'; }
    SourceLoc Loc() const
    { return SourceLoc{mLine, mColumn}; }

    char Advance()
    {
        const char c = mSource[mPos++];
        if (c == '\n')
        {
            ++mLine;
            mColumn = 1;
        }
        else ++mColumn;
        return c;
    }

    bool Fail(SourceLoc loc, std::string message)
    {
        if (mError)
        {
            mError->loc     = loc;
            mError->message = std::move(message);
        }
        return false;
    }

    bool SkipSpaceAndComments()
    {
        for (;;)
        {
            const char c = Peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                Advance();
            }
            else if (c == '-' && Peek(1) == '-')
            {
                const auto loc = Loc();
                Advance();
                Advance();
                if (Peek() == '[' && Peek(1) == '[')
                {
                    // block comment, --[[ ... ]]
                    Advance();
                    Advance();
                    for (;;)
                    {
                        if (AtEnd())
                            return Fail(loc, "unterminated block comment");
                        if (Peek() == ']' && Peek(1) == ']')
                        {
                            Advance();
                            Advance();
                            break;
                        }
                        Advance();
                    }
                }
                else
                {
                    while (!AtEnd() && Peek() != '\n')
                        Advance();
                }
            }
            else break;
        }
        return true;
    }

    void Push(Tok kind, SourceLoc loc, size_t begin)
    {
        Token token;
        token.kind = kind;
        token.loc  = loc;
        token.text = std::string(mSource.substr(begin, mPos - begin));
        mTokens->push_back(std::move(token));
    }

    bool NextToken()
    {
        const auto loc = Loc();
        const auto begin = mPos;
        const char c = Peek();

        if (IsIdentStart(c))
            return LexIdentifier(loc);
        if (IsDigit(c) || (c == '.' && IsDigit(Peek(1))))
            return LexNumber(loc);
        if (c == '\'' || c == '"')
            return LexString(loc);

        Advance();
        switch (c)
        {
            case '(': Push(Tok::LParen, loc, begin); return true;
            case ')': Push(Tok::RParen, loc, begin); return true;
            case '[': Push(Tok::LBracket, loc, begin); return true;
            case ']': Push(Tok::RBracket, loc, begin); return true;
            case '{': Push(Tok::LBrace, loc, begin); return true;
            case '}': Push(Tok::RBrace, loc, begin); return true;
            case ',': Push(Tok::Comma, loc, begin); return true;
            case '.':
                if (Peek() == '.')
                {
                    Advance();
                    if (Peek() == '.')
                        return Fail(loc, "unexpected '...', the functions don't have a variable number of arguments");
                    Push(Tok::Concat, loc, begin);
                }
                else Push(Tok::Dot, loc, begin);
                return true;
            case ':': Push(Tok::Colon, loc, begin); return true;
            case ';': Push(Tok::Semicolon, loc, begin); return true;
            case '+':
                if (Peek() == '=') { Advance(); Push(Tok::PlusAssign, loc, begin); }
                else Push(Tok::Plus, loc, begin);
                return true;
            case '-':
                if (Peek() == '=') { Advance(); Push(Tok::MinusAssign, loc, begin); }
                else Push(Tok::Minus, loc, begin);
                return true;
            case '*':
                if (Peek() == '=') { Advance(); Push(Tok::StarAssign, loc, begin); }
                else Push(Tok::Star, loc, begin);
                return true;
            case '/':
                if (Peek() == '=') { Advance(); Push(Tok::SlashAssign, loc, begin); }
                else Push(Tok::Slash, loc, begin);
                return true;
            case '%': Push(Tok::Percent, loc, begin); return true;
            case '=':
                if (Peek() == '=') { Advance(); Push(Tok::Eq, loc, begin); }
                else Push(Tok::Assign, loc, begin);
                return true;
            case '~':
                // '~=' is not equal, a '~' alone is xor (binary) or not (unary) like in Lua
                if (Peek() == '=') { Advance(); Push(Tok::Ne, loc, begin); }
                else Push(Tok::Tilde, loc, begin);
                return true;
            case '&': Push(Tok::Amp, loc, begin); return true;
            case '|': Push(Tok::Pipe, loc, begin); return true;
            case '<':
                if (Peek() == '=') { Advance(); Push(Tok::Le, loc, begin); }
                else if (Peek() == '<') { Advance(); Push(Tok::Shl, loc, begin); }
                else Push(Tok::Lt, loc, begin);
                return true;
            case '>':
                if (Peek() == '=') { Advance(); Push(Tok::Ge, loc, begin); }
                else if (Peek() == '>') { Advance(); Push(Tok::Shr, loc, begin); }
                else Push(Tok::Gt, loc, begin);
                return true;
        }
        char message[64];
        if (static_cast<unsigned char>(c) >= 32 && static_cast<unsigned char>(c) < 127)
            std::snprintf(message, sizeof(message), "unexpected character '%c'", c);
        else std::snprintf(message, sizeof(message), "unexpected byte 0x%02x", static_cast<unsigned>(static_cast<unsigned char>(c)));
        return Fail(loc, message);
    }

    bool LexIdentifier(SourceLoc loc)
    {
        const auto begin = mPos;
        while (IsIdentChar(Peek()))
            Advance();
        const auto text = mSource.substr(begin, mPos - begin);

        for (const auto& keyword : kKeywords)
        {
            if (text == keyword.name)
            {
                Push(keyword.kind, loc, begin);
                return true;
            }
        }
        for (const auto& keyword : kTypeKeywords)
        {
            if (text == keyword.name)
            {
                Push(Tok::TypeName, loc, begin);
                mTokens->back().type = keyword.type;
                return true;
            }
        }
        Push(Tok::Identifier, loc, begin);
        return true;
    }

    bool LexNumber(SourceLoc loc)
    {
        const auto begin = mPos;
        bool is_float = false;
        bool is_hex   = false;

        if (Peek() == '0' && (Peek(1) == 'x' || Peek(1) == 'X'))
        {
            is_hex = true;
            Advance();
            Advance();
            if (!IsHexDigit(Peek()))
                return Fail(loc, "malformed hexadecimal number");
            while (IsHexDigit(Peek()))
                Advance();
        }
        else
        {
            while (IsDigit(Peek()))
                Advance();
            if (Peek() == '.' && Peek(1) != '.')
            {
                // 1.5 and 1. but not 1..2 and not 1.x (a number has no members)
                if (IsDigit(Peek(1)) || !IsIdentStart(Peek(1)))
                {
                    is_float = true;
                    Advance();
                    while (IsDigit(Peek()))
                        Advance();
                }
            }
            if (Peek() == 'e' || Peek() == 'E')
            {
                is_float = true;
                Advance();
                if (Peek() == '+' || Peek() == '-')
                    Advance();
                if (!IsDigit(Peek()))
                    return Fail(loc, "malformed number, the exponent has no digits");
                while (IsDigit(Peek()))
                    Advance();
            }
        }
        const auto end = mPos;
        const char* first = mSource.data() + begin;
        const char* last  = mSource.data() + end;

        bool is_unsigned = false;
        if (Peek() == 'u' || Peek() == 'U')
        {
            if (is_float)
                return Fail(loc, "malformed number, a floating point number cannot have the unsigned suffix");
            is_unsigned = true;
            Advance();
        }
        if (IsIdentChar(Peek()))
            return Fail(loc, "malformed number");

        Token token;
        token.loc  = loc;
        token.text = std::string(mSource.substr(begin, mPos - begin));
        if (is_float)
        {
            double value = 0.0;
            if (!ParseDouble(first, last, &value))
                return Fail(loc, "malformed floating point number");
            token.kind        = Tok::Float;
            token.float_value = value;
        }
        else
        {
            uint64_t value = 0;
            std::from_chars_result result;
            if (is_hex)
                result = std::from_chars(first + 2, last, value, 16);
            else result = std::from_chars(first, last, value, 10);
            if (result.ec == std::errc::result_out_of_range)
                return Fail(loc, "integer literal is too large");
            if (result.ptr != last)
                return Fail(loc, "malformed number");
            token.int_value = value;
            if (is_unsigned)
            {
                if (value > std::numeric_limits<uint32_t>::max())
                    return Fail(loc, "unsigned literal is too large");
                token.kind = Tok::Unsigned;
            }
            else
            {
                // The literal doesn't have a type yet. It becomes an int or an
                // unsigned when it is known which the context wants, and then
                // the compiler checks that the value fits. This is the range
                // of the two types together.
                if (value > std::numeric_limits<uint32_t>::max())
                    return Fail(loc, "integer literal is too large");
                token.kind = Tok::Int;
            }
        }
        mTokens->push_back(std::move(token));
        return true;
    }

    bool LexString(SourceLoc loc)
    {
        const auto begin = mPos;
        const char quote = Advance();
        std::string value;
        for (;;)
        {
            if (AtEnd() || Peek() == '\n')
                return Fail(loc, "unterminated string");
            const auto char_loc = Loc();
            const char c = Advance();
            if (c == quote)
                break;
            if (c != '\\')
            {
                value.push_back(c);
                continue;
            }
            if (AtEnd())
                return Fail(loc, "unterminated string");
            // errors are reported at the backslash
            const auto escape_loc = char_loc;
            switch (Advance())
            {
                case 'n':  value.push_back('\n'); break;
                case 't':  value.push_back('\t'); break;
                case 'r':  value.push_back('\r'); break;
                case '0':  value.push_back('\0'); break;
                case '\\': value.push_back('\\'); break;
                case '\'': value.push_back('\''); break;
                case '"':  value.push_back('"');  break;
                default:
                    return Fail(escape_loc, "unknown escape sequence in string");
            }
        }
        Push(Tok::String, loc, begin);
        mTokens->back().text = std::move(value);
        return true;
    }
private:
    std::string_view mSource;
    std::vector<Token>* mTokens = nullptr;
    Error* mError = nullptr;
    size_t mPos    = 0;
    int mLine      = 1;
    int mColumn    = 1;
};

} // namespace

std::string Error::Format() const
{
    const auto where = std::to_string(loc.line) + ":" + std::to_string(loc.column) + ": " + message;
    return file.empty() ? where : file + ":" + where;
}

const char* TokenName(Tok kind)
{
    switch (kind)
    {
        case Tok::Eof:        return "end of file";
        case Tok::Identifier: return "a name";
        case Tok::TypeName:   return "a type name";
        case Tok::Int:        return "an integer";
        case Tok::Unsigned:   return "an unsigned integer";
        case Tok::Float:      return "a number";
        case Tok::String:     return "a string";
        case Tok::And:        return "'and'";
        case Tok::Break:      return "'break'";
        case Tok::Continue:   return "'continue'";
        case Tok::Do:         return "'do'";
        case Tok::Else:       return "'else'";
        case Tok::Elseif:     return "'elseif'";
        case Tok::End:        return "'end'";
        case Tok::False:      return "'false'";
        case Tok::For:        return "'for'";
        case Tok::Function:   return "'function'";
        case Tok::If:         return "'if'";
        case Tok::Nil:        return "'nil'";
        case Tok::Not:        return "'not'";
        case Tok::Or:         return "'or'";
        case Tok::Include:    return "'include'";
        case Tok::Import:     return "'import'";
        case Tok::As:         return "'as'";
        case Tok::In:         return "'in'";
        case Tok::Export:     return "'export'";
        case Tok::Return:     return "'return'";
        case Tok::Then:       return "'then'";
        case Tok::True:       return "'true'";
        case Tok::While:      return "'while'";
        case Tok::Struct:     return "'struct'";
        case Tok::LParen:     return "'('";
        case Tok::RParen:     return "')'";
        case Tok::LBracket:   return "'['";
        case Tok::RBracket:   return "']'";
        case Tok::Array:      return "'array'";
        case Tok::Vector:     return "'vector'";
        case Tok::Dict:       return "'dict'";
        case Tok::LBrace:     return "'{'";
        case Tok::RBrace:     return "'}'";
        case Tok::Comma:      return "','";
        case Tok::Dot:        return "'.'";
        case Tok::Colon:      return "':'";
        case Tok::Semicolon:  return "';'";
        case Tok::Assign:     return "'='";
        case Tok::PlusAssign:  return "'+='";
        case Tok::MinusAssign: return "'-='";
        case Tok::StarAssign:  return "'*='";
        case Tok::SlashAssign: return "'/='";
        case Tok::Plus:       return "'+'";
        case Tok::Minus:      return "'-'";
        case Tok::Star:       return "'*'";
        case Tok::Slash:      return "'/'";
        case Tok::Percent:    return "'%'";
        case Tok::Concat:     return "'..'";
        case Tok::Eq:         return "'=='";
        case Tok::Ne:         return "'~='";
        case Tok::Lt:         return "'<'";
        case Tok::Le:         return "'<='";
        case Tok::Gt:         return "'>'";
        case Tok::Ge:         return "'>='";
        case Tok::Amp:        return "'&'";
        case Tok::Pipe:       return "'|'";
        case Tok::Tilde:      return "'~'";
        case Tok::Shl:        return "'<<'";
        case Tok::Shr:        return "'>>'";
    }
    return "?";
}

bool Tokenize(std::string_view source, std::vector<Token>* tokens, Error* error)
{
    Lexer lexer(source, tokens, error);
    return lexer.Run();
}

} // namespace
