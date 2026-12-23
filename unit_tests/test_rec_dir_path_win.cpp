#include <catch2/catch_test_macros.hpp>

#if defined(_WIN32)

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cstring>
#include <string>

#include <mego/util/get_exec_path.h>
#include <mego/fs/dir.h>
#include <mego/util/os/windows/windows_simplify.h>

//-----------------------------------------------------------------------------
// Simulated dependencies: rec_dir_path.hpp is compiled in this translation unit
// with the Win32/mego lookup functions redirected to mocks, so the Windows
// fallback path builder can be exercised with arbitrary executable paths and
// without a read-only executable directory.  rec_writable_dir_path itself is
// renamed per-TU so it does not collide with test_rec_dir_path.cpp's copy.
//-----------------------------------------------------------------------------
int mmupp_test_mgu_get_exec_w_path(wchar_t* _out, int _capacity, int* _dirname_pos);
bool mmupp_test_mgfs__is_w_dir_writable(const wchar_t* _path, mmint_t _slen);
HRESULT WINAPI mmupp_test_SHGetKnownFolderPath(
    REFKNOWNFOLDERID _rfid, DWORD _flags, HANDLE _token, PWSTR* _out);

#define mgu_get_exec_w_path mmupp_test_mgu_get_exec_w_path
#define mgfs__is_w_dir_writable mmupp_test_mgfs__is_w_dir_writable
#define SHGetKnownFolderPath mmupp_test_SHGetKnownFolderPath
#define rec_writable_dir_path mmupp_test_rec_writable_dir_path

#include <mmutilspp/fs/rec_dir_path.hpp>

#undef mgu_get_exec_w_path
#undef mgfs__is_w_dir_writable
#undef SHGetKnownFolderPath
#undef rec_writable_dir_path

namespace {

struct mock_context
{
    std::wstring exec_path;
    int dir_pos = -1;
    bool writable = false;
    std::wstring local_app_data = L"Z:\\AppData\\Local";
};

mock_context& ctx()
{
    static mock_context instance;
    return instance;
}

void set_executable(const wchar_t* _path, bool _writable = false)
{
    ctx().exec_path = _path;
    ctx().writable = _writable;
    const auto pos = ctx().exec_path.find_last_of(L'\\');
    ctx().dir_pos = (pos == std::wstring::npos) ? -1 : static_cast<int>(pos);
}

std::string fallback_for(const wchar_t* _path)
{
    set_executable(_path, false);
    memepp::string result = mmupp::fs::mmupp_test_rec_writable_dir_path();
    const char* p = result.c_str();
    return (p != nullptr) ? std::string(p) : std::string();
}

std::string lower_ascii(std::string _s)
{
    for (char& c : _s) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    return _s;
}

bool has_path_component(const std::string& _lowered, const std::string& _component)
{
    const std::string needle = "\\" + _component + "\\";
    return _lowered.find(needle) != std::string::npos;
}

} // namespace

int mmupp_test_mgu_get_exec_w_path(wchar_t* _out, int _capacity, int* _dirname_pos)
{
    if (ctx().dir_pos < 0)
        return -1;
    const int len = static_cast<int>(ctx().exec_path.size());
    if (len >= _capacity)
        return -1;
    memcpy(_out, ctx().exec_path.c_str(), static_cast<size_t>(len + 1) * sizeof(wchar_t));
    *_dirname_pos = ctx().dir_pos;
    return len;
}

bool mmupp_test_mgfs__is_w_dir_writable(const wchar_t*, mmint_t)
{
    return ctx().writable;
}

HRESULT WINAPI mmupp_test_SHGetKnownFolderPath(
    REFKNOWNFOLDERID, DWORD, HANDLE, PWSTR* _out)
{
    const size_t n = ctx().local_app_data.size() + 1;
    PWSTR buf = static_cast<PWSTR>(CoTaskMemAlloc(n * sizeof(wchar_t)));
    if (buf == nullptr)
        return E_OUTOFMEMORY;
    wcscpy_s(buf, n, ctx().local_app_data.c_str());
    *_out = buf;
    return S_OK;
}

//-----------------------------------------------------------------------------
// Tests: Windows fallback directory shape
//-----------------------------------------------------------------------------

TEST_CASE("rec_dir_path fallback keeps the drive letter so drives stay distinct", "[fs][rec_dir_path][win]")
{
    const std::string c_path = fallback_for(L"C:\\Program Files\\MyApp\\myapp.exe");
    const std::string d_path = fallback_for(L"D:\\Program Files\\MyApp\\myapp.exe");

    REQUIRE(!c_path.empty());
    REQUIRE(!d_path.empty());
    CHECK(c_path != d_path);

    // Both fallback paths must contain their own drive letter as a path element.
    CHECK(has_path_component(lower_ascii(c_path), "c"));
    CHECK(has_path_component(lower_ascii(d_path), "d"));
}

TEST_CASE("rec_dir_path fallback treats the .exe extension case-insensitively", "[fs][rec_dir_path][win]")
{
    const std::string lower_ext = fallback_for(L"C:\\Program Files\\MyApp\\myapp.exe");
    const std::string upper_ext = fallback_for(L"C:\\Program Files\\MyApp\\MYAPP.EXE");

    REQUIRE(!lower_ext.empty());
    REQUIRE(!upper_ext.empty());
    CHECK(lower_ascii(lower_ext) == lower_ascii(upper_ext));
}

TEST_CASE("rec_dir_path fallback normalizes executable path case", "[fs][rec_dir_path][win]")
{
    const std::string mixed = fallback_for(L"C:\\Program Files\\MyApp\\myapp.exe");
    const std::string lower = fallback_for(L"c:\\program files\\myapp\\myapp.exe");

    REQUIRE(!mixed.empty());
    REQUIRE(!lower.empty());
    // Same path spelled with different casing must produce the exact same
    // canonical directory string, not just two case variants of it.
    CHECK(mixed == lower);
}

TEST_CASE("rec_dir_path fallback returns empty for incomplete executable paths", "[fs][rec_dir_path][win]")
{
    CHECK(fallback_for(L"C:\\Program Files\\MyApp\\myapp").empty());            // no extension
    CHECK(fallback_for(L"\\\\server\\share\\myapp.exe").empty());               // no drive letter
    CHECK(fallback_for(L"myapp.exe").empty());                                 // no directory part

    // No directory part: mock reports failure (dir_pos < 0).
    set_executable(L"myapp.exe", false);
    CHECK(mmupp::fs::mmupp_test_rec_writable_dir_path().empty());
}

TEST_CASE("rec_dir_path uses the executable directory when it is writable", "[fs][rec_dir_path][win]")
{
    set_executable(L"C:\\Program Files\\MyApp\\myapp.exe", true);
    memepp::string result = mmupp::fs::mmupp_test_rec_writable_dir_path();
    REQUIRE(result.c_str() != nullptr);
    CHECK(std::string(result.c_str()) == "C:\\Program Files\\MyApp");
}

#endif // _WIN32
