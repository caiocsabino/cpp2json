# cpp2json – new implementation

Single header (`cpp2json.h`), C++17, **no dependencies** (RapidJSON is gone: a small strict JSON parser/writer is built in).

```cpp
struct Position { float x = 0, y = 0;  CPP2JSON_FIELDS(x, y) };

struct Player : Character {                 // Character also uses CPP2JSON_FIELDS
    CPP2JSON_BASES(Character)               // flatten base-class fields into the same JSON object
    CPP2JSON_FIELDS(health, position, inventory)
    float health = 1; Position position; std::map<std::string, int> inventory;
};

std::string s = cpp2json::to_json(player);            // or to_json(player, 2) for pretty output
Player p      = cpp2json::from_json<Player>(s);       // throws cpp2json::Error("$.position.x: expected number, got string")
cpp2json::from_json(s, existing);                     // in place
cpp2json::try_from_json(s, existing, &errorText);     // no exceptions
cpp2json::save_file("p.json", player);  cpp2json::load_file("p.json", player);
```

The original macros (`CPP2JSON_SERIALISATION`, `CPP2JSON_DECLARE_BASE_CLASS`, `Cpp2JsonGetSerialisationString`, `Cpp2JsonDeserialise`, `Cpp2JsonSerialisable`) still exist, so `../main.cpp` compiles **unchanged**.

## Why this design
The fields are listed once, by the compiler-checked macro (a misspelled member is a compile error, private members work, no build step, no parsing of C++ by a script). A preprocessing script would need a real C++ parser (libclang) to be deterministic, which is a heavy dependency; C++26 static reflection is the eventual replacement for the macro, and the rest of the library would not change. Existing open-source options with the same idea are Boost.Describe / Boost.PFR (+ Boost.JSON), nlohmann `NLOHMANN_DEFINE_TYPE_INTRUSIVE`, cereal and reflect-cpp; none was a drop-in match for the "mark the class, get `save`/`load`" workflow with this API, hence this rewrite.

## Supported types
`bool`, all integer types (range-checked), `float`/`double` (shortest round-trip text, NaN/±Inf as `"NaN"`/`"Infinity"`/`"-Infinity"`), enums (as integers), `std::string` (full escaping, `\uXXXX` + surrogates), nested classes, `vector` (incl. `vector<bool>`, nested), `deque`, `list`, `array`, `set`, `unordered_set`, `map`/`unordered_map` (string key → JSON object; other keys → `[{"key":..,"value":..}]`; the old `_json_map_key_` layout is still readable), `optional`, `unique_ptr`, `shared_ptr` (identity preserved), `weak_ptr` and raw pointers (non-owning references, see below), any nesting of those, and custom types via `cpp2json::Adapter<T>`.

Behaviour: missing fields keep their current value (`Options::strictMissing` makes it an error), unknown fields are ignored (`strictUnknown` makes it an error), nulls → null pointers/empty optionals, containers are replaced not appended, `shared_ptr`/`unique_ptr` are always freshly allocated on load. Unordered containers are written sorted, so output is deterministic. Depth limit 256 (cyclic graphs raise an error instead of overflowing the stack).

## Non-owning references (raw pointers / `weak_ptr`)
A raw `T*` or `std::weak_ptr<T>` field is a *reference* to an object owned elsewhere in the same graph (by value, in a container, via `unique_ptr`/`shared_ptr`). The referenced object is written with a unique `"$id"`, the reference as `{"$ref": id}`; loading rebuilds the real pointer, so identity is preserved (`leader == &members[1]`). Forward references (reference declared before its owner) work. A `shared_ptr` reached twice is likewise written once and then as `$ref`, so shared ownership and `shared_ptr` cycles round-trip.
```json
{"leader":{"$ref":1},"members":[{"$id":1,"name":"b","hp":2}]}
```
Rules: objects are matched by (address, exact static type), a reference to something not owned inside the serialised root is an error at write time, an unresolved/mismatched `$ref` is an error at read time, `weak_ptr` must point at a `shared_ptr`-owned object, and objects inside `std::set` elements / non-string map keys cannot be referenced. Because pointers must stay valid, load into the final object (`from_json(s, obj)` / `try_from_json`); returning `from_json<T>()` relies on NRVO. **Change vs. the previous revision:** raw pointers no longer mean "owning, allocate with `new`".

## Known limits (by design)
- Classes must be at namespace/class scope (member templates are illegal in local classes). Up to any number of fields (tested to 100) per macro, ≥1 field (use `CPP2JSON_BASES` alone for field-less derived classes). Types must be default-constructible.
- **A derived class must repeat its bases in `CPP2JSON_BASES(...)`**; if forgotten, only its own fields are written (the C++ language gives no way to detect this). Base names with commas need a `using` alias; bases must be accessible.
- No polymorphic (`shared_ptr<Base>` holding a `Derived`) round trip: the static type is serialised.
- 
- Strings are passed through as bytes (UTF-8 is not validated). `char*`, `wchar_t` strings and `tuple`/`pair` are unsupported (compile-time error or adapter).
- On a failed in-place load the target may be partly updated (use the returning `from_json<T>` or `try_from_json`, which leaves the target untouched).

## Tests
`./run_tests.sh` builds `tests/test_cpp2json.cpp` (194 checks: every type, inheritance incl. 3 levels/multiple bases, pointers, recursion, cycles, error messages with paths, numeric ranges, 4M random float/double round trips, ~60k mutation-fuzz inputs, adapters, files, any number of fields (tested to 100)) with ASAN/UBSAN and with both float-conversion code paths, then compiles and runs the original `main.cpp`.

## Problems found in the old `cpp2json.h` (reproduced against RapidJSON)
| Issue | Effect |
|---|---|
| Strings not escaped on write | `He said "hi"\n` produces invalid JSON |
| `float` written with 6 digits (`%g`) | `0.3333…`/large floats don't round trip (`d=0.30000000000000004` → `0.3`) |
| Null `shared_ptr`/pointer member | segfault on both save and load |
| JSON type differs from C++ type (`"a":5` for an object, object for a string) | segfault, or an unbalanced parse stack so *later fields are lost* |
| `Get<T>()` on wrong JSON type | undefined behaviour (garbage value, e.g. `after = 1702258035`) |
| Malformed JSON | only an `assert`; with `NDEBUG` silently accepted |
| Derived class without `DECLARE_BASE_CLASS` | base fields silently dropped |
| `size_t`, `unsigned long`, `short`, enums, `char`, `optional`, `set`, `array`, `deque`, `unordered_*`, nested vectors | compile error or ambiguous overload |
| Out-of-range / negative-to-unsigned numbers | silently truncated or UB |
| `vector<T*>`/`map<K,T*>` | leaks; 100-field limit; no error context at all |
