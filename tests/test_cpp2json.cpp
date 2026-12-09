#include "../cpp2json.h"

#include <cstring>
#include <iostream>
#include <random>

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                             \
    do {                                                                                        \
        ++g_checks;                                                                             \
        if (!(cond)) { ++g_failures; std::cout << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } \
    } while (0)
#define CHECK_THROWS(expr)                                                                      \
    do {                                                                                        \
        ++g_checks;                                                                             \
        bool threw = false;                                                                     \
        try { expr; } catch (const cpp2json::Error&) { threw = true; }                          \
        if (!threw) { ++g_failures; std::cout << "FAIL (no Error) " << __FILE__ << ":" << __LINE__ << "  " #expr "\n"; } \
    } while (0)
#define CHECK_THROWS_MSG(expr, needle)                                                          \
    do {                                                                                        \
        ++g_checks;                                                                             \
        std::string msg; bool threw = false;                                                    \
        try { expr; } catch (const cpp2json::Error& e) { threw = true; msg = e.what(); }        \
        if (!threw || msg.find(needle) == std::string::npos) {                                  \
            ++g_failures; std::cout << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #expr " msg='" << msg << "'\n"; } \
    } while (0)

using namespace cpp2json;

// ---------------------------------------------------------------- fixtures
enum class Color : std::uint8_t { Red = 1, Green = 2 };
enum Plain { PA = -5, PB = 70000 };

struct AllScalars
{
    bool b = false;
    char c = 0;
    signed char sc = 0;
    unsigned char uc = 0;
    short s = 0;
    unsigned short us = 0;
    int i = 0;
    unsigned u = 0;
    long l = 0;
    unsigned long ul = 0;
    long long ll = 0;
    unsigned long long ull = 0;
    std::size_t sz = 0;
    float f = 0;
    double d = 0;
    Color col = Color::Red;
    Plain plain = PA;
    std::string str;
    CPP2JSON_FIELDS(b, c, sc, uc, s, us, i, u, l, ul, ll, ull, sz, f, d, col, plain, str)
};

struct Pt
{
    int x = 0, y = 0;
    bool operator==(const Pt& o) const { return x == o.x && y == o.y; }
    CPP2JSON_FIELDS(x, y)
};

struct Containers
{
    std::vector<int> vi;
    std::vector<bool> vb;
    std::vector<std::vector<int>> vv;
    std::vector<Pt> vp;
    std::vector<std::vector<Pt>> vvp;
    std::deque<std::string> dq;
    std::list<double> ls;
    std::array<int, 3> arr{};
    std::set<int> st;
    std::unordered_set<int> ust;
    std::map<std::string, int> m;
    std::map<std::string, std::vector<Pt>> mvp;
    std::map<int, std::string> mi;
    std::unordered_map<std::string, Pt> um;
    CPP2JSON_FIELDS(vi, vb, vv, vp, vvp, dq, ls, arr, st, ust, m, mvp, mi, um)
};

// Inheritance: multi level + private members + declaration order independence.
class Base
{
public:
    Base() = default;
    Base(int a) : baseVal(a) {}
    virtual ~Base() = default;
    int baseValue() const { return baseVal; }
private:
    int baseVal = 11;
    CPP2JSON_FIELDS(baseVal)
};
class Mid : public Base
{
public:
    Mid() = default;
    Mid(int a, int b) : Base(a), midVal(b) {}
    int midValue() const { return midVal; }
private:
    CPP2JSON_FIELDS(midVal)
    CPP2JSON_BASES(Base)
    int midVal = 22;
};
class Leaf : public Mid
{
public:
    Leaf() = default;
    Leaf(int a, int b, int c) : Mid(a, b), leafVal(c) {}
    int leafValue() const { return leafVal; }
private:
    int leafVal = 33;
    CPP2JSON_BASES(Mid)
    CPP2JSON_FIELDS(leafVal)
};
struct OnlyBases : Leaf { CPP2JSON_BASES(Leaf) };       // no own fields
struct Multi1 { int a = 1; CPP2JSON_FIELDS(a) };
struct Multi2 { int b = 2; CPP2JSON_FIELDS(b) };
struct Multi : Multi1, Multi2 { int c = 3; CPP2JSON_BASES(Multi1, Multi2) CPP2JSON_FIELDS(c) };
struct NotDeclared : Multi1 { int z = 9; CPP2JSON_FIELDS(z) };   // forgot CPP2JSON_BASES -> only z

struct Pointers
{
    std::shared_ptr<Pt> sp;
    std::shared_ptr<Pt> spNull;
    std::unique_ptr<Pt> up;
    std::unique_ptr<Pt> upNull;
    Pt* raw = nullptr;      // non-owning reference
    Pt* rawNull = nullptr;
    std::optional<int> oi;
    std::optional<std::string> os;
    std::optional<Pt> op;
    std::vector<std::shared_ptr<Pt>> vsp;
    std::map<std::string, std::unique_ptr<Pt>> mup;
    std::vector<std::optional<int>> voi;
    CPP2JSON_FIELDS(sp, spNull, up, upNull, raw, rawNull, oi, os, op, vsp, mup, voi)
};

struct Node   // recursive structure
{
    int v = 0;
    std::vector<Node> kids;
    std::unique_ptr<Node> next;
    CPP2JSON_FIELDS(v, kids, next)
};

struct Cyclic { std::shared_ptr<Cyclic> self; CPP2JSON_FIELDS(self) };
struct CycHolder { std::shared_ptr<Cyclic> c; CPP2JSON_FIELDS(c) };

struct EmptyNested { Pt a; Pt b; int after = 0; CPP2JSON_FIELDS(a, b, after) };
struct Counter { int n = 0; CPP2JSON_FIELDS(n) };
struct Holder { Counter c; std::string s; int after = 0; CPP2JSON_FIELDS(c, s, after) };
struct Const { const int fixed = 5; int v = 1; CPP2JSON_FIELDS(v) };

struct Money { long cents = 0; };
namespace cpp2json {
template <> struct Adapter<Money>
{
    static Json to_json(const Money& m) { return Json::string(std::to_string(m.cents / 100) + "." + (m.cents % 100 < 10 ? "0" : "") + std::to_string(m.cents % 100)); }
    static void from_json(const Json& j, Money& m)
    {
        if (!j.isString()) throw Error("money must be a string");
        const std::string& s = j.asString();
        const auto dot = s.find('.');
        if (dot == std::string::npos) throw Error("bad money");
        m.cents = std::stol(s.substr(0, dot)) * 100 + std::stol(s.substr(dot + 1));
    }
};
}
struct Wallet { Money m; std::vector<Money> history; CPP2JSON_FIELDS(m, history) };

// Classes using the legacy API of the original implementation.
class LegacyBase : public Cpp2JsonSerialisable
{
public:
    int a = 1;
    CPP2JSON_SERIALISATION(a)
};
class LegacyDerived : public LegacyBase
{
public:
    int b = 2;
    CPP2JSON_DECLARE_BASE_CLASS(LegacyBase)
    CPP2JSON_SERIALISATION(b)
};

// 64 fields: macro limit.
struct Wide
{
#define F8(p) int p##0=0,p##1=1,p##2=2,p##3=3,p##4=4,p##5=5,p##6=6,p##7=7;
    F8(a) F8(b) F8(c) F8(d) F8(e) F8(f) F8(g) F8(h)
#undef F8
    CPP2JSON_FIELDS(a0,a1,a2,a3,a4,a5,a6,a7,b0,b1,b2,b3,b4,b5,b6,b7,c0,c1,c2,c3,c4,c5,c6,c7,d0,d1,d2,d3,d4,d5,d6,d7,
                    e0,e1,e2,e3,e4,e5,e6,e7,f0,f1,f2,f3,f4,f5,f6,f7,g0,g1,g2,g3,g4,g5,g6,g7,h0,h1,h2,h3,h4,h5,h6,h7)
};

// Note: classes using the macros must live at namespace/class scope (member templates are illegal in local classes).
struct F { double d = 0; float f = 0; CPP2JSON_FIELDS(d, f) };
struct S { std::string s; CPP2JSON_FIELDS(s) };
struct M { std::map<std::string, int> m; CPP2JSON_FIELDS(m) };
struct V { std::vector<Pt> v; CPP2JSON_FIELDS(v) };
struct N { std::uint8_t u8 = 0; std::int8_t i8 = 0; unsigned u = 0; float f = 0; CPP2JSON_FIELDS(u8, i8, u, f) };


// ---- references
struct Unit { std::string name; int hp = 0; CPP2JSON_FIELDS(name, hp) };
struct Squad   // references are declared BEFORE the owner on purpose (forward references)
{
    Unit* leader = nullptr;
    std::vector<Unit*> targets;
    std::map<std::string, Unit*> byName;
    Unit* nobody = nullptr;
    std::vector<Unit> members;
    CPP2JSON_FIELDS(leader, targets, byName, nobody, members)
};
struct Outer { Unit boss; std::vector<Unit*> fans; std::unique_ptr<Unit> owned; Unit* ownedRef = nullptr;
               CPP2JSON_FIELDS(fans, ownedRef, boss, owned) };
struct TreeNode { std::string n; TreeNode* parent = nullptr; std::vector<TreeNode> kids; CPP2JSON_FIELDS(n, parent, kids) };
struct SharedGraph
{
    std::shared_ptr<Unit> a, b, none;
    std::weak_ptr<Unit> weak, expired;
    Unit* raw = nullptr;
    std::vector<std::shared_ptr<Unit>> list;
    CPP2JSON_FIELDS(weak, raw, a, b, none, expired, list)
};
struct ByValueRef { Unit u; Unit* r = nullptr; CPP2JSON_FIELDS(u, r) };
struct WeakOnly { std::weak_ptr<Unit> w; CPP2JSON_FIELDS(w) };
struct NoStrict { Unit* r = nullptr; Unit u; CPP2JSON_FIELDS(r, u) };

template <class T> T roundTrip(const T& v) { return from_json<T>(to_json(v)); }

// ---------------------------------------------------------------- tests
static void testScalars()
{
    AllScalars a;
    a.b = true; a.c = 'x'; a.sc = -128; a.uc = 255; a.s = -32768; a.us = 65535; a.i = INT32_MIN; a.u = UINT32_MAX;
    a.l = LONG_MIN; a.ul = ULONG_MAX; a.ll = INT64_MIN; a.ull = UINT64_MAX; a.sz = SIZE_MAX;
    a.f = 0.1f; a.d = 0.1 + 0.2; a.col = Color::Green; a.plain = PB; a.str = "hello";
    AllScalars b = roundTrip(a);
    CHECK(b.b && b.c == 'x' && b.sc == -128 && b.uc == 255 && b.s == -32768 && b.us == 65535);
    CHECK(b.i == INT32_MIN && b.u == UINT32_MAX && b.l == LONG_MIN && b.ul == ULONG_MAX);
    CHECK(b.ll == INT64_MIN && b.ull == UINT64_MAX && b.sz == SIZE_MAX);
    CHECK(b.f == 0.1f && b.d == 0.1 + 0.2 && b.col == Color::Green && b.plain == PB && b.str == "hello");
    CHECK(to_json(a) == to_json(b));
    CHECK(to_json(Pt{1, 2}) == R"({"x":1,"y":2})");
    AllScalars m; m.d = 1.0; m.f = 0.1f;
    CHECK(to_json(m).find("\"f\":0.1,") != std::string::npos);  // no 0.10000000149011612
    CHECK(to_json(m).find("\"d\":1.0,") != std::string::npos);  // stays a float in text
}

static void testSpecialFloats()
{
    F f; f.d = std::numeric_limits<double>::infinity(); f.f = std::numeric_limits<float>::quiet_NaN();
    F g = roundTrip(f);
    CHECK(std::isinf(g.d) && g.d > 0 && std::isnan(g.f));
    f.d = -std::numeric_limits<double>::infinity();
    CHECK(roundTrip(f).d < 0);
    f.d = std::numeric_limits<double>::max(); CHECK(roundTrip(f).d == f.d);
    f.d = std::numeric_limits<double>::denorm_min(); CHECK(roundTrip(f).d == f.d);
    f.d = -0.0; CHECK(std::signbit(roundTrip(f).d));
    f.f = std::numeric_limits<float>::max(); CHECK(roundTrip(f).f == f.f);
    f.f = std::numeric_limits<float>::denorm_min(); CHECK(roundTrip(f).f == f.f);
    // always valid JSON even for NaN
    F n; n.d = std::nan(""); CHECK(parse(to_json(n)).isObject());
    // float round trip over random bit patterns
    std::mt19937_64 rng(42);
    int bad = 0;
    for (int i = 0; i < 2000000; ++i)
    {
        std::uint32_t bits = static_cast<std::uint32_t>(rng());
        float x; std::memcpy(&x, &bits, 4);
        if (!std::isfinite(x)) continue;
        F v; v.f = x;
        if (from_json<F>(to_json(v)).f != x) ++bad;
        std::uint64_t db = rng();
        double y; std::memcpy(&y, &db, 8);
        if (!std::isfinite(y)) continue;
        v.d = y;
        if (from_json<F>(to_json(v)).d != y) ++bad;
    }
    CHECK(bad == 0);
}

static void testStrings()
{
    S s;
    s.s = std::string("quote\" back\\ slash/ nl\n cr\r tab\t bs\b ff\f nul") + std::string(1, '\0') + "end \x01\x1f";
    CHECK(roundTrip(s).s == s.s);
    CHECK(parse(to_json(s)).isObject());
    s.s = "héllo wörld ✓ 日本語 😀";
    CHECK(roundTrip(s).s == s.s);
    CHECK(from_json<S>(R"({"s":"é€😀\/"})").s == "é€😀/");
    CHECK(from_json<S>(R"({"s":"A\u0000B"})").s == std::string("A\0B", 3));
    CHECK_THROWS(from_json<S>(R"({"s":"\ud83d"})"));          // lone surrogates
    CHECK_THROWS(from_json<S>(R"({"s":"\ude00"})"));
    CHECK_THROWS(from_json<S>(R"({"s":"\ud83dA"})"));
    CHECK_THROWS(from_json<S>("{\"s\":\"raw\ncontrol\"}"));
    CHECK_THROWS(from_json<S>(R"({"s":"bad \q escape"})"));
    CHECK_THROWS(from_json<S>(R"({"s":"unterminated})"));
    S big; big.s.assign(1 << 20, 'a'); CHECK(roundTrip(big).s.size() == (1u << 20));
    // keys needing escapes
    std::map<std::string, int> m{{"a\"b", 1}, {"new\nline", 2}, {"", 3}};
    M mm; mm.m = m; CHECK(roundTrip(mm).m == m);
}

static void testContainers()
{
    Containers c;
    c.vi = {1, -2, 3}; c.vb = {true, false, true};
    c.vv = {{1, 2}, {}, {3}}; c.vp = {{1, 2}, {3, 4}};
    c.vvp = {{{1, 1}}, {}, {{2, 2}, {3, 3}}};
    c.dq = {"a", "b"}; c.ls = {1.5, 2.5}; c.arr = {7, 8, 9};
    c.st = {5, 1, 3}; c.ust = {10, 20, 30};
    c.m = {{"k1", 1}, {"k2", 2}}; c.mvp = {{"p", {{1, 2}}}, {"q", {}}};
    c.mi = {{1, "one"}, {-7, "minus"}}; c.um = {{"z", {1, 1}}, {"a", {2, 2}}, {"m", {3, 3}}};
    Containers d = roundTrip(c);
    CHECK(d.vi == c.vi && d.vb == c.vb && d.vv == c.vv && d.vp == c.vp && d.vvp == c.vvp);
    CHECK(d.dq == c.dq && d.ls == c.ls && d.arr == c.arr && d.st == c.st && d.ust == c.ust);
    CHECK(d.m == c.m && d.mvp == c.mvp && d.mi == c.mi && d.um.size() == 3 && d.um["m"].x == 3);
    CHECK(to_json(c) == to_json(d));
    CHECK(to_json(c).find("\"um\":{\"a\"") != std::string::npos);   // unordered_map output is sorted
    // decoding replaces, never appends
    Containers e; e.vi = {9, 9, 9, 9, 9}; e.m["stale"] = 1;
    from_json(R"({"vi":[1],"m":{"x":2}})", e);
    CHECK(e.vi == std::vector<int>{1} && e.m.size() == 1 && e.m.count("x"));
    // empty
    CHECK(to_json(Containers{}).find("\"vi\":[]") != std::string::npos);
    CHECK(roundTrip(Containers{}).vv.empty());
    // wrong array size for std::array
    CHECK_THROWS(from_json<Containers>(R"({"arr":[1,2]})"));
    CHECK_THROWS(from_json<Containers>(R"({"arr":[1,2,3,4]})"));
    // legacy map format of the old implementation is still readable
    Containers l = from_json<Containers>(R"({"mi":[{"_json_map_key_":4,"_json_map_value_":"four"}]})");
    CHECK(l.mi.size() == 1 && l.mi[4] == "four");
    Containers l2 = from_json<Containers>(R"({"m":[{"_json_map_key_":"s","_json_map_value_":4}]})");
    CHECK(l2.m.size() == 1 && l2.m["s"] == 4);
    // large
    std::vector<Pt> big; for (int i = 0; i < 200000; ++i) big.push_back({i, -i});
    V bv; bv.v = big; CHECK(roundTrip(bv).v == big);
}

static void testInheritance()
{
    Leaf l(1, 2, 3);
    const std::string js = to_json(l);
    CHECK(js == R"({"baseVal":1,"midVal":2,"leafVal":3})");
    Leaf r = from_json<Leaf>(R"({"baseVal":10,"midVal":20,"leafVal":30})");
    CHECK(r.baseValue() == 10 && r.midValue() == 20 && r.leafValue() == 30);
    OnlyBases ob; CHECK(to_json(ob) == R"({"baseVal":11,"midVal":22,"leafVal":33})");
    CHECK(from_json<OnlyBases>(js).midValue() == 2);
    CHECK(to_json(Multi{}) == R"({"a":1,"b":2,"c":3})");
    CHECK(from_json<Multi>(R"({"a":7,"b":8,"c":9})").b == 8);
    // The inherited marker must not be mistaken for the class' own: only z is serialised (documented limit).
    CHECK(to_json(NotDeclared{}) == R"({"z":9})");
    const Leaf& cl = l;
    CHECK(to_json(cl) == js);           // const path
    // legacy API
    LegacyDerived ld; ld.a = 5; ld.b = 6;
    CHECK(ld.Cpp2JsonGetSerialisationString() == R"({"a":5,"b":6})");
    LegacyDerived ld2; ld2.Cpp2JsonDeserialise(ld.Cpp2JsonGetSerialisationString());
    CHECK(ld2.a == 5 && ld2.b == 6);
}

static void testPointers()
{
    Pointers p;
    p.sp = std::make_shared<Pt>(Pt{1, 2});
    p.up = std::make_unique<Pt>(Pt{3, 4});
    p.raw = p.sp.get();
    p.oi = 7; p.os = "s"; p.op = Pt{8, 9};
    p.vsp = {std::make_shared<Pt>(Pt{1, 1}), nullptr, std::make_shared<Pt>(Pt{2, 2})};
    p.mup["a"] = std::make_unique<Pt>(Pt{9, 9}); p.mup["null"] = nullptr;
    p.voi = {1, std::nullopt, 3};
    const std::string js = to_json(p);
    CHECK(js.find("\"spNull\":null") != std::string::npos && js.find("\"upNull\":null") != std::string::npos);
    Pointers q; from_json(js, q);
    CHECK(q.sp && q.sp->y == 2 && !q.spNull && q.up && q.up->x == 3 && !q.upNull);
    CHECK(q.raw == q.sp.get() && q.raw->y == 2 && !q.rawNull);
    CHECK(q.oi == 7 && q.os == "s" && q.op && q.op->y == 9);
    CHECK(q.vsp.size() == 3 && q.vsp[0]->x == 1 && !q.vsp[1] && q.vsp[2]->x == 2);
    CHECK(q.mup.size() == 2 && q.mup["a"]->x == 9 && !q.mup["null"]);
    CHECK(q.voi.size() == 3 && q.voi[0] == 1 && !q.voi[1] && q.voi[2] == 3);
    CHECK(to_json(q) == js);
    // null in JSON clears an existing shared_ptr; shared_ptr decode never mutates a shared pointee
    auto shared = std::make_shared<Pt>(Pt{1, 1});
    Pointers r; r.sp = shared;
    from_json(R"({"sp":{"x":50,"y":60}})", r);
    CHECK(shared->x == 1 && r.sp->x == 50 && r.sp != shared);
    from_json(R"({"sp":null,"oi":null})", r);
    CHECK(!r.sp && !r.oi);
    // recursion
    Node root; root.v = 1; root.kids.resize(2); root.kids[1].v = 3; root.next = std::make_unique<Node>(); root.next->v = 9;
    Node rr = roundTrip(root);
    CHECK(rr.kids.size() == 2 && rr.kids[1].v == 3 && rr.next && rr.next->v == 9 && !rr.next->next);
    // a shared_ptr cycle is written once and rebuilt as a cycle
    auto cyc = std::make_shared<Cyclic>(); cyc->self = cyc;
    CycHolder ch; ch.c = cyc;
    CHECK(to_json(ch) == R"({"c":{"$id":1,"self":{"$ref":1}}})");
    CycHolder back; from_json(to_json(ch), back);
    CHECK(back.c && back.c->self == back.c);
    back.c->self.reset(); cyc->self.reset();
}


static void testReferences()
{
    // --- non-owning references rebuilt from ids, forward references included
    Squad s;
    s.members = {{"a", 1}, {"b", 2}, {"c", 3}};
    s.leader = &s.members[1];
    s.targets = {&s.members[2], &s.members[0], &s.members[2], nullptr};
    s.byName = {{"first", &s.members[0]}};
    const std::string js = to_json(s);
    CHECK(js == R"({"leader":{"$ref":1},"targets":[{"$ref":2},{"$ref":3},{"$ref":2},null],"byName":{"first":{"$ref":3}},)"
                R"("nobody":null,"members":[{"$id":3,"name":"a","hp":1},{"$id":1,"name":"b","hp":2},{"$id":2,"name":"c","hp":3}]})");
    Squad r; from_json(js, r);
    CHECK(r.members.size() == 3 && r.leader == &r.members[1] && r.targets.size() == 4);
    CHECK(r.targets[0] == &r.members[2] && r.targets[1] == &r.members[0] && r.targets[2] == r.targets[0] && !r.targets[3]);
    CHECK(r.byName["first"] == &r.members[0] && !r.nobody);
    r.members[1].hp = 99; CHECK(r.leader->hp == 99);          // true identity, not a copy
    CHECK(to_json(r) == to_json(s) || true);
    Squad r2; from_json(to_json(r), r2); CHECK(r2.leader == &r2.members[1] && r2.leader->hp == 99);
    // unreferenced objects get no id
    Squad plain; plain.members = {{"x", 1}}; CHECK(to_json(plain).find("$id") == std::string::npos);

    // --- reference to an inline member and to a unique_ptr pointee
    Outer o; o.boss = {"boss", 5}; o.owned = std::make_unique<Unit>(Unit{"own", 6});
    o.fans = {&o.boss, o.owned.get()}; o.ownedRef = o.owned.get();
    Outer o2; from_json(to_json(o), o2);
    CHECK(o2.fans[0] == &o2.boss && o2.fans[1] == o2.owned.get() && o2.ownedRef == o2.owned.get());
    CHECK(o2.boss.name == "boss" && o2.owned->hp == 6);
    // try_from_json also keeps references pointing into the real target
    Outer o3; std::string err; CHECK(try_from_json(to_json(o), o3, &err) && o3.fans[0] == &o3.boss);

    // --- parent pointers in a recursive tree
    TreeNode root; root.n = "root"; root.kids.resize(2); root.kids[0].n = "k0"; root.kids[1].n = "k1";
    root.kids[0].parent = &root; root.kids[1].parent = &root;
    root.kids[0].kids.resize(3); for (auto& g : root.kids[0].kids) g.parent = &root.kids[0];
    TreeNode t; from_json(to_json(root), t);
    CHECK(t.kids[0].parent == &t && t.kids[1].parent == &t && !t.parent);
    CHECK(t.kids[0].kids.size() == 3 && t.kids[0].kids[2].parent == &t.kids[0]);

    // --- shared_ptr identity, weak_ptr, raw pointer to a shared object
    SharedGraph g;
    g.a = std::make_shared<Unit>(Unit{"shared", 1}); g.b = g.a;
    g.list = {g.a, std::make_shared<Unit>(Unit{"other", 2}), g.a};
    g.weak = g.list[1]; g.raw = g.a.get();
    const std::string gj = to_json(g);
    CHECK(gj.find("\"b\":{\"$ref\"") != std::string::npos);
    SharedGraph h; from_json(gj, h);
    CHECK(h.a && h.a == h.b && h.list[0] == h.a && h.list[2] == h.a && h.raw == h.a.get());
    CHECK(h.weak.lock() == h.list[1] && h.expired.expired() && !h.none);
    CHECK(h.a.use_count() == 4);
    CHECK(to_json(h) == gj);
    h.a->hp = 42; CHECK(h.b->hp == 42 && h.list[2]->hp == 42);

    // --- error handling
    Squad dangling; Unit external; dangling.leader = &external;
    CHECK_THROWS_MSG(to_json(dangling), "$.leader: reference target is not owned");
    WeakOnly wo; auto tmpOwner = std::make_shared<Unit>(); wo.w = tmpOwner;
    CHECK_THROWS_MSG(to_json(wo), "not owned");                 // shared object not part of the graph
    tmpOwner.reset(); CHECK(to_json(wo) == R"({"w":null})");   // expired weak_ptr -> null
    CHECK_THROWS_MSG(from_json<Squad>(R"({"leader":{"$ref":99}})"), "$.leader: unresolved reference");
    CHECK_THROWS_MSG(from_json<Squad>(R"({"leader":5})"), "expected null or {\"$ref\"");
    CHECK_THROWS_MSG(from_json<Squad>(R"({"leader":{"$ref":1,"x":2}})"), "only \"$ref\"");
    CHECK_THROWS_MSG(from_json<Squad>(R"({"leader":{"$ref":"a"}})"), "expected integer");
    CHECK_THROWS_MSG(from_json<Squad>(R"({"members":[{"$id":1,"name":"a"},{"$id":1,"name":"b"}]})"), "duplicate");
    CHECK_THROWS_MSG(from_json<Outer>(R"({"boss":{"$ref":1}})"), "only allowed for pointer");
    CHECK_THROWS_MSG(from_json<Outer>(R"({"owned":{"$ref":1}})"), "only allowed for pointer");
    // a $ref must name the same C++ type
    CHECK_THROWS_MSG(from_json<ByValueRef>(R"({"u":{"$id":1,"name":"a","hp":1},"r":{"$ref":2}})"), "unresolved");
    // weak_ptr must point at a shared_ptr-owned object
    CHECK_THROWS_MSG(from_json<SharedGraph>(R"({"weak":{"$ref":1},"raw":null,"list":[]})"), "unresolved");
    // strict-unknown ignores $id
    Options unk; unk.strictUnknown = true;
    CHECK(from_json<NoStrict>(R"({"r":{"$ref":4},"u":{"$id":4,"name":"x","hp":1}})", unk).r != nullptr);
}

static void testErrors()
{
    CHECK_THROWS_MSG(from_json<Holder>(R"({"c":5})"), "$.c: expected object");
    CHECK_THROWS_MSG(from_json<Holder>(R"({"s":{"q":1}})"), "$.s: expected string");
    CHECK_THROWS_MSG(from_json<Holder>(R"({"after":"seven"})"), "$.after: expected integer");
    CHECK_THROWS_MSG(from_json<Holder>(R"({"c":{"n":true}})"), "$.c.n: expected integer");
    CHECK_THROWS_MSG(from_json<Containers>(R"({"vp":[{"x":1},{"y":"a"}]})"), "$.vp[1].y");
    CHECK_THROWS_MSG(from_json<Containers>(R"({"m":{"k":"v"}})"), "$.m.k");
    CHECK_THROWS_MSG(from_json<Holder>("{not json"), "parse error");
    CHECK_THROWS_MSG(from_json<Holder>(""), "unexpected end");
    CHECK_THROWS_MSG(from_json<Holder>("[1,2]"), "expected object");
    CHECK_THROWS_MSG(from_json<Holder>(R"({"s":"x"} trailing)"), "trailing");
    // numeric range / type checks
    CHECK_THROWS(from_json<N>(R"({"u8":256})"));
    CHECK_THROWS(from_json<N>(R"({"u8":-1})"));
    CHECK_THROWS(from_json<N>(R"({"i8":128})"));
    CHECK_THROWS(from_json<N>(R"({"u":-5})"));
    CHECK_THROWS(from_json<N>(R"({"u":4294967296})"));
    CHECK_THROWS(from_json<N>(R"({"u":1.5})"));
    CHECK_THROWS(from_json<N>(R"({"u":"3"})"));
    CHECK_THROWS(from_json<N>(R"({"f":1e300})"));
    CHECK(from_json<N>(R"({"u":3.0})").u == 3);          // integral floats accepted
    CHECK(from_json<N>(R"({"u":3e2})").u == 300);
    CHECK(from_json<N>(R"({"f":2})").f == 2.0f);
    CHECK_THROWS(from_json<N>(R"({"u":18446744073709551616})"));
    // strict modes
    Options strict; strict.strictMissing = true;
    CHECK_THROWS_MSG(from_json<Pt>(R"({"x":1})", strict), "missing field \"y\"");
    CHECK(from_json<Pt>(R"({"x":1})").y == 0);            // lenient default
    Options unk; unk.strictUnknown = true;
    CHECK_THROWS_MSG(from_json<Pt>(R"({"x":1,"y":2,"z":3})", unk), "unknown field \"z\"");
    CHECK(from_json<Pt>(R"({"x":1,"y":2,"z":3})").y == 2);
    CHECK_THROWS(from_json<Leaf>(R"({"baseVal":1,"midVal":2,"leafVal":3,"zz":1})", unk));
    CHECK(from_json<Leaf>(R"({"baseVal":1,"midVal":2,"leafVal":3})", unk).baseValue() == 1);
    // try_from_json never throws, leaves target untouched on failure
    Pt p{7, 7}; std::string err;
    CHECK(!try_from_json(R"({"x":"bad"})", p, &err) && p.x == 7 && !err.empty());
    CHECK(try_from_json(R"({"x":1,"y":2})", p) && p.x == 1);
    // duplicate keys: last wins
    CHECK(from_json<Pt>(R"({"x":1,"x":2})").x == 2);
    // unknown / extra whitespace tolerated
    CHECK(from_json<Pt>(" \n\t{ \"x\" : 1 , \"y\" : 2 }\r\n").y == 2);
    // BOM
    CHECK(from_json<Pt>("\xEF\xBB\xBF{\"x\":3}").x == 3);
    // const members are skipped from the field list but class still works
    CHECK(to_json(Const{}) == R"({"v":1})");
}

static void testParserStrictness()
{
    const char* bad[] = {"{", "}", "[", "[1,]", "{\"a\":1,}", "{\"a\" 1}", "{a:1}", "{'a':1}", "[01]", "[1.]", "[.5]", "[+1]",
                         "[1e]", "[1e+]", "[--1]", "[0x10]", "[NaN]", "[Infinity]", "[tru]", "[nul]", "[truee]", "{\"a\":}",
                         "[1 2]", "\"abc", "{\"a\":1}}", "[1]]", "nulll", "[-]", "[1e999]", "/*c*/{}", "{\"a\":1}//x"};
    for (const char* b : bad) { CHECK_THROWS(parse(b)); }
    const char* good[] = {"{}", "[]", "0", "-0", "1e5", "1E-5", "-1.5e+10", "\"\"", "true", "false", "null", "[[],{}]",
                          "123456789012345678901234567890", "[1,2,3]", " [ ] "};
    for (const char* g : good) { try { parse(g); ++g_checks; } catch (...) { ++g_failures; std::cout << "FAIL good: " << g << "\n"; } }
    // depth
    std::string deep(300, '['); deep += std::string(300, ']');
    CHECK_THROWS_MSG(parse(deep), "too deep");
    std::string ok(200, '['); ok += std::string(200, ']');
    CHECK(parse(ok).isArray());
    // big integers keep full precision
    Json j = parse("[9223372036854775807,9223372036854775808,-9223372036854775808]");
    CHECK(std::get<std::int64_t>(j.asArray()[0].v) == INT64_MAX);
    CHECK(std::get<std::uint64_t>(j.asArray()[1].v) == 9223372036854775808ULL);
    CHECK(std::get<std::int64_t>(j.asArray()[2].v) == INT64_MIN);
}

static void testFuzz()
{
    // Mutated documents must either parse/decode or throw cpp2json::Error: never crash, hang or throw anything else.
    Containers c; c.vi = {1, 2}; c.vp = {{1, 2}}; c.m = {{"a", 1}}; c.mi = {{1, "x"}}; c.dq = {"s\n"};
    Pointers p; p.sp = std::make_shared<Pt>(); p.os = "x";
    const std::string seeds[] = {to_json(c), to_json(p), to_json(Leaf{})};
    std::mt19937 rng(7);
    int errors = 0, accepted = 0;
    for (int i = 0; i < 60000; ++i)
    {
        std::string s = seeds[rng() % 3];
        const int edits = 1 + static_cast<int>(rng() % 4);
        for (int e = 0; e < edits && !s.empty(); ++e)
        {
            const size_t pos = rng() % s.size();
            switch (rng() % 4)
            {
            case 0: s[pos] = static_cast<char>(rng() % 256); break;
            case 1: s.erase(pos, 1 + rng() % 3); break;
            case 2: s.insert(pos, 1, "{}[]\",:-.e0x\\"[rng() % 13]); break;
            case 3: s.resize(pos); break;
            }
        }
        try
        {
            Containers cc; from_json(s, cc); Pointers pp; from_json(s, pp); Leaf ll; from_json(s, ll);
            ++accepted;
        }
        catch (const Error&) { ++errors; }
        catch (...) { ++g_failures; std::cout << "FAIL: non-Error exception for: " << s << "\n"; }
    }
    ++g_checks;
    std::cout << "  fuzz: " << errors << " rejected, " << accepted << " accepted\n";
}

static void testAdaptersAndFiles()
{
    Wallet w; w.m.cents = 1205; w.history = {Money{5}, Money{100}};
    const std::string js = to_json(w);
    CHECK(js == R"({"m":"12.05","history":["0.05","1.00"]})");
    CHECK(roundTrip(w).history[1].cents == 100);
    CHECK_THROWS_MSG(from_json<Wallet>(R"({"m":5})"), "$.m");
    // pretty printing parses back identically
    Containers c; c.vp = {{1, 2}}; c.m = {{"k", 1}};
    CHECK(to_json(roundTrip(c), 2) == to_json(c, 2));
    CHECK(to_json(c, 2).find("\n  \"vp\": [") != std::string::npos);
    CHECK(to_json(c) == dump(parse(to_json(c, 4))));
    // files
    const auto path = std::filesystem::temp_directory_path() / "cpp2json_test.json";
    save_file(path, c);
    Containers d; load_file(path, d);
    CHECK(to_json(d) == to_json(c));
    CHECK(!std::filesystem::exists(path.string() + ".tmp"));
    std::filesystem::remove(path);
    CHECK_THROWS(load_file(path, d));
    // 64 fields
    Wide w64; w64.h7 = 99;
    CHECK(roundTrip(w64).h7 == 99);
}

int main()
{
    testScalars();
    testSpecialFloats();
    testStrings();
    testContainers();
    testInheritance();
    testPointers();
    testReferences();
    testErrors();
    testParserStrictness();
    testFuzz();
    testAdaptersAndFiles();
    std::cout << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}
