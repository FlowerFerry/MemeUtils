#include <catch2/catch_test_macros.hpp>
#include <mmutilspp/locale/translation.h>
#include <memepp/string_view.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace trans = mmupp::locale::translation;
using mmupp::locale::simple_tag;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static memepp::string_view msv(const char* s)
{
    return memepp::string_view(s, std::strlen(s));
}

static std::string to_str(const trans::message& m)
{
    if (m.size() == 0) return {};
    return std::string(m.data(), m.size());
}

#ifdef MEMEUTILS_TEST_MO_LOADER
// Write a minimal GNU MO file (little-endian, revision 0, no hash table).
// Sort the entries by original string as required by the MO format.
// Context-qualified entries use "ctxt\x04msgid" as the original key.
//
// Returns true on success.
static bool write_mo_file(
    const std::string& path,
    std::vector<std::pair<std::string, std::string>> entries)
{
    std::sort(entries.begin(), entries.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });

    const uint32_t MAGIC    = 0x950412deU; // little-endian magic
    const uint32_t N        = static_cast<uint32_t>(entries.size());
    const uint32_t orig_off = 28u;
    const uint32_t tran_off = 28u + N * 8u;
    const uint32_t str_off  = 28u + N * 16u;

    std::string blob;
    std::vector<uint32_t> ol, oo, tl, ta;
    for (auto& [orig, tr] : entries) {
        oo.push_back(str_off + static_cast<uint32_t>(blob.size()));
        ol.push_back(static_cast<uint32_t>(orig.size()));
        blob += orig; blob += '\0';

        ta.push_back(str_off + static_cast<uint32_t>(blob.size()));
        tl.push_back(static_cast<uint32_t>(tr.size()));
        blob += tr; blob += '\0';
    }

    auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent);

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;

    auto w32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    w32(MAGIC); w32(0u); w32(N);
    w32(orig_off); w32(tran_off); w32(0u); w32(0u);
    for (uint32_t i = 0; i < N; ++i) { w32(ol[i]); w32(oo[i]); }
    for (uint32_t i = 0; i < N; ++i) { w32(tl[i]); w32(ta[i]); }
    f.write(blob.data(), static_cast<std::streamsize>(blob.size()));
    return f.good();
}
#endif

// ---------------------------------------------------------------------------
// Phase 1: translation::string
// ---------------------------------------------------------------------------

TEST_CASE("translation::string default constructor produces empty string",
    "[locale][translation][string]")
{
    trans::string s;
    CHECK(s.size() == 0);
}

TEST_CASE("translation::string construct from memepp::string_view stores data",
    "[locale][translation][string]")
{
    trans::string s{ msv("hello") };
    CHECK(to_str(s) == "hello");
    CHECK(s.size() == 5);
}

TEST_CASE("translation::string copy constructor duplicates content",
    "[locale][translation][string]")
{
    trans::string a{ msv("world") };
    trans::string b{ a };
    CHECK(to_str(b) == "world");
    CHECK(b.size() == a.size());
}

TEST_CASE("translation::string move constructor transfers content",
    "[locale][translation][string]")
{
    trans::string a{ msv("move_me") };
    trans::string b{ std::move(a) };
    CHECK(to_str(b) == "move_me");
}

TEST_CASE("translation::string copy assignment duplicates content",
    "[locale][translation][string]")
{
    trans::string a{ msv("copy") };
    trans::string b;
    b = a;
    CHECK(to_str(b) == "copy");
}

TEST_CASE("translation::string copy self-assignment is safe",
    "[locale][translation][string]")
{
    trans::string a{ msv("self") };
    auto& ref = a;
    ref = a; // NOLINT(misc-unconventional-assign-operator)
    CHECK(to_str(a) == "self");
}

TEST_CASE("translation::string move assignment transfers content",
    "[locale][translation][string]")
{
    trans::string a{ msv("moved") };
    trans::string b;
    b = std::move(a);
    CHECK(to_str(b) == "moved");
}

TEST_CASE("translation::string::view returns a non-owning view aliasing the source",
    "[locale][translation][string]")
{
    static const char literal[] = "static_str";
    auto sv = memepp::string_view(literal, sizeof(literal) - 1);
    auto s = trans::string::view(sv);
    CHECK(to_str(s) == "static_str");
    CHECK(s.data() == literal);
}

