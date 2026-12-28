// SPDX-License-Identifier: MIT
//
// A small JSON reader and writer for presets. Numbers are double, text is UTF-8.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace epi {
namespace ui {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type Kind = Type::Null;
    double Number = 0;                      // also 0 or 1 for Bool
    std::string String;
    std::vector<Json> Items;                // Array and Object
    std::vector<std::string> Names;         // Object

    static Json Num(double v) { Json j; j.Kind = Type::Number; j.Number = v; return j; }
    static Json Bool(bool v) { Json j; j.Kind = Type::Bool; j.Number = v ? 1 : 0; return j; }
    static Json Str(std::string v) { Json j; j.Kind = Type::String; j.String = std::move(v); return j; }
    static Json Arr() { Json j; j.Kind = Type::Array; return j; }
    static Json Obj() { Json j; j.Kind = Type::Object; return j; }

    void Add(Json v) { Items.push_back(std::move(v)); }
    void Set(const char* name, Json v) { Names.push_back(name); Items.push_back(std::move(v)); }
    const Json* Find(const char* name) const
    {
        for (size_t i = 0; i < Names.size(); ++i) if (Names[i] == name) return &Items[i];
        return nullptr;
    }

    std::string Write() const
    {
        std::string out;
        WriteTo(&out, 0);
        out += '\n';
        return out;
    }
    // Returns false and leaves *result alone if the text is not exactly one JSON value.
    static bool Parse(const std::string& text, Json* result)
    {
        Reader r{text.c_str(), text.c_str() + text.size()};
        if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) r.P += 3;
        Json value;
        if (!r.Value(&value, 0)) return false;
        r.Space();
        if (r.P != r.End) return false;
        *result = std::move(value);
        return true;
    }

private:
    void WriteTo(std::string* out, int depth) const
    {
        char buffer[32];
        switch (Kind) {
        case Type::Null: *out += "null"; break;
        case Type::Bool: *out += Number != 0 ? "true" : "false"; break;
        case Type::Number:
            if (std::floor(Number) == Number && std::fabs(Number) < 1e15) std::snprintf(buffer, sizeof(buffer), "%.0f", Number);
            else std::snprintf(buffer, sizeof(buffer), "%.7g", Number);
            *out += buffer;
            break;
        case Type::String: WriteString(out, String); break;
        case Type::Array: {
            // Lists of numbers stay on one line.
            bool nested = false;
            for (const Json& item : Items) nested = nested || item.Kind == Type::Array || item.Kind == Type::Object;
            *out += '[';
            for (size_t i = 0; i < Items.size(); ++i) {
                if (i) *out += nested ? "," : ", ";
                if (nested) Indent(out, depth + 1);
                Items[i].WriteTo(out, depth + 1);
            }
            if (nested) Indent(out, depth);
            *out += ']';
            break;
        }
        case Type::Object:
            *out += '{';
            for (size_t i = 0; i < Items.size(); ++i) {
                if (i) *out += ',';
                Indent(out, depth + 1);
                WriteString(out, Names[i]);
                *out += ": ";
                Items[i].WriteTo(out, depth + 1);
            }
            if (!Items.empty()) Indent(out, depth);
            *out += '}';
            break;
        }
    }
    static void Indent(std::string* out, int depth) { *out += '\n'; out->append(static_cast<size_t>(depth) * 2, ' '); }
    static void WriteString(std::string* out, const std::string& s)
    {
        *out += '"';
        for (const char c : s) {
            const unsigned char u = static_cast<unsigned char>(c);
            char buffer[8];
            if (c == '"' || c == '\\') { *out += '\\'; *out += c; }
            else if (u < 0x20) { std::snprintf(buffer, sizeof(buffer), "\\u%04x", u); *out += buffer; }
            else *out += c;
        }
        *out += '"';
    }

    struct Reader {
        const char* P;
        const char* End;                    // the text is null-terminated here

        void Space() { while (P < End && (*P == ' ' || *P == '\t' || *P == '\n' || *P == '\r')) ++P; }
        bool Word(const char* word)
        {
            const char* p = P;
            for (; *word; ++word, ++p) if (p >= End || *p != *word) return false;
            P = p;
            return true;
        }
        bool Value(Json* out, int depth)
        {
            if (depth > 16) return false;
            Space();
            if (P >= End) return false;
            if (*P == '{' || *P == '[') return Container(out, depth, *P == '{');
            if (*P == '"') { out->Kind = Type::String; return Text(&out->String); }
            if (Word("true")) { *out = Json::Bool(true); return true; }
            if (Word("false")) { *out = Json::Bool(false); return true; }
            if (Word("null")) return true;
            if (*P != '-' && (*P < '0' || *P > '9')) return false;
            // strtod would also take hexadecimal and names.
            const char* p = P;
            while (p < End && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E')) ++p;
            const std::string digits(P, p);
            char* end = nullptr;
            const double v = std::strtod(digits.c_str(), &end);
            if (*end != 0 || !std::isfinite(v)) return false;
            P = p;
            *out = Json::Num(v);
            return true;
        }
        bool Container(Json* out, int depth, bool object)
        {
            const char close = object ? '}' : ']';
            out->Kind = object ? Type::Object : Type::Array;
            ++P;
            Space();
            if (P < End && *P == close) { ++P; return true; }
            for (;;) {
                if (object) {
                    std::string name;
                    Space();
                    if (P >= End || *P != '"' || !Text(&name)) return false;
                    Space();
                    if (P >= End || *P++ != ':') return false;
                    out->Names.push_back(std::move(name));
                }
                Json item;
                if (!Value(&item, depth + 1)) return false;
                out->Items.push_back(std::move(item));
                Space();
                if (P >= End) return false;
                const char c = *P++;
                if (c == close) return true;
                if (c != ',') return false;
            }
        }
        bool Text(std::string* out)
        {
            for (++P; P < End; ++P) {
                if (*P == '"') { ++P; return true; }
                if (static_cast<unsigned char>(*P) < 0x20) return false;
                if (*P != '\\') { *out += *P; continue; }
                if (++P >= End) return false;
                switch (*P) {
                case '"': case '\\': case '/': *out += *P; break;
                case 'n': *out += '\n'; break;
                case 't': *out += '\t'; break;
                case 'r': *out += '\r'; break;
                case 'b': *out += '\b'; break;
                case 'f': *out += '\f'; break;
                case 'u': {
                    if (End - P < 5) return false;
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char c = *++P;
                        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                        if (digit < 0) return false;
                        code = code * 16 + static_cast<unsigned>(digit);
                    }
                    if (code < 0x80) *out += static_cast<char>(code);
                    else if (code < 0x800) { *out += static_cast<char>(0xC0 | (code >> 6)); *out += static_cast<char>(0x80 | (code & 0x3F)); }
                    else { *out += static_cast<char>(0xE0 | (code >> 12)); *out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)); *out += static_cast<char>(0x80 | (code & 0x3F)); }
                    break;
                }
                default: return false;
                }
            }
            return false;
        }
    };
};

} // namespace ui
} // namespace epi
