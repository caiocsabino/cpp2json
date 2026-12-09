// cpp2json (new implementation) - single-header, dependency-free C++17 JSON
// serialisation/deserialisation driven by a compile-time field list.
//
//   struct Position { float x = 0, y = 0;  CPP2JSON_FIELDS(x, y) };
//   std::string s = cpp2json::to_json(position);
//   Position p    = cpp2json::from_json<Position>(s);
//
// See README.md in this folder for the full feature list and the limits.
#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <list>
#include <locale>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

// ---------------------------------------------------------------------------
// Preprocessor: FOR_EACH over the field list.
// ---------------------------------------------------------------------------
// Recursion-free FOR_EACH built from a deferred-expansion trick: ~15 macros in total, no per-count
// macros, works for any number of arguments up to ~240 (limit = number of EVAL rescans).
// CPP2JSON_FOR_EACH(M, a, b, c) -> M(a) M(b) M(c)
#define CPP2JSON_EVAL0(...) __VA_ARGS__
#define CPP2JSON_EVAL1(...) CPP2JSON_EVAL0(CPP2JSON_EVAL0(CPP2JSON_EVAL0(__VA_ARGS__)))
#define CPP2JSON_EVAL2(...) CPP2JSON_EVAL1(CPP2JSON_EVAL1(CPP2JSON_EVAL1(__VA_ARGS__)))
#define CPP2JSON_EVAL3(...) CPP2JSON_EVAL2(CPP2JSON_EVAL2(CPP2JSON_EVAL2(__VA_ARGS__)))
#define CPP2JSON_EVAL4(...) CPP2JSON_EVAL3(CPP2JSON_EVAL3(CPP2JSON_EVAL3(__VA_ARGS__)))
#define CPP2JSON_EVAL(...) CPP2JSON_EVAL4(CPP2JSON_EVAL4(__VA_ARGS__))

#define CPP2JSON_MAP_END(...)
#define CPP2JSON_MAP_OUT
#define CPP2JSON_MAP_GET_END2() 0, CPP2JSON_MAP_END
#define CPP2JSON_MAP_GET_END1(...) CPP2JSON_MAP_GET_END2
#define CPP2JSON_MAP_GET_END(...) CPP2JSON_MAP_GET_END1
#define CPP2JSON_MAP_NEXT0(test, next, ...) next CPP2JSON_MAP_OUT
#define CPP2JSON_MAP_NEXT1(test, next) CPP2JSON_MAP_NEXT0(test, next, 0)
#define CPP2JSON_MAP_NEXT(test, next) CPP2JSON_MAP_NEXT1(CPP2JSON_MAP_GET_END test, next)
#define CPP2JSON_MAP0(f, x, peek, ...) f(x) CPP2JSON_MAP_NEXT(peek, CPP2JSON_MAP1)(f, peek, __VA_ARGS__)
#define CPP2JSON_MAP1(f, x, peek, ...) f(x) CPP2JSON_MAP_NEXT(peek, CPP2JSON_MAP0)(f, peek, __VA_ARGS__)
#define CPP2JSON_FOR_EACH(f, ...) CPP2JSON_EVAL(CPP2JSON_MAP1(f, __VA_ARGS__, ()()(), ()()(), ()()(), 0))


// ---------------------------------------------------------------------------
// Public macros
// ---------------------------------------------------------------------------

// Declares the serialisable fields of a class (1..64 members, private ones are fine).
// Place it anywhere inside the class body.
#define CPP2JSON_FIELDS(...)                                                                    \
    friend struct ::cpp2json::Access;                                                           \
    template <class cpp2json_F>                                                                 \
    void cpp2json_visit_mut(cpp2json_F&& cpp2json_f)                                            \
    {                                                                                           \
        ::cpp2json::Access::visit_bases(*this, cpp2json_f);                                     \
        CPP2JSON_FOR_EACH(CPP2JSON_DETAIL_FIELD, __VA_ARGS__)                                   \
    }                                                                                           \
    template <class cpp2json_F>                                                                 \
    void cpp2json_visit_const(cpp2json_F&& cpp2json_f) const                                    \
    {                                                                                           \
        ::cpp2json::Access::visit_bases(*this, cpp2json_f);                                     \
        CPP2JSON_FOR_EACH(CPP2JSON_DETAIL_FIELD, __VA_ARGS__)                                   \
    }
#define CPP2JSON_DETAIL_FIELD(x) cpp2json_f(#x, x);

// Declares the serialisable base classes (use a type alias for templates with commas).
// Base fields are flattened into the same JSON object. Order vs CPP2JSON_FIELDS is irrelevant.
#define CPP2JSON_BASES(...)                                                                     \
    friend struct ::cpp2json::Access;                                                           \
    template <class cpp2json_F>                                                                 \
    void cpp2json_bases_mut(cpp2json_F& cpp2json_f)                                             \
    {                                                                                           \
        CPP2JSON_FOR_EACH(CPP2JSON_DETAIL_BASE_MUT, __VA_ARGS__)                                \
    }                                                                                           \
    template <class cpp2json_F>                                                                 \
    void cpp2json_bases_const(cpp2json_F& cpp2json_f) const                                     \
    {                                                                                           \
        CPP2JSON_FOR_EACH(CPP2JSON_DETAIL_BASE_CONST, __VA_ARGS__)                              \
    }
#define CPP2JSON_DETAIL_BASE_MUT(B) ::cpp2json::Access::visit(static_cast<B&>(*this), cpp2json_f);
#define CPP2JSON_DETAIL_BASE_CONST(B) ::cpp2json::Access::visit(static_cast<const B&>(*this), cpp2json_f);

namespace cpp2json {

// ---------------------------------------------------------------------------
// Errors and options
// ---------------------------------------------------------------------------
class Error : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

struct Options
{
    bool strictMissing = false; // error if a declared field is absent from the JSON
    bool strictUnknown = false; // error if the JSON has a key that is not a declared field
};

// ---------------------------------------------------------------------------
// Minimal JSON DOM
// ---------------------------------------------------------------------------
struct Json
{
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>; // insertion ordered; last duplicate wins on lookup

    std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double, std::string, Array, Object> v;

    Json() : v(nullptr) {}