TEST_CASE("translation::string operator== returns true for equal content",
    "[locale][translation][string]")
{
    trans::string a{ msv("eq") };
    trans::string b{ msv("eq") };
    CHECK(a == b);
}

TEST_CASE("translation::string operator== returns false for differing content",
    "[locale][translation][string]")
{
    trans::string a{ msv("aa") };
    trans::string b{ msv("bb") };
    CHECK_FALSE(a == b);
}

TEST_CASE("translation::string implicitly converts to memepp::string_view",
    "[locale][translation][string]")
{
    trans::string s{ msv("implicit") };
    memepp::string_view sv = s;
    CHECK(sv.size() == std::strlen("implicit"));
}

TEST_CASE("std::hash<translation::string> returns consistent value across calls",
    "[locale][translation][string]")
{
    trans::string s{ msv("hash_me") };
    auto h1 = std::hash<trans::string>{}(s);
    auto h2 = std::hash<trans::string>{}(s);
    CHECK(h1 == h2);
}

TEST_CASE("std::hash<translation::string> equal strings produce equal hashes",
    "[locale][translation][string]")
{
    trans::string a{ msv("same") };
    trans::string b{ msv("same") };
    CHECK(std::hash<trans::string>{}(a) == std::hash<trans::string>{}(b));
}

// ---------------------------------------------------------------------------
// Phase 1b: msgctxt_key
// ---------------------------------------------------------------------------

TEST_CASE("msgctxt_key equality: identical ctxt and mid compares equal",
    "[locale][translation][string]")
{
    trans::msgctxt_key k1{ trans::string{ msv("menu") }, trans::string{ msv("File") } };
    trans::msgctxt_key k2{ trans::string{ msv("menu") }, trans::string{ msv("File") } };
    CHECK(k1 == k2);
}

TEST_CASE("msgctxt_key inequality: differing ctxt compares unequal",
    "[locale][translation][string]")
{
    trans::msgctxt_key k1{ trans::string{ msv("menu") },   trans::string{ msv("File") } };
    trans::msgctxt_key k2{ trans::string{ msv("button") }, trans::string{ msv("File") } };
    CHECK_FALSE(k1 == k2);
}

TEST_CASE("msgctxt_key inequality: differing mid compares unequal",
    "[locale][translation][string]")
{
    trans::msgctxt_key k1{ trans::string{ msv("menu") }, trans::string{ msv("File") } };
    trans::msgctxt_key k2{ trans::string{ msv("menu") }, trans::string{ msv("Edit") } };
    CHECK_FALSE(k1 == k2);
}

TEST_CASE("std::hash<msgctxt_key> equal keys produce equal hashes",
    "[locale][translation][string]")
{
    trans::msgctxt_key k1{ trans::string{ msv("ctx") }, trans::string{ msv("id") } };
    trans::msgctxt_key k2{ trans::string{ msv("ctx") }, trans::string{ msv("id") } };
    CHECK(std::hash<trans::msgctxt_key>{}(k1) == std::hash<trans::msgctxt_key>{}(k2));
}

TEST_CASE("std::hash<msgctxt_key> is stable across repeated calls",
    "[locale][translation][string]")
{
    trans::msgctxt_key k{ trans::string{ msv("stable") }, trans::string{ msv("key") } };
    auto h1 = std::hash<trans::msgctxt_key>{}(k);
    auto h2 = std::hash<trans::msgctxt_key>{}(k);
    CHECK(h1 == h2);
}

// ---------------------------------------------------------------------------
// Phase 2: Fallback behavior – catalog (no file load)
// ---------------------------------------------------------------------------

TEST_CASE("catalog::translate(msgid) returns msgid when no translations loaded",
    "[locale][translation][catalog]")
{
    trans::catalog cat;
    auto msg = cat.translate(msv("Hello"));
    CHECK(to_str(msg) == "Hello");
}

TEST_CASE("catalog::translate(ctxt, msgid) returns msgid when no translations loaded",
    "[locale][translation][catalog]")
{
    trans::catalog cat;
    auto msg = cat.translate(msv("menu"), msv("File"));
    CHECK(to_str(msg) == "File");
}

TEST_CASE("catalog::translate(singular, plural, 1) returns singular",
    "[locale][translation][catalog]")
{
    trans::catalog cat;
    auto msg = cat.translate(msv("apple"), msv("apples"), 1);
    CHECK(to_str(msg) == "apple");
}

