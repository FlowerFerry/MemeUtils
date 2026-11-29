#include <catch2/catch_test_macros.hpp>

#include <mmutilspp/fs/rec_dir_path.hpp>

#include <cstdlib>
#include <cstring>
#include <string>

namespace {

// A returned path must never look like a shell shortcut and must never contain a
// doubled separator, on any platform.
void check_path_shape(const memepp::string& _path)
{
    const char* p = _path.c_str();
    REQUIRE(p != nullptr);
    REQUIRE(p[0] != '\0');
    CHECK(p[0] != '~');
    CHECK(std::strstr(p, "//") == nullptr);
}

#if !MG_OS__WIN_AVAIL
// Saves an environment variable and restores it when the test ends, so a failing
// assertion cannot leak state into the tests that run after it.
struct env_guard
{
    const char* name;
    bool had = false;
    std::string old;

    explicit env_guard(const char* _name) : name(_name)
    {
        const char* v = std::getenv(_name);
        if (v != nullptr)
        {
            had = true;
            old = v;
        }
    }

    ~env_guard()
    {
        if (had)
            setenv(name, old.c_str(), 1);
        else
            unsetenv(name);
    }
};

void set_env(const char* _name, const char* _value) { setenv(_name, _value, 1); }
#endif

} // namespace

TEST_CASE("rec_writable_dir_path returns a usable path", "[fs][rec_dir_path]")
{
    memepp::string path = mmupp::fs::rec_writable_dir_path();
    check_path_shape(path);
}

#if !MG_OS__WIN_AVAIL
// The fallback is only taken when the executable directory is not writable, which
// never happens on a build machine, so the builder is exercised directly. These
// cases are what catch a regression like "the result starts with a literal '~'".
TEST_CASE("rec_dir_path fallback prefers XDG_DATA_HOME", "[fs][rec_dir_path]")
{
    env_guard xdg("XDG_DATA_HOME");
    env_guard home("HOME");
    set_env("XDG_DATA_HOME", "/home/alice/.xdg-data");
    set_env("HOME", "/home/alice");

    memepp::string s = mmupp::fs::detail::user_data_dir_for("/usr/bin/myapp");
    REQUIRE(s.c_str() != nullptr);
    CHECK(std::strcmp(s.c_str(), "/home/alice/.xdg-data/myapp/usr/bin") == 0);
    CHECK(std::strstr(s.c_str(), "/.local/share") == nullptr);
}

TEST_CASE("rec_dir_path fallback uses HOME/.local/share when XDG is unset", "[fs][rec_dir_path]")
{
    env_guard xdg("XDG_DATA_HOME");
    env_guard home("HOME");
    unsetenv("XDG_DATA_HOME");
    set_env("HOME", "/home/alice");

    memepp::string s = mmupp::fs::detail::user_data_dir_for("/usr/bin/myapp");
    REQUIRE(s.c_str() != nullptr);
    CHECK(std::strcmp(s.c_str(), "/home/alice/.local/share/myapp/usr/bin") == 0);
}

TEST_CASE("rec_dir_path fallback treats an empty XDG_DATA_HOME as unset", "[fs][rec_dir_path]")
{
    env_guard xdg("XDG_DATA_HOME");
    env_guard home("HOME");
    set_env("XDG_DATA_HOME", "");
    set_env("HOME", "/home/alice");

    memepp::string s = mmupp::fs::detail::user_data_dir_for("/usr/bin/myapp");
    REQUIRE(s.c_str() != nullptr);
    CHECK(std::strcmp(s.c_str(), "/home/alice/.local/share/myapp/usr/bin") == 0);
}

TEST_CASE("rec_dir_path fallback keys the directory on the executable path", "[fs][rec_dir_path]")
{
    env_guard xdg("XDG_DATA_HOME");
    env_guard home("HOME");
    set_env("XDG_DATA_HOME", "/home/alice/.xdg-data");
    set_env("HOME", "/home/alice");

    memepp::string a = mmupp::fs::detail::user_data_dir_for("/usr/bin/myapp");
    memepp::string b = mmupp::fs::detail::user_data_dir_for("/opt/tools/myapp");

    REQUIRE(a.c_str() != nullptr);
    REQUIRE(b.c_str() != nullptr);
    CHECK(std::strcmp(a.c_str(), b.c_str()) != 0);
    CHECK(std::strcmp(b.c_str(), "/home/alice/.xdg-data/myapp/opt/tools") == 0);
}

TEST_CASE("rec_dir_path fallback rejects input without a directory part", "[fs][rec_dir_path]")
{
    env_guard xdg("XDG_DATA_HOME");
    set_env("XDG_DATA_HOME", "/home/alice/.xdg-data");

    CHECK(mmupp::fs::detail::user_data_dir_for("myapp").empty());
    CHECK(mmupp::fs::detail::user_data_dir_for("").empty());
    CHECK(mmupp::fs::detail::user_data_dir_for("/usr/bin/").empty());
}
#endif