    static Json null() { return Json(); }
    static Json boolean(bool b) { Json j; j.v = b; return j; }
    static Json integer(std::int64_t i) { Json j; j.v = i; return j; }
    // Non-negative integers are normalised to int64 when they fit, so equal numbers compare equal.
    static Json unsignedInteger(std::uint64_t u)
    {
        Json j;
        if (u <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            j.v = static_cast<std::int64_t>(u);
        else
            j.v = u;
        return j;
    }
    static Json number(double d) { Json j; j.v = d; return j; }
    static Json string(std::string s) { Json j; j.v = std::move(s); return j; }
    static Json array(Array a = {}) { Json j; j.v = std::move(a); return j; }
    static Json object(Object o = {}) { Json j; j.v = std::move(o); return j; }

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(v); }
    bool isBool() const { return std::holds_alternative<bool>(v); }
    bool isNumber() const
    {
        return std::holds_alternative<std::int64_t>(v) || std::holds_alternative<std::uint64_t>(v) ||
               std::holds_alternative<double>(v);
    }
    bool isString() const { return std::holds_alternative<std::string>(v); }
    bool isArray() const { return std::holds_alternative<Array>(v); }
    bool isObject() const { return std::holds_alternative<Object>(v); }

    const Array& asArray() const { return std::get<Array>(v); }
    const Object& asObject() const { return std::get<Object>(v); }
    const std::string& asString() const { return std::get<std::string>(v); }

    // Returns nullptr when not an object or key absent. With duplicate keys the last one wins.
    const Json* find(std::string_view key) const
    {
        const Object* o = std::get_if<Object>(&v);
        if (!o) return nullptr;
        for (auto it = o->rbegin(); it != o->rend(); ++it)
            if (it->first == key) return &it->second;
        return nullptr;
    }