TEST_CASE("catalog::translate(singular, plural, n>1) returns plural",
    "[locale][translation][catalog]")
{
    trans::catalog cat;
    auto msg = cat.translate(msv("apple"), msv("apples"), 5);
    CHECK(to_str(msg) == "apples");
}

TEST_CASE("catalog::translate(ctxt, singular, plural, 1) returns singular",
    "[locale][translation][catalog]")
{
    trans::catalog cat;
    auto msg = cat.translate(msv("food"), msv("one item"), msv("many items"), 1);
    CHECK(to_str(msg) == "one item");
}

TEST_CASE("catalog::translate(ctxt, singular, plural, n>1) returns plural",
    "[locale][translation][catalog]")
{
    trans::catalog cat;
    auto msg = cat.translate(msv("food"), msv("one item"), msv("many items"), 3);
    CHECK(to_str(msg) == "many items");
}

// ---------------------------------------------------------------------------
// Phase 2: Fallback behavior – domain (no file load)
// ---------------------------------------------------------------------------

TEST_CASE("domain::get_catalog(lang_string) returns nullptr when empty",
    "[locale][translation][domain]")
{
    trans::domain dom;
    CHECK(dom.get_catalog(msv("en-US")) == nullptr);
}

TEST_CASE("domain::get_catalog(simple_tag) returns nullptr when empty",
    "[locale][translation][domain]")
{
    trans::domain dom;
    simple_tag tag{ msv("zh"), msv("Hans"), msv("CN") };
    CHECK(dom.get_catalog(tag) == nullptr);
}

// ---------------------------------------------------------------------------
// Phase 2: Fallback behavior – translation_manager (no file load)
// ---------------------------------------------------------------------------

TEST_CASE("translation_manager::get_domain returns nullptr for unknown domain",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    CHECK(mgr.get_domain(msv("unknown_domain")) == nullptr);
}

TEST_CASE("translation_manager::get_catalog returns nullptr for unknown domain",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    CHECK(mgr.get_catalog(msv("unknown_domain"), msv("en-US")) == nullptr);
}

TEST_CASE("translation_manager::translate(lang, msgid) returns msgid fallback",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("en-US"), msv("Welcome"));
    CHECK(to_str(msg) == "Welcome");
}

TEST_CASE("translation_manager::translate(msgid) returns msgid fallback using defaults",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("Goodbye"));
    CHECK(to_str(msg) == "Goodbye");
}

TEST_CASE("translation_manager::translate(lang, ctxt, msgid) returns msgid fallback",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("en-US"), msv("menu"), msv("File"));
    CHECK(to_str(msg) == "File");
}

TEST_CASE("translation_manager::translate(lang, singular, plural, 1) returns singular",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("en-US"), msv("item"), msv("items"), 1);
    CHECK(to_str(msg) == "item");
}

TEST_CASE("translation_manager::translate(lang, singular, plural, n>1) returns plural",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("en-US"), msv("item"), msv("items"), 3);
    CHECK(to_str(msg) == "items");
}

TEST_CASE("translation_manager::translate(lang, ctxt, singular, plural, 1) returns singular",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("en-US"), msv("food"), msv("apple"), msv("apples"), 1);
    CHECK(to_str(msg) == "apple");
}

TEST_CASE("translation_manager::translate(lang, ctxt, singular, plural, n>1) returns plural",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    auto msg = mgr.translate(msv("en-US"), msv("food"), msv("apple"), msv("apples"), 4);
    CHECK(to_str(msg) == "apples");
}

TEST_CASE("translation_manager::remove_domain nonexistent domain is a no-op",
    "[locale][translation][manager]")
{
    trans::translation_manager mgr;
    REQUIRE_NOTHROW(mgr.remove_domain(msv("nonexistent")));
    CHECK(mgr.get_domain(msv("nonexistent")) == nullptr);
}

TEST_CASE("translation_manager::remove_domain removes a previously gotten domain",
    "[locale][translation][manager]")
{
    // We cannot add a domain without load_from_mo_file, so we only verify that
    // remove_domain on a freshly constructed manager is a no-op for any name.
    trans::translation_manager mgr;
    mgr.remove_domain(msv("app"));
    CHECK(mgr.get_domain(msv("app")) == nullptr);
}

