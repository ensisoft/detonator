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

// Checks that the tree-sitter grammar and the parser of the compiler agree on which
// scripts are accepted. It's a development tool and not a part of the build: see the
// README.md for how to build and run it.
//
//   agree [--mutations N] [--seed S] [--verbose] script.c4 ...
//
// Every script is parsed by both. With --mutations every script is also mutated N times
// (a token deleted, repeated, swapped or inserted) and the mutants are compared too.
// A script that one accepts and the other rejects is printed. The exit code is the number
// of disagreements (0 if there are none).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <tree_sitter/api.h>

#include "script/parser.h"

extern "C" const TSLanguage* tree_sitter_c4();

namespace {

std::string ReadFile(const char* name)
{
    std::ifstream in(name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool CompilerAccepts(const std::string& source, std::string* error)
{
    script::ast::Module module;
    script::Error err;
    if (script::Parse(source, &module, &err))
        return true;
    *error = err.Format();
    return false;
}

bool GrammarAccepts(TSParser* parser, const std::string& source)
{
    TSTree* tree = ts_parser_parse_string(parser, nullptr, source.data(), (uint32_t)source.size());
    const bool ok = !ts_node_has_error(ts_tree_root_node(tree));
    ts_tree_delete(tree);
    return ok;
}

// Split the text into pieces that are tokens or white space/comments. The pieces joined are the text.
std::vector<std::string> Pieces(const std::string& s)
{
    std::vector<std::string> out;
    size_t i = 0;
    auto ident = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };
    while (i < s.size())
    {
        const size_t begin = i;
        const char c = s[i];
        if (std::isspace((unsigned char)c))
            while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
        else if (c == '-' && i + 1 < s.size() && s[i + 1] == '-')
        {
            if (s.compare(i, 4, "--[[") == 0)
            {
                const auto end = s.find("]]", i + 4);
                i = end == std::string::npos ? s.size() : end + 2;
            }
            else while (i < s.size() && s[i] != '\n') ++i;
        }
        else if (c == '\'' || c == '"')
        {
            ++i;
            while (i < s.size() && s[i] != c && s[i] != '\n')
                i += (s[i] == '\\' && i + 1 < s.size()) ? 2 : 1;
            if (i < s.size() && s[i] == c) ++i;
        }
        else if (ident(c))
            while (i < s.size() && ident(s[i])) ++i;
        else
        {
            ++i;
            // two character operators
            if (i < s.size() && std::strchr("=.", s[i]) && std::strchr("=+-*/~<>.", c) && (s[i] == '=' || c == '.'))
                ++i;
        }
        out.push_back(s.substr(begin, i - begin));
    }
    return out;
}

const char* kVocabulary[] = {
    "and", "break", "continue", "do", "else", "elseif", "end", "false", "for", "function", "if",
    "as", "export", "import", "in", "nil", "not", "or", "include", "return", "then", "true", "while",
    "bool", "int", "unsigned", "float", "double", "string", "vec2", "vec3", "vec4", "mat2", "mat3", "mat4",
    "(", ")", ",", ".", ":", ";", "=", "+=", "-=", "*=", "/=", "+", "-", "*", "/", "%", "..",
    "==", "~=", "<", "<=", ">", ">=", "Foo", "x", "y", "1", "2.5", "0xFFu", "'s'", "\"t\"", " ", "\n",
    "--c\n", "--[[c]]", "1.", ".5", "1e3", "7u", "[", "]", "{", "}", "#", "~", "&", "|", "...", "'\\n'",
};

std::string Mutate(const std::string& source, std::mt19937& rng)
{
    auto pieces = Pieces(source);
    if (pieces.empty())
        return source;
    const size_t vocab = sizeof(kVocabulary) / sizeof(*kVocabulary);
    const size_t n = 1 + rng() % 2;
    for (size_t k = 0; k < n && !pieces.empty(); ++k)
    {
        const size_t i = rng() % pieces.size();
        switch (rng() % 4)
        {
            case 0: pieces.erase(pieces.begin() + i); break;
            case 1: pieces.insert(pieces.begin() + i, pieces[i]); break;
            case 2: pieces[i] = kVocabulary[rng() % vocab]; break;
            case 3: pieces.insert(pieces.begin() + i, std::string(" ") + kVocabulary[rng() % vocab] + " "); break;
        }
    }
    std::string out;
    for (const auto& p : pieces)
        out += p;
    return out;
}

} // namespace

int main(int argc, char* argv[])
{
    int mutations = 0;
    unsigned seed = 1;
    bool verbose = false;
    std::vector<const char*> files;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--mutations") && i + 1 < argc)
            mutations = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--seed") && i + 1 < argc)
            seed = (unsigned)std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--verbose"))
            verbose = true;
        else files.push_back(argv[i]);
    }

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_c4());
    std::mt19937 rng(seed);

    int disagreements = 0;
    int compared = 0, both_accept = 0;
    for (const char* file : files)
    {
        const auto original = ReadFile(file);
        for (int m = 0; m <= mutations; ++m)
        {
            const auto source = m == 0 ? original : Mutate(original, rng);
            std::string error;
            const bool compiler = CompilerAccepts(source, &error);
            const bool grammar  = GrammarAccepts(parser, source);
            ++compared;
            both_accept += compiler && grammar;
            if (compiler != grammar)
            {
                ++disagreements;
                std::printf("DISAGREE %s (%s #%d): compiler %s, grammar %s\n%s\n%s----\n", file,
                            m == 0 ? "original" : "mutant", m,
                            compiler ? "accepts" : "rejects", grammar ? "accepts" : "rejects",
                            error.c_str(), source.c_str());
            }
            else if (verbose)
                std::printf("agree %s #%d (%s)\n", file, m, compiler ? "accept" : "reject");
        }
    }
    ts_parser_delete(parser);
    std::printf("%d compared, %d accepted by both, %d disagreements\n", compared, both_accept, disagreements);
    return disagreements > 255 ? 255 : disagreements;
}