    const char* typeName() const
    {
        switch (v.index())
        {
        case 0: return "null";
        case 1: return "bool";
        case 2: case 3: case 4: return "number";
        case 5: return "string";
        case 6: return "array";
        default: return "object";
        }
    }
};

namespace detail {

// ---------------------------------------------------------------------------
// Number <-> text (locale independent)
// ---------------------------------------------------------------------------
#if defined(CPP2JSON_NO_FP_CHARS)
#define CPP2JSON_HAVE_FP_CHARS 0
#elif defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
#define CPP2JSON_HAVE_FP_CHARS 1
#elif defined(_MSC_VER) || (defined(__APPLE__) && defined(_LIBCPP_VERSION))
#define CPP2JSON_HAVE_FP_CHARS 1
#else
#define CPP2JSON_HAVE_FP_CHARS 0
#endif

inline char localeDecimalPoint()
{
    const char c = std::use_facet<std::numpunct<char>>(std::locale()).decimal_point();
    return c;
}

template <class Float>
inline std::string floatToText(Float value)
{
    char buf[64];
#if CPP2JSON_HAVE_FP_CHARS
    auto r = std::to_chars(buf, buf + sizeof(buf), value);
    std::string s(buf, r.ptr);
#else
    constexpr int maxPrec = std::numeric_limits<Float>::max_digits10;
    std::string s;
    for (int prec = 1; prec <= maxPrec; ++prec)
    {
        std::snprintf(buf, sizeof(buf), "%.*g", prec, static_cast<double>(value));
        const Float back = std::is_same<Float, float>::value ? static_cast<Float>(std::strtof(buf, nullptr))
                                                              : static_cast<Float>(std::strtod(buf, nullptr));
        s = buf;
        if (back == value) break;
    }
    const char dp = std::localeconv()->decimal_point[0];
    if (dp != '.')
        std::replace(s.begin(), s.end(), dp, '.');
#endif
    // Keep floats visibly floating point ("1" -> "1.0") so the type survives a text round trip.
    if (s.find_first_of(".eEnN") == std::string::npos)
        s += ".0";
    return s;
}

// text must already be validated against the JSON number grammar. false = out of range.
inline bool textToDouble(const char* b, const char* e, double& out)
{
#if CPP2JSON_HAVE_FP_CHARS
    auto r = std::from_chars(b, e, out);
    return r.ec == std::errc() && r.ptr == e;
#else
    std::string s(b, e);
    const char dp = std::localeconv()->decimal_point[0];
    if (dp != '.')
        std::replace(s.begin(), s.end(), '.', dp);
    char* endp = nullptr;
    out = std::strtod(s.c_str(), &endp);
    return endp == s.c_str() + s.size() && std::isfinite(out); // underflow to denormal/0 is fine
#endif
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------
constexpr int kMaxDepth = 256;

class Parser
{
public:
    explicit Parser(std::string_view text) : m_begin(text.data()), m_p(text.data()), m_end(text.data() + text.size())
    {
        // Skip an optional UTF-8 BOM.
        if (text.size() >= 3 && static_cast<unsigned char>(m_p[0]) == 0xEF &&
            static_cast<unsigned char>(m_p[1]) == 0xBB && static_cast<unsigned char>(m_p[2]) == 0xBF)
            m_p += 3;
    }

    Json parseDocument()
    {
        skipWs();
        Json j = parseValue(0);
        skipWs();
        if (m_p != m_end) fail("unexpected trailing characters");
        return j;
    }

private:
    [[noreturn]] void fail(const std::string& msg) const
    {
        int line = 1, col = 1;
        for (const char* c = m_begin; c < m_p && c < m_end; ++c)
        {
            if (*c == '\n') { ++line; col = 1; }
            else ++col;
        }
        throw Error("JSON parse error at line " + std::to_string(line) + ", column " + std::to_string(col) + ": " + msg);
    }

    void skipWs()
    {
        while (m_p < m_end && (*m_p == ' ' || *m_p == '\t' || *m_p == '\n' || *m_p == '\r')) ++m_p;
    }

    bool consumeLiteral(const char* lit)
    {
        const size_t n = std::char_traits<char>::length(lit);
        if (static_cast<size_t>(m_end - m_p) >= n && std::equal(lit, lit + n, m_p))
        {
            m_p += n;
            return true;
        }
        return false;
    }

    Json parseValue(int depth)
    {
        if (depth > kMaxDepth) fail("nesting too deep");
        if (m_p >= m_end) fail("unexpected end of input");
        switch (*m_p)
        {
        case '{': return parseObject(depth);
        case '[': return parseArray(depth);
        case '"': return Json::string(parseString());
        case 't': if (consumeLiteral("true")) return Json::boolean(true); fail("invalid literal");
        case 'f': if (consumeLiteral("false")) return Json::boolean(false); fail("invalid literal");
        case 'n': if (consumeLiteral("null")) return Json::null(); fail("invalid literal");
        default: return parseNumber();
        }
    }

    static bool isDigit(char c) { return c >= '0' && c <= '9'; }

    Json parseNumber()
    {
        const char* start = m_p;
        bool negative = false;
        if (m_p < m_end && *m_p == '-') { negative = true; ++m_p; }
        if (m_p >= m_end) fail("invalid number");
        if (*m_p == '0') ++m_p;
        else if (*m_p >= '1' && *m_p <= '9') { while (m_p < m_end && isDigit(*m_p)) ++m_p; }
        else { m_p = start; fail("unexpected character"); }
        bool isFloat = false;
        if (m_p < m_end && *m_p == '.')
        {
            isFloat = true; ++m_p;
            if (m_p >= m_end || !isDigit(*m_p)) fail("invalid number: digits expected after '.'");
            while (m_p < m_end && isDigit(*m_p)) ++m_p;
        }
        if (m_p < m_end && (*m_p == 'e' || *m_p == 'E'))
        {
            isFloat = true; ++m_p;
            if (m_p < m_end && (*m_p == '+' || *m_p == '-')) ++m_p;
            if (m_p >= m_end || !isDigit(*m_p)) fail("invalid number: digits expected in exponent");
            while (m_p < m_end && isDigit(*m_p)) ++m_p;
        }
        if (!isFloat && !(negative && m_p - start == 2 && start[1] == '0')) // "-0" is a float (negative zero)
        {
            if (negative)
            {
                std::int64_t i = 0;
                auto r = std::from_chars(start, m_p, i);
                if (r.ec == std::errc() && r.ptr == m_p) return Json::integer(i);
            }
            else
            {
                std::uint64_t u = 0;
                auto r = std::from_chars(start, m_p, u);
                if (r.ec == std::errc() && r.ptr == m_p) return Json::unsignedInteger(u);
            }
            // too large for 64 bits: fall through to double
        }
        double d = 0;
        if (!textToDouble(start, m_p, d))
        {
            m_p = start;
            fail("number out of range");
        }
        return Json::number(d);
    }

    unsigned parseHex4()
    {
        if (m_end - m_p < 4) fail("incomplete \\u escape");
        unsigned v = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char c = *m_p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else { --m_p; fail("invalid hex digit in \\u escape"); }
        }
        return v;
    }

    static void appendUtf8(std::string& s, unsigned cp)
    {
        if (cp < 0x80) s += static_cast<char>(cp);
        else if (cp < 0x800)
        {
            s += static_cast<char>(0xC0 | (cp >> 6));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            s += static_cast<char>(0xE0 | (cp >> 12));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else
        {
            s += static_cast<char>(0xF0 | (cp >> 18));
            s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    std::string parseString()
    {
        ++m_p; // opening quote
        std::string out;
        while (true)
        {
            if (m_p >= m_end) fail("unterminated string");
            const unsigned char c = static_cast<unsigned char>(*m_p);
            if (c == '"') { ++m_p; return out; }
            if (c < 0x20) fail("unescaped control character in string");
            if (c != '\\') { out += static_cast<char>(c); ++m_p; continue; }
            ++m_p;
            if (m_p >= m_end) fail("unterminated escape");
            const char e = *m_p++;
            switch (e)
            {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u':
            {
                unsigned cp = parseHex4();
                if (cp >= 0xD800 && cp <= 0xDBFF)
                {
                    if (m_end - m_p >= 2 && m_p[0] == '\\' && m_p[1] == 'u')
                    {
                        m_p += 2;
                        const unsigned lo = parseHex4();
                        if (lo < 0xDC00 || lo > 0xDFFF) fail("invalid low surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    else fail("lone high surrogate");
                }
                else if (cp >= 0xDC00 && cp <= 0xDFFF) fail("lone low surrogate");
                appendUtf8(out, cp);
                break;
            }
            default: --m_p; fail("invalid escape sequence");
            }
        }
    }

    Json parseArray(int depth)
    {
        ++m_p;
        Json::Array arr;
        skipWs();
        if (m_p < m_end && *m_p == ']') { ++m_p; return Json::array(std::move(arr)); }
        while (true)
        {
            skipWs();
            arr.push_back(parseValue(depth + 1));
            skipWs();
            if (m_p >= m_end) fail("unterminated array");
            if (*m_p == ',') { ++m_p; continue; }
            if (*m_p == ']') { ++m_p; break; }
            fail("expected ',' or ']'");
        }
        return Json::array(std::move(arr));
    }

    Json parseObject(int depth)
    {
        ++m_p;
        Json::Object obj;
        skipWs();
        if (m_p < m_end && *m_p == '}') { ++m_p; return Json::object(std::move(obj)); }
        while (true)
        {
            skipWs();
            if (m_p >= m_end || *m_p != '"') fail("expected string key");
            std::string key = parseString();
            skipWs();
            if (m_p >= m_end || *m_p != ':') fail("expected ':'");
            ++m_p;
            skipWs();
            obj.emplace_back(std::move(key), parseValue(depth + 1));
            skipWs();
            if (m_p >= m_end) fail("unterminated object");
            if (*m_p == ',') { ++m_p; continue; }
            if (*m_p == '}') { ++m_p; break; }
            fail("expected ',' or '}'");
        }
        return Json::object(std::move(obj));
    }

    const char* m_begin;
    const char* m_p;
    const char* m_end;
};

// ---------------------------------------------------------------------------
// Writer
// ---------------------------------------------------------------------------
inline void dumpString(std::string& out, const std::string& s)
{
    static const char* hex = "0123456789abcdef";
    out += '"';
    for (const char ch : s)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20)
            {
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 0xF];
            }
            else out += ch;
        }
    }
    out += '"';
}

inline void newline(std::string& out, int indent, int level)
{
    out += '\n';
    out.append(static_cast<size_t>(indent) * static_cast<size_t>(level), ' ');
}

inline void dump(std::string& out, const Json& j, int indent, int level)
{
    switch (j.v.index())
    {
    case 0: out += "null"; break;
    case 1: out += std::get<bool>(j.v) ? "true" : "false"; break;
    case 2: out += std::to_string(std::get<std::int64_t>(j.v)); break;
    case 3: out += std::to_string(std::get<std::uint64_t>(j.v)); break;
    case 4: out += floatToText(std::get<double>(j.v)); break; // finite by construction
    case 5: dumpString(out, std::get<std::string>(j.v)); break;
    case 6:
    {
        const auto& a = std::get<Json::Array>(j.v);
        if (a.empty()) { out += "[]"; break; }
        out += '[';
        for (size_t i = 0; i < a.size(); ++i)
        {
            if (i) out += ',';
            if (indent >= 0) newline(out, indent, level + 1);
            dump(out, a[i], indent, level + 1);
        }
        if (indent >= 0) newline(out, indent, level);
        out += ']';
        break;
    }
    default:
    {
        const auto& o = std::get<Json::Object>(j.v);
        if (o.empty()) { out += "{}"; break; }
        out += '{';
        for (size_t i = 0; i < o.size(); ++i)
        {
            if (i) out += ',';
            if (indent >= 0) newline(out, indent, level + 1);
            dumpString(out, o[i].first);
            out += indent >= 0 ? ": " : ":";
            dump(out, o[i].second, indent, level + 1);
        }
        if (indent >= 0) newline(out, indent, level);
        out += '}';
    }
    }
}

} // namespace detail

inline Json parse(std::string_view text) { return detail::Parser(text).parseDocument(); }

inline std::string dump(const Json& j, int indent = -1)
{
    std::string out;
    detail::dump(out, j, indent, 0);
    return out;
}

// ---------------------------------------------------------------------------
// Custom type hook:  template<> struct cpp2json::Adapter<MyType> {
//     static Json to_json(const MyType&);  static void from_json(const Json&, MyType&); };
// ---------------------------------------------------------------------------
template <class T, class = void>
struct Adapter
{
};

// ---------------------------------------------------------------------------
// Class access (friend of every class using CPP2JSON_FIELDS / CPP2JSON_BASES)
// ---------------------------------------------------------------------------
struct Access
{
    struct Dummy
    {
        template <class... A>
        void operator()(A&&...) const {}
    };