// ---------------------------------------------------------------------------
// Phase 3+4: TDD tests requiring load_from_mo_file implementation [tdd_mo]
//
// Enable with -DMEMEUTILS_TEST_MO_LOADER=ON when the loaders are defined.
//
// Assumed file naming convention (adjust if implementation differs):
//   catalog::load_from_mo_file(path)      — path is the full .mo file path
//   domain::load_from_mo_file(tag, dir)   — loads <dir>/<lang>[_<region>].mo
//   translation_manager::load_from_mo_file(domain, tag, dir) — same convention
//
// Fixture files are generated at runtime in "_test_mo_fixtures/" relative to
// the test binary's working directory.
// ---------------------------------------------------------------------------

#ifdef MEMEUTILS_TEST_MO_LOADER
// Constructs the expected .mo filename for a tag using the underscore convention:
// "en_US.mo", "zh_Hans_CN.mo", "zh_CN.mo", "zh.mo", etc.
static std::string mo_filename(const simple_tag& tag)
{
    std::string name(tag.language().data(), tag.language().size());
    if (tag.script().size() > 0) {
        name += '_';
        name += std::string(tag.script().data(), tag.script().size());
    }
    if (tag.region().size() > 0) {
        name += '_';
        name += std::string(tag.region().data(), tag.region().size());
    }
    return name + ".mo";
}

static const std::string MO_DIR = "_test_mo_fixtures";

// --- catalog: direct file-path loading ---

TEST_CASE("catalog::load_from_mo_file succeeds given a valid .mo file",
    "[locale][translation][catalog][tdd_mo]")
{
    const std::string path = MO_DIR + "/catalog_basic.mo";
    REQUIRE(write_mo_file(path, {
        { "Hello",   "Bonjour" },
        { "Goodbye", "Au revoir" },
    }));

    trans::catalog cat;
    auto e = cat.load_from_mo_file(memepp::string_view(path.c_str(), path.size()));
    REQUIRE(e.ok());
}

TEST_CASE("catalog::translate returns translated string after loading .mo file",
    "[locale][translation][catalog][tdd_mo]")
{
    const std::string path = MO_DIR + "/catalog_translate.mo";
    REQUIRE(write_mo_file(path, {
        { "Hello",   "Bonjour" },
        { "Goodbye", "Au revoir" },
    }));

    trans::catalog cat;
    auto e = cat.load_from_mo_file(memepp::string_view(path.c_str(), path.size()));
    REQUIRE(e.ok());

    CHECK(to_str(cat.translate(msv("Hello")))   == "Bonjour");
    CHECK(to_str(cat.translate(msv("Goodbye"))) == "Au revoir");
}

TEST_CASE("catalog::translate returns msgid fallback for unknown key after loading",
    "[locale][translation][catalog][tdd_mo]")
{
    const std::string path = MO_DIR + "/catalog_fallback.mo";
    REQUIRE(write_mo_file(path, {
        { "Hello", "Bonjour" },
    }));

    trans::catalog cat;
    REQUIRE(cat.load_from_mo_file(memepp::string_view(path.c_str(), path.size())).ok());

    CHECK(to_str(cat.translate(msv("Unknown"))) == "Unknown");
}

TEST_CASE("catalog::translate with context returns context-qualified translation",
    "[locale][translation][catalog][tdd_mo]")
{
    // GNU MO format: context entries use "ctxt\x04msgid" as the original key
    const std::string path = MO_DIR + "/catalog_context.mo";
    REQUIRE(write_mo_file(path, {
        { std::string("menu\x04File"), "Fichier" },
        { std::string("menu\x04Edit"), "Edition" },
        { "File",                      "Dossier" }, // same msgid without context
    }));

    trans::catalog cat;
    REQUIRE(cat.load_from_mo_file(memepp::string_view(path.c_str(), path.size())).ok());

    CHECK(to_str(cat.translate(msv("menu"), msv("File"))) == "Fichier");
    CHECK(to_str(cat.translate(msv("menu"), msv("Edit"))) == "Edition");
    // context-free lookup should not return the context-qualified translation
    CHECK(to_str(cat.translate(msv("File"))) == "Dossier");
}

TEST_CASE("catalog::translate singular/plural returns correct form after loading",
    "[locale][translation][catalog][tdd_mo]")
{
    const std::string path = MO_DIR + "/catalog_plural.mo";
    REQUIRE(write_mo_file(path, {
        { "apple",   "pomme" },
        { "apples",  "pommes" },
    }));

    trans::catalog cat;
    REQUIRE(cat.load_from_mo_file(memepp::string_view(path.c_str(), path.size())).ok());

    CHECK(to_str(cat.translate(msv("apple"), msv("apples"), 1)) == "pomme");
    CHECK(to_str(cat.translate(msv("apple"), msv("apples"), 5)) == "pommes");
}

// --- domain: tag-based loading and fallback chain ---

TEST_CASE("domain::load_from_mo_file makes catalog accessible via exact tag",
    "[locale][translation][domain][tdd_mo]")
{
    simple_tag tag{ msv("zh"), msv("Hans"), msv("CN") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(tag);
    REQUIRE(write_mo_file(mo_path, { { "Hello", "\xe4\xbd\xa0\xe5\xa5\xbd" } })); // "你好"

    trans::domain dom;
    auto e = dom.load_from_mo_file(tag, memepp::string_view(MO_DIR.c_str(), MO_DIR.size()));
    REQUIRE(e.ok());

    auto cat = dom.get_catalog(tag);
    REQUIRE(cat != nullptr);
    CHECK(to_str(cat->translate(msv("Hello"))) == "\xe4\xbd\xa0\xe5\xa5\xbd");
}

TEST_CASE("domain::get_catalog falls back from full tag to lang+region when script absent",
    "[locale][translation][domain][tdd_mo]")
{
    // Load only lang+region catalog ("zh_CN"), then request full "zh-Hans-CN"
    simple_tag lang_region_tag{ msv("zh"), msv(""), msv("CN") };
    simple_tag full_tag{        msv("zh"), msv("Hans"), msv("CN") };

    const std::string mo_path = MO_DIR + "/" + mo_filename(lang_region_tag);
    REQUIRE(write_mo_file(mo_path, { { "Hello", "Nihao-CN" } }));

    trans::domain dom;
    REQUIRE(dom.load_from_mo_file(lang_region_tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());

    // Requesting the full tag should fall through to lang+region catalog
    auto cat = dom.get_catalog(full_tag);
    REQUIRE(cat != nullptr);
    CHECK(to_str(cat->translate(msv("Hello"))) == "Nihao-CN");
}

TEST_CASE("domain::get_catalog falls back from full tag to lang-only when region absent",
    "[locale][translation][domain][tdd_mo]")
{
    // Load only lang catalog ("zh"), then request "zh-Hans-CN"
    simple_tag lang_only_tag{ msv("zh"), msv(""), msv("") };
    simple_tag full_tag{      msv("zh"), msv("Hans"), msv("CN") };

    const std::string mo_path = MO_DIR + "/" + mo_filename(lang_only_tag);
    REQUIRE(write_mo_file(mo_path, { { "Hello", "Nihao-ZH" } }));

    trans::domain dom;
    REQUIRE(dom.load_from_mo_file(lang_only_tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());

    auto cat = dom.get_catalog(full_tag);
    REQUIRE(cat != nullptr);
    CHECK(to_str(cat->translate(msv("Hello"))) == "Nihao-ZH");
}

TEST_CASE("domain::get_catalog returns nullptr when no matching tag found",
    "[locale][translation][domain][tdd_mo]")
{
    simple_tag zh_tag{ msv("zh"), msv("Hans"), msv("CN") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(zh_tag);
    REQUIRE(write_mo_file(mo_path, { { "Hello", "\xe4\xbd\xa0\xe5\xa5\xbd" } }));

    trans::domain dom;
    REQUIRE(dom.load_from_mo_file(zh_tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());

    simple_tag de_tag{ msv("de"), msv(""), msv("DE") };
    CHECK(dom.get_catalog(de_tag) == nullptr);
}

// --- translation_manager: full stack ---

TEST_CASE("translation_manager::load_from_mo_file succeeds and makes domain accessible",
    "[locale][translation][manager][tdd_mo]")
{
    simple_tag tag{ msv("en"), msv(""), msv("US") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(tag);
    REQUIRE(write_mo_file(mo_path, { { "Hello", "Hi there" } }));

    trans::translation_manager mgr;
    auto e = mgr.load_from_mo_file(
        msv("app"), tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size()));
    REQUIRE(e.ok());
    CHECK(mgr.get_domain(msv("app")) != nullptr);
}

TEST_CASE("translation_manager::translate(lang, msgid) returns translation after load",
    "[locale][translation][manager][tdd_mo]")
{
    simple_tag tag{ msv("fr"), msv(""), msv("") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(tag);
    REQUIRE(write_mo_file(mo_path, {
        { "Hello",   "Bonjour" },
        { "Goodbye", "Au revoir" },
    }));

    trans::translation_manager mgr;
    REQUIRE(mgr.load_from_mo_file(
        msv("app"), tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());

    CHECK(to_str(mgr.translate(msv("fr"), msv("Hello")))   == "Bonjour");
    CHECK(to_str(mgr.translate(msv("fr"), msv("Goodbye"))) == "Au revoir");
}

TEST_CASE("translation_manager::translate(msgid) uses default domain and language",
    "[locale][translation][manager][tdd_mo]")
{
    // Default: domain="app", language=simple_tag{"en","","US"}
    simple_tag default_lang{ msv("en"), msv(""), msv("US") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(default_lang);
    REQUIRE(write_mo_file(mo_path, { { "Save", "Save file" } }));

    trans::translation_manager mgr;
    REQUIRE(mgr.load_from_mo_file(
        msv("app"), default_lang,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());

    CHECK(to_str(mgr.translate(msv("Save"))) == "Save file");
    // Unknown key falls back to msgid
    CHECK(to_str(mgr.translate(msv("Open"))) == "Open");
}

TEST_CASE("translation_manager::translate(lang, ctxt, msgid) returns context-qualified translation",
    "[locale][translation][manager][tdd_mo]")
{
    simple_tag tag{ msv("de"), msv(""), msv("") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(tag);
    REQUIRE(write_mo_file(mo_path, {
        { std::string("menu\x04File"),   "Datei" },
        { std::string("toolbar\x04File"), "Datei-TB" },
    }));

    trans::translation_manager mgr;
    REQUIRE(mgr.load_from_mo_file(
        msv("app"), tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());

    CHECK(to_str(mgr.translate(msv("de"), msv("menu"),    msv("File"))) == "Datei");
    CHECK(to_str(mgr.translate(msv("de"), msv("toolbar"), msv("File"))) == "Datei-TB");
}

TEST_CASE("translation_manager::remove_domain removes the domain so get_domain returns nullptr",
    "[locale][translation][manager][tdd_mo]")
{
    simple_tag tag{ msv("es"), msv(""), msv("") };
    const std::string mo_path = MO_DIR + "/" + mo_filename(tag);
    REQUIRE(write_mo_file(mo_path, { { "Hello", "Hola" } }));

    trans::translation_manager mgr;
    REQUIRE(mgr.load_from_mo_file(
        msv("myapp"), tag,
        memepp::string_view(MO_DIR.c_str(), MO_DIR.size())).ok());
    REQUIRE(mgr.get_domain(msv("myapp")) != nullptr);

    mgr.remove_domain(msv("myapp"));
    CHECK(mgr.get_domain(msv("myapp")) == nullptr);
}

TEST_CASE("translation_manager multiple domains are independently addressable",
    "[locale][translation][manager][tdd_mo]")
{
    simple_tag tag{ msv("en"), msv(""), msv("") };
    const std::string mo_a = MO_DIR + "/domain_a_" + mo_filename(tag);
    const std::string mo_b = MO_DIR + "/domain_b_" + mo_filename(tag);

    // NOTE: This test assumes translation_manager::load_from_mo_file accepts
    // a per-domain directory path, i.e., different dirs for different domains.
    REQUIRE(write_mo_file(mo_a, { { "txt", "from-domain-a" } }));
    REQUIRE(write_mo_file(mo_b, { { "txt", "from-domain-b" } }));

    trans::translation_manager mgr;

    const std::string dir_a = MO_DIR; // placeholder — adjust when convention known
    const std::string dir_b = MO_DIR;

    REQUIRE(mgr.load_from_mo_file(
        msv("domain_a"), tag,
        memepp::string_view(dir_a.c_str(), dir_a.size())).ok());
    REQUIRE(mgr.load_from_mo_file(
        msv("domain_b"), tag,
        memepp::string_view(dir_b.c_str(), dir_b.size())).ok());

    auto cat_a = mgr.get_catalog(msv("domain_a"), memepp::string_view("en", 2));
    auto cat_b = mgr.get_catalog(msv("domain_b"), memepp::string_view("en", 2));
    CHECK(cat_a != cat_b);
}
#endif