    template <class M> struct MemberClass;
    template <class R, class C, class... A> struct MemberClass<R (C::*)(A...) const> { using type = C; };

    template <class T>
    static auto ownVisitProbe(int) -> std::is_same<typename MemberClass<decltype(&T::template cpp2json_visit_const<Dummy>)>::type, T>;
    template <class T>
    static std::false_type ownVisitProbe(...);
    template <class T>
    static auto ownBasesProbe(int) -> std::is_same<typename MemberClass<decltype(&T::template cpp2json_bases_const<Dummy>)>::type, T>;
    template <class T>
    static std::false_type ownBasesProbe(...);

    // True only when T itself (not an inherited base) declared the macro.
    template <class T> static constexpr bool ownVisit = decltype(ownVisitProbe<T>(0))::value;
    template <class T> static constexpr bool ownBases = decltype(ownBasesProbe<T>(0))::value;
    template <class T> static constexpr bool serialisable = ownVisit<T> || ownBases<T>;

    template <class T, class F>
    static void visit_bases(T& self, F& f)
    {
        using U = std::remove_const_t<T>;
        if constexpr (ownBases<U>)
        {
            if constexpr (std::is_const_v<T>) self.cpp2json_bases_const(f);
            else self.cpp2json_bases_mut(f);
        }
    }

    template <class T, class F>
    static void visit(T& obj, F& f)
    {
        using U = std::remove_const_t<T>;
        if constexpr (ownVisit<U>)
        {
            if constexpr (std::is_const_v<T>) obj.cpp2json_visit_const(f);
            else obj.cpp2json_visit_mut(f);
        }
        else
        {
            static_assert(ownBases<U>, "cpp2json: class declares neither CPP2JSON_FIELDS nor CPP2JSON_BASES");
            visit_bases(obj, f);
        }
    }
};

namespace detail {

// ---------------------------------------------------------------------------
// Type traits
// ---------------------------------------------------------------------------
template <class T> using remove_cvref_t = std::remove_cv_t<std::remove_reference_t<T>>;
template <class> inline constexpr bool dependentFalse = false;

template <class T> struct IsOptional : std::false_type {};
template <class T> struct IsOptional<std::optional<T>> : std::true_type {};
template <class T> struct IsUnique : std::false_type {};
template <class T, class D> struct IsUnique<std::unique_ptr<T, D>> : std::true_type {};
template <class T> struct IsShared : std::false_type {};
template <class T> struct IsShared<std::shared_ptr<T>> : std::true_type {};
template <class T> struct IsWeak : std::false_type {};
template <class T> struct IsWeak<std::weak_ptr<T>> : std::true_type {};
template <class T> struct IsStdArray : std::false_type {};
template <class T, size_t N> struct IsStdArray<std::array<T, N>> : std::true_type {};

template <class T, class = void> struct HasMapped : std::false_type {};
template <class T> struct HasMapped<T, std::void_t<typename T::mapped_type, typename T::key_type>> : std::true_type {};
template <class T, class = void> struct HasKey : std::false_type {};
template <class T> struct HasKey<T, std::void_t<typename T::key_type>> : std::true_type {};
template <class T, class = void> struct IsUnordered : std::false_type {};
template <class T> struct IsUnordered<T, std::void_t<typename T::hasher>> : std::true_type {};
template <class T, class = void> struct HasPushBack : std::false_type {};
template <class T>
struct HasPushBack<T, std::void_t<typename T::value_type, decltype(std::declval<T&>().push_back(std::declval<typename T::value_type>()))>>
    : std::true_type {};
template <class T, class = void> struct HasAdapter : std::false_type {};
template <class T>
struct HasAdapter<T, std::void_t<decltype(Adapter<T>::to_json(std::declval<const T&>())),
                                 decltype(Adapter<T>::from_json(std::declval<const Json&>(), std::declval<T&>()))>>
    : std::true_type {};

// ---------------------------------------------------------------------------
// Context: error path, options, depth, and the identity/reference registries
// ---------------------------------------------------------------------------
//
// Reference model
//   * An object of a serialisable class that is the target of a non-owning reference (raw pointer or
//     weak_ptr), or that is held by a shared_ptr appearing more than once, is written with a unique
//     "$id": N. Every reference is written as {"$ref": N}; a second occurrence of the same shared_ptr
//     is also {"$ref": N}.
//   * Writing: pass 1 discovers which objects are referenced, pass 2 (only if there is any reference)
//     writes ids. Identity is the pair (address, static C++ type).
//   * Reading: objects register their "$id" while they are decoded *in place* (containers are filled
//     with reserve+emplace so addresses are final), references are patched once the whole document is read.
using Key = std::pair<const void*, std::type_index>;

template <class E>
Key makeKey(const E* p)
{
    return Key(static_cast<const void*>(p), std::type_index(typeid(std::remove_cv_t<E>)));
}

struct Entry
{
    void* ptr = nullptr;
    std::shared_ptr<void> shared; // set when the object is owned by a shared_ptr
};

struct Pending
{
    std::type_index type;
    std::int64_t id;
    bool needShared;
    std::string path;
    std::function<void(const Entry&)> assign;
};

struct Ctx
{
    Options opt;
    std::string path = "$";
    int depth = 0;
    int unstable = 0; // >0 while inside std::set elements / non-string map keys (addresses not final)

    // encode state
    bool pass1 = true;
    bool refsSeen = false;
    std::set<Key> referenced;     // targets of raw/weak references
    std::set<Key> sharedDup;      // shared_ptr pointees met more than once
    std::set<Key> visitedShared;
    std::set<Key> ownedSeen;      // every class object written by value / via owning pointer
    std::map<Key, std::int64_t> ids;
    std::vector<std::pair<Key, std::string>> refUses;
    std::int64_t nextId = 0;

    // decode state
    std::map<std::pair<std::type_index, std::int64_t>, Entry> objects;
    std::vector<Pending> pending;

    std::int64_t idFor(const Key& k)
    {
        auto it = ids.find(k);
        if (it == ids.end()) it = ids.emplace(k, ++nextId).first;
        return it->second;
    }

    void startSecondPass()
    {
        pass1 = false;
        visitedShared.clear();
        ownedSeen.clear();
        refUses.clear();
        ids.clear();
        nextId = 0;
        path = "$";
        depth = 0;
        unstable = 0;
    }
};

struct PathGuard
{
    Ctx& c;
    size_t size;
    explicit PathGuard(Ctx& ctx) : c(ctx), size(ctx.path.size()) { ++c.depth; }
    ~PathGuard() { c.path.resize(size); --c.depth; }
};

// Objects behind owning pointers live on the heap: their addresses are stable.
struct StableScope
{
    Ctx& c;
    int saved;
    explicit StableScope(Ctx& ctx) : c(ctx), saved(ctx.unstable) { c.unstable = 0; }
    ~StableScope() { c.unstable = saved; }
};
struct UnstableScope
{
    Ctx& c;
    explicit UnstableScope(Ctx& ctx) : c(ctx) { ++c.unstable; }
    ~UnstableScope() { --c.unstable; }
};

[[noreturn]] inline void fail(const Ctx& c, const std::string& msg) { throw Error(c.path + ": " + msg); }

inline void checkDepth(const Ctx& c)
{
    if (c.depth > kMaxDepth) fail(c, "nesting too deep (cyclic object graph?)");
}

template <class T> Json encode(const T& value, Ctx& c);
template <class T> void decode(const Json& j, T& out, Ctx& c);

// ---------------------------------------------------------------------------
// Encoding
// ---------------------------------------------------------------------------
struct EncodeVisitor
{
    Json::Object* out;
    Ctx* c;
    template <class V>
    void operator()(const char* name, const V& v) const
    {
        PathGuard g(*c);
        c->path += '.';
        c->path += name;
        out->emplace_back(name, encode(v, *c));
    }
};

// Pass 1 collects, pass 2 writes {"$ref":id}.
inline Json encodeReference(const Key& k, Ctx& c)
{
    c.refsSeen = true;
    if (c.pass1)
    {
        c.referenced.insert(k);
        return Json::null();
    }
    c.refUses.emplace_back(k, c.path);
    Json::Object o;
    o.emplace_back("$ref", Json::integer(c.idFor(k)));
    return Json::object(std::move(o));
}

// Unordered containers iterate in an unspecified order; sort their encoded entries so output is deterministic.
inline void sortByText(Json::Array& a)
{
    std::vector<std::pair<std::string, Json>> keyed;
    keyed.reserve(a.size());
    for (auto& e : a) keyed.emplace_back(dump(e), std::move(e));
    std::stable_sort(keyed.begin(), keyed.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (size_t i = 0; i < a.size(); ++i) a[i] = std::move(keyed[i].second);
}

template <class T>
Json encode(const T& value, Ctx& c)
{
    using U = remove_cvref_t<T>;
    checkDepth(c);
    if constexpr (HasAdapter<U>::value)
    {
        return Adapter<U>::to_json(value);
    }
    else if constexpr (std::is_same_v<U, bool>)
    {
        return Json::boolean(value);
    }
    else if constexpr (std::is_integral_v<U>)
    {
        if constexpr (std::is_signed_v<U>) return Json::integer(static_cast<std::int64_t>(value));
        else return Json::unsignedInteger(static_cast<std::uint64_t>(value));
    }
    else if constexpr (std::is_floating_point_v<U>)
    {
        if (std::isnan(value)) return Json::string("NaN");
        if (std::isinf(value)) return Json::string(value < 0 ? "-Infinity" : "Infinity");
        if constexpr (std::is_same_v<U, float>)
        {
            // Shortest decimal that identifies this float, carried as a double, so 0.1f prints as 0.1.
            double d = 0;
            const std::string text = floatToText(value);
            textToDouble(text.data(), text.data() + text.size(), d);
            return Json::number(d);
        }
        else return Json::number(static_cast<double>(value));
    }
    else if constexpr (std::is_enum_v<U>)
    {
        return encode(static_cast<std::underlying_type_t<U>>(value), c);
    }
    else if constexpr (std::is_same_v<U, std::string>)
    {
        return Json::string(value);
    }
    else if constexpr (IsOptional<U>::value)
    {
        return value ? encode(*value, c) : Json::null();
    }
    else if constexpr (std::is_pointer_v<U>)
    {
        // Raw pointers are NON-owning references to an object owned elsewhere in the graph.
        using E = std::remove_cv_t<std::remove_pointer_t<U>>;
        static_assert(Access::serialisable<E>,
                      "cpp2json: raw pointers are non-owning references and must point to a serialisable class "
                      "(use std::unique_ptr / std::shared_ptr for owning pointers)");
        if (!value) return Json::null();
        return encodeReference(makeKey(value), c);
    }
    else if constexpr (IsWeak<U>::value)
    {
        using E = std::remove_cv_t<typename U::element_type>;
        static_assert(Access::serialisable<E>, "cpp2json: weak_ptr must point to a serialisable class");
        const auto sp = value.lock();
        if (!sp) return Json::null();
        return encodeReference(makeKey(sp.get()), c);
    }
    else if constexpr (IsUnique<U>::value)
    {
        if (!value) return Json::null();
        PathGuard g(c);
        StableScope s(c);
        return encode(*value, c);
    }
    else if constexpr (IsShared<U>::value)
    {
        using E = typename U::element_type;
        if (!value) return Json::null();
        if constexpr (Access::serialisable<std::remove_cv_t<E>>)
        {
            const Key k = makeKey(value.get());
            if (!c.visitedShared.insert(k).second)
            {
                // Same object reached again through a shared_ptr: write a reference instead of a copy.
                if (c.pass1)
                {
                    c.sharedDup.insert(k);
                    c.refsSeen = true;
                    return Json::null();
                }
                return encodeReference(k, c);
            }
        }
        PathGuard g(c);
        StableScope s(c);
        return encode(*value, c);
    }
    else if constexpr (HasMapped<U>::value)
    {
        using K = typename U::key_type;
        PathGuard g(c);
        if constexpr (std::is_same_v<K, std::string>)
        {
            Json::Object o;
            o.reserve(value.size());
            for (const auto& kv : value)
            {
                const size_t n = c.path.size();
                c.path += '.';
                c.path += kv.first;
                o.emplace_back(kv.first, encode(kv.second, c));
                c.path.resize(n);
            }
            if constexpr (IsUnordered<U>::value) // make output deterministic
                std::stable_sort(o.begin(), o.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            return Json::object(std::move(o));
        }
        else
        {
            Json::Array a;
            a.reserve(value.size());
            size_t i = 0;
            for (const auto& kv : value)
            {
                const size_t n = c.path.size();
                c.path += "[" + std::to_string(i++) + "]";
                Json::Object entry;
                {
                    UnstableScope u(c); // keys are const: they cannot carry identities
                    entry.emplace_back("key", encode(kv.first, c));
                }
                entry.emplace_back("value", encode(kv.second, c));
                a.push_back(Json::object(std::move(entry)));
                c.path.resize(n);
            }
            if constexpr (IsUnordered<U>::value) sortByText(a);
            return Json::array(std::move(a));
        }
    }
    else if constexpr (IsStdArray<U>::value || HasKey<U>::value || HasPushBack<U>::value)
    {
        PathGuard g(c);
        Json::Array a;
        size_t i = 0;
        for (const auto& e : value)
        {
            const size_t n = c.path.size();
            c.path += "[" + std::to_string(i++) + "]";
            if constexpr (std::is_same_v<U, std::vector<bool>>) a.push_back(Json::boolean(e)); // proxy reference
            else if constexpr (HasKey<U>::value)
            {
                UnstableScope u(c); // set elements are const
                a.push_back(encode(e, c));
            }
            else a.push_back(encode(e, c));
            c.path.resize(n);
        }
        if constexpr (IsUnordered<U>::value) sortByText(a);
        return Json::array(std::move(a));
    }
    else if constexpr (Access::serialisable<U>)
    {
        PathGuard g(c);
        Json::Object o;
        const Key k = makeKey(&value);
        if (!c.unstable)
        {
            c.ownedSeen.insert(k);
            if (!c.pass1 && (c.referenced.count(k) || c.sharedDup.count(k)))
                o.emplace_back("$id", Json::integer(c.idFor(k)));
        }
        EncodeVisitor visitor{&o, &c};
        Access::visit(value, visitor);
        return Json::object(std::move(o));
    }
    else
    {
        static_assert(dependentFalse<U>,
                      "cpp2json: unsupported type. Add CPP2JSON_FIELDS to the class or specialise cpp2json::Adapter.");
    }
}

// ---------------------------------------------------------------------------
// Decoding
// ---------------------------------------------------------------------------
template <class T>
bool fitsSigned(std::int64_t v)
{
    if constexpr (std::is_signed_v<T>)
        return v >= static_cast<std::int64_t>(std::numeric_limits<T>::min()) &&
               v <= static_cast<std::int64_t>(std::numeric_limits<T>::max());
    else
        return v >= 0 && static_cast<std::uint64_t>(v) <= static_cast<std::uint64_t>(std::numeric_limits<T>::max());
}

template <class T>
bool fitsUnsigned(std::uint64_t v)
{
    return v <= static_cast<std::uint64_t>(std::numeric_limits<T>::max());
}

template <class T>
void decodeInteger(const Json& j, T& out, Ctx& c)
{
    if (const auto* i = std::get_if<std::int64_t>(&j.v))
    {
        if (!fitsSigned<T>(*i)) fail(c, "integer " + std::to_string(*i) + " out of range");
        out = static_cast<T>(*i);
    }
    else if (const auto* u = std::get_if<std::uint64_t>(&j.v))
    {
        if (!fitsUnsigned<T>(*u)) fail(c, "integer " + std::to_string(*u) + " out of range");
        out = static_cast<T>(*u);
    }
    else if (const auto* d = std::get_if<double>(&j.v))
    {
        if (*d != std::trunc(*d)) fail(c, "expected integer, got fractional number");
        if (*d >= -9223372036854775808.0 && *d < 9223372036854775808.0)
        {
            const auto i = static_cast<std::int64_t>(*d);
            if (!fitsSigned<T>(i)) fail(c, "number out of range");
            out = static_cast<T>(i);
        }
        else if (*d >= 0 && *d < 18446744073709551616.0)
        {
            const auto u = static_cast<std::uint64_t>(*d);
            if (!fitsUnsigned<T>(u)) fail(c, "number out of range");
            out = static_cast<T>(u);
        }
        else fail(c, "number out of range");
    }
    else fail(c, std::string("expected integer, got ") + j.typeName());
}

template <class T>
void decodeFloating(const Json& j, T& out, Ctx& c)
{
    double d = 0;
    if (const auto* i = std::get_if<std::int64_t>(&j.v)) d = static_cast<double>(*i);
    else if (const auto* u = std::get_if<std::uint64_t>(&j.v)) d = static_cast<double>(*u);
    else if (const auto* x = std::get_if<double>(&j.v)) d = *x;
    else if (const auto* s = std::get_if<std::string>(&j.v))
    {
        if (*s == "NaN") d = std::numeric_limits<double>::quiet_NaN();
        else if (*s == "Infinity") d = std::numeric_limits<double>::infinity();
        else if (*s == "-Infinity") d = -std::numeric_limits<double>::infinity();
        else fail(c, "expected number, got string \"" + *s + "\"");
    }
    else fail(c, std::string("expected number, got ") + j.typeName());
    if constexpr (std::is_same_v<T, float>)
    {
        const float f = static_cast<float>(d);
        if (std::isinf(f) && !std::isinf(d)) fail(c, "number out of range for float");
        out = f;
    }
    else out = static_cast<T>(d);
}

inline const Json::Object& expectObject(const Json& j, Ctx& c)
{
    if (!j.isObject()) fail(c, std::string("expected object, got ") + j.typeName());
    return j.asObject();
}

inline const Json::Array& expectArray(const Json& j, Ctx& c)
{
    if (!j.isArray()) fail(c, std::string("expected array, got ") + j.typeName());
    return j.asArray();
}

inline bool isRefObject(const Json& j) { return j.isObject() && j.find("$ref") != nullptr; }

inline std::int64_t readId(const Json& idj, Ctx& c)
{
    std::int64_t id = 0;
    decodeInteger(idj, id, c);
    return id;
}

// Queues a reference to be patched once every "$id" of the document is known.
template <class E, class Assign>
void queueReference(const Json& j, Ctx& c, bool needShared, Assign&& assign)
{
    if (j.asObject().size() != 1) fail(c, "a reference object must contain only \"$ref\"");
    const std::int64_t id = readId(*j.find("$ref"), c);
    c.pending.push_back(Pending{std::type_index(typeid(std::remove_cv_t<E>)), id, needShared, c.path,
                                std::forward<Assign>(assign)});
}

inline void resolvePending(Ctx& c)
{
    for (const Pending& p : c.pending)
    {
        const auto it = c.objects.find({p.type, p.id});
        if (it == c.objects.end())
            throw Error(p.path + ": unresolved reference \"$ref\": " + std::to_string(p.id) +
                        " (no object with that \"$id\" and the same C++ type)");
        if (p.needShared && !it->second.shared)
            throw Error(p.path + ": reference " + std::to_string(p.id) +
                        " must point to an object owned by a std::shared_ptr");
        p.assign(it->second);
    }
    c.pending.clear();
}

struct DecodeVisitor
{
    const Json* json;
    Ctx* c;
    std::vector<const char*>* seen;

    template <class V>
    void operator()(const char* name, V& field) const
    {
        seen->push_back(name);
        const Json* member = json->find(name);
        if (!member)
        {
            if (c->opt.strictMissing) fail(*c, std::string("missing field \"") + name + "\"");
            return;
        }
        PathGuard g(*c);
        c->path += '.';
        c->path += name;
        decode(*member, field, *c);
    }
};

template <class T, class = void> struct HasReserve : std::false_type {};
template <class T>
struct HasReserve<T, std::void_t<decltype(std::declval<T&>().reserve(size_t{}))>> : std::true_type {};

template <class T>
void decode(const Json& j, T& out, Ctx& c)
{
    using U = remove_cvref_t<T>;
    checkDepth(c);
    if constexpr (HasAdapter<U>::value)
    {
        try { Adapter<U>::from_json(j, out); }
        catch (const Error& e) { throw Error(c.path + ": " + e.what()); }
    }
    else if constexpr (std::is_same_v<U, bool>)
    {
        if (!j.isBool()) fail(c, std::string("expected bool, got ") + j.typeName());
        out = std::get<bool>(j.v);
    }
    else if constexpr (std::is_integral_v<U>)
    {
        decodeInteger(j, out, c);
    }
    else if constexpr (std::is_floating_point_v<U>)
    {
        decodeFloating(j, out, c);
    }
    else if constexpr (std::is_enum_v<U>)
    {
        std::underlying_type_t<U> raw{};
        decodeInteger(j, raw, c);
        out = static_cast<U>(raw);
    }
    else if constexpr (std::is_same_v<U, std::string>)
    {
        if (!j.isString()) fail(c, std::string("expected string, got ") + j.typeName());
        out = j.asString();
    }
    else if constexpr (IsOptional<U>::value)
    {
        if (j.isNull()) out.reset();
        else
        {
            out.emplace(); // decoded in place: the final address is known (needed for references)
            decode(j, *out, c);
        }
    }
    else if constexpr (std::is_pointer_v<U>)
    {
        // Non-owning reference: must be null or {"$ref": id} naming an object owned elsewhere in the document.
        using Pointee = std::remove_pointer_t<U>;
        using E = std::remove_cv_t<Pointee>;
        static_assert(Access::serialisable<E>,
                      "cpp2json: raw pointers are non-owning references and must point to a serialisable class "
                      "(use std::unique_ptr / std::shared_ptr for owning pointers)");
        if (j.isNull()) out = nullptr;
        else if (isRefObject(j))
            queueReference<E>(j, c, false, [&out](const Entry& e) { out = static_cast<Pointee*>(e.ptr); });
        else fail(c, std::string("expected null or {\"$ref\": id} for a non-owning pointer, got ") + j.typeName());
    }
    else if constexpr (IsWeak<U>::value)
    {
        using E = std::remove_cv_t<typename U::element_type>;
        static_assert(Access::serialisable<E>, "cpp2json: weak_ptr must point to a serialisable class");
        if (j.isNull()) out.reset();
        else if (isRefObject(j))
            queueReference<E>(j, c, true, [&out](const Entry& e) {
                out = std::static_pointer_cast<typename U::element_type>(e.shared);
            });
        else fail(c, std::string("expected null or {\"$ref\": id} for a weak_ptr, got ") + j.typeName());
    }
    else if constexpr (IsUnique<U>::value)
    {
        using E = typename U::element_type;
        if (j.isNull()) out.reset();
        else
        {
            out = U(new E());
            PathGuard g(c);
            StableScope s(c);
            decode(j, *out, c);
        }
    }
    else if constexpr (IsShared<U>::value)
    {
        using E = typename U::element_type;
        if (j.isNull()) out.reset();
        else
        {
            if constexpr (Access::serialisable<std::remove_cv_t<E>>)
            {
                if (isRefObject(j))
                {
                    // Another occurrence of a shared_ptr that was written in full elsewhere.
                    queueReference<E>(j, c, true, [&out](const Entry& e) { out = std::static_pointer_cast<E>(e.shared); });
                    return;
                }
            }
            // Always a fresh object: never mutates something another owner may still reference.
            out = std::make_shared<E>();
            {
                PathGuard g(c);
                StableScope s(c);
                decode(j, *out, c);
            }
            if constexpr (Access::serialisable<std::remove_cv_t<E>>)
            {
                if (const Json* idj = j.find("$id"))
                {
                    const auto it = c.objects.find({std::type_index(typeid(std::remove_cv_t<E>)), readId(*idj, c)});
                    if (it != c.objects.end()) it->second.shared = out;
                }
            }
        }
    }
    else if constexpr (HasMapped<U>::value)
    {
        using K = typename U::key_type;
        PathGuard g(c);
        out.clear();
        if (j.isObject() && std::is_same_v<K, std::string>)
        {
            if constexpr (std::is_same_v<K, std::string>)
            {
                for (const auto& kv : j.asObject())
                {
                    const size_t n = c.path.size();
                    c.path += '.';
                    c.path += kv.first;
                    out.erase(kv.first); // duplicate keys: last one wins
                    auto it = out.try_emplace(kv.first).first;
                    decode(kv.second, it->second, c); // in place
                    c.path.resize(n);
                }
            }
        }
        else
        {
            // Array of {"key":..,"value":..} entries (also accepts the legacy _json_map_key_/_json_map_value_ names).
            const auto& arr = expectArray(j, c);
            size_t i = 0;
            for (const auto& entry : arr)
            {
                const size_t n = c.path.size();
                c.path += "[" + std::to_string(i++) + "]";
                expectObject(entry, c);
                const Json* kj = entry.find("key");
                const Json* vj = entry.find("value");
                if (!kj) kj = entry.find("_json_map_key_");
                if (!vj) vj = entry.find("_json_map_value_");
                if (!kj || !vj) fail(c, "map entry needs \"key\" and \"value\"");
                K k{};
                c.path += ".key";
                {
                    UnstableScope u(c);
                    decode(*kj, k, c);
                }
                c.path.resize(c.path.size() - 4);
                c.path += ".value";
                out.erase(k);
                auto it = out.try_emplace(std::move(k)).first;
                decode(*vj, it->second, c);
                c.path.resize(n);
            }
        }
    }
    else if constexpr (IsStdArray<U>::value)
    {
        const auto& arr = expectArray(j, c);
        if (arr.size() != out.size())
            fail(c, "expected array of " + std::to_string(out.size()) + " elements, got " + std::to_string(arr.size()));
        PathGuard g(c);
        for (size_t i = 0; i < arr.size(); ++i)
        {
            const size_t n = c.path.size();
            c.path += "[" + std::to_string(i) + "]";
            decode(arr[i], out[i], c);
            c.path.resize(n);
        }
    }
    else if constexpr (HasKey<U>::value)
    {
        const auto& arr = expectArray(j, c);
        PathGuard g(c);
        UnstableScope u(c); // set elements are const: they cannot carry identities
        out.clear();
        size_t i = 0;
        for (const auto& item : arr)
        {
            const size_t n = c.path.size();
            c.path += "[" + std::to_string(i++) + "]";
            typename U::value_type e{};
            decode(item, e, c);
            out.insert(std::move(e));
            c.path.resize(n);
        }
    }
    else if constexpr (HasPushBack<U>::value)
    {
        const auto& arr = expectArray(j, c);
        PathGuard g(c);
        out.clear();
        if constexpr (HasReserve<U>::value) out.reserve(arr.size()); // no reallocation => stable element addresses
        size_t i = 0;
        for (const auto& item : arr)
        {
            const size_t n = c.path.size();
            c.path += "[" + std::to_string(i++) + "]";
            if constexpr (std::is_same_v<U, std::vector<bool>>)
            {
                bool e = false;
                decode(item, e, c);
                out.push_back(e);
            }
            else
            {
                out.emplace_back();
                decode(item, out.back(), c);
            }
            c.path.resize(n);
        }
    }
    else if constexpr (Access::serialisable<U>)
    {
        expectObject(j, c);
        if (j.find("$ref"))
            fail(c, "\"$ref\" is only allowed for pointer / weak_ptr fields and repeated shared_ptr occurrences");
        PathGuard g(c);
        if (const Json* idj = j.find("$id"))
        {
            if (c.unstable) fail(c, "\"$id\" inside a std::set element or map key cannot be referenced");
            const std::int64_t id = readId(*idj, c);
            Entry e;
            e.ptr = static_cast<void*>(&out);
            if (!c.objects.emplace(std::make_pair(std::type_index(typeid(U)), id), e).second)
                fail(c, "duplicate \"$id\": " + std::to_string(id));
        }
        std::vector<const char*> seen;
        DecodeVisitor visitor{&j, &c, &seen};
        Access::visit(out, visitor);
        if (c.opt.strictUnknown)
        {
            for (const auto& kv : j.asObject())
            {
                if (kv.first == "$id") continue;
                bool known = false;
                for (const char* s : seen)
                    if (kv.first == s) { known = true; break; }
                if (!known) fail(c, "unknown field \"" + kv.first + "\"");
            }
        }
    }
    else
    {
        static_assert(dependentFalse<U>,
                      "cpp2json: unsupported type. Add CPP2JSON_FIELDS to the class or specialise cpp2json::Adapter.");
    }
}

// Writes with reference support (two passes only when the graph contains references / repeated shared_ptrs).
template <class T>
Json encodeTop(const T& value)
{
    Ctx c;
    Json j = encode(value, c);
    if (!c.refsSeen) return j;
    c.startSecondPass();
    j = encode(value, c);
    for (const auto& use : c.refUses)
        if (!c.ownedSeen.count(use.first))
            throw Error(use.second + ": reference target is not owned by any object in the serialised graph "
                                     "(it must be held by value / unique_ptr / shared_ptr under the root, and not "
                                     "inside a std::set or map key)");
    return j;
}

// Reads and then patches references. *usedIds tells whether the document contained ids/references.
template <class T>
void decodeTop(const Json& j, T& out, const Options& opt, bool* usedIds)
{
    Ctx c;
    c.opt = opt;
    decode(j, out, c);
    if (usedIds) *usedIds = !c.objects.empty() || !c.pending.empty();
    resolvePending(c);
}

} // namespace detail

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

// Value <-> DOM (useful inside Adapter specialisations).
template <class T>
Json to_value(const T& value)
{
    return detail::encodeTop(value);
}

template <class T>
void from_value(const Json& j, T& out, const Options& opt = {})
{
    detail::decodeTop(j, out, opt, nullptr);
}

// indent < 0: compact; otherwise pretty printed with that many spaces.
template <class T>
std::string to_json(const T& value, int indent = -1)
{
    return dump(to_value(value), indent);
}

// Throws cpp2json::Error (with a "$.path.to.field" prefix) on malformed JSON or mismatched types.
// Basic guarantee: if it throws, `out` may be partially updated; use the returning overload when that matters.
template <class T>
void from_json(std::string_view text, T& out, const Options& opt = {})
{
    from_value(parse(text), out, opt);
}

template <class T>
T from_json(std::string_view text, const Options& opt = {})
{
    T result{};
    from_json(text, result, opt);
    return result;
}

template <class T>
bool try_from_json(std::string_view text, T& out, std::string* error = nullptr, const Options& opt = {})
{
    try
    {
        const Json j = parse(text);
        T tmp{};
        bool usedIds = false;
        detail::decodeTop(j, tmp, opt, &usedIds);
        // Documents with references point into the decoded objects, so they must be decoded where they will
        // live (a moved-from temporary would leave them dangling).
        if (usedIds) detail::decodeTop(j, out, opt, nullptr);
        else out = std::move(tmp);
        return true;
    }
    catch (const std::exception& e)
    {
        if (error) *error = e.what();
        return false;
    }
}

template <class T>
void save_file(const std::filesystem::path& path, const T& value, int indent = 2)
{
    const std::string text = to_json(value, indent);
    const std::filesystem::path tmp = path.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) throw Error("cannot open " + tmp.string() + " for writing");
        f << text << '\n';
        f.flush();
        if (!f) throw Error("write failed: " + tmp.string());
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec)
    {
        std::filesystem::remove(tmp, ec);
        throw Error("cannot replace " + path.string());
    }
}

template <class T>
void load_file(const std::filesystem::path& path, T& out, const Options& opt = {})
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw Error("cannot open " + path.string());
    std::stringstream ss;
    ss << f.rdbuf();
    from_json(ss.str(), out, opt);
}

} // namespace cpp2json

// ---------------------------------------------------------------------------
// Compatibility layer: the macros / methods of the original cpp2json.h so existing
// code (see main.cpp) compiles unchanged.
// ---------------------------------------------------------------------------
class Cpp2JsonSerialisable
{
};

#define CPP2JSON_DECLARE_BASE_CLASS(BaseClassName) CPP2JSON_BASES(BaseClassName)

#define CPP2JSON_SERIALISATION(...)                                                             \
    CPP2JSON_FIELDS(__VA_ARGS__)                                                                \
    std::string Cpp2JsonGetSerialisationString() const { return ::cpp2json::to_json(*this); }   \
    void Cpp2JsonDeserialise(const std::string& cpp2jsonText) { ::cpp2json::from_json(cpp2jsonText, *this); }
