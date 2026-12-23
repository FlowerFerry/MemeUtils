
#ifndef MMUPP_FS_REC_DIR_PATH_HPP_INCLUDED
#define MMUPP_FS_REC_DIR_PATH_HPP_INCLUDED

#include <mego/util/get_exec_path.h>
#include <mego/fs/dir.h>
#include <mego/util/os/windows/windows_simplify.h>

#if MG_OS__WIN_AVAIL
#  include <shlobj.h>
#  pragma comment(lib, "Shell32.lib")
#  pragma comment(lib, "Ole32.lib")
#else
#  include <limits.h>
#  include <pwd.h>
#  include <stdlib.h>
#  include <string.h>
#  include <unistd.h>
#endif

#include <string>

#include <memepp/string.hpp>
#include <memepp/string_view.hpp>
#include <memepp/native.hpp>
#include <memepp/variable_buffer.hpp>
#include <memepp/convert/std/string.hpp>
#include <memepp/convert/std/wstring.hpp>

namespace mmupp {
namespace fs {

#if !MG_OS__WIN_AVAIL
namespace detail {

//! @brief Builds the per-executable user data directory for @p _exec_path.
//!
//! Split out of rec_writable_dir_path() so the fallback rules can be tested
//! without a read-only executable directory. Follows the XDG base directory
//! spec: XDG_DATA_HOME when it is set and non-empty, otherwise
//! $HOME/.local/share, falling back to the passwd entry when HOME is unset.
//!
//! @param _exec_path Absolute path of the executable, e.g. "/usr/bin/myapp".
//! @return "<data dir>/<exe name>/<exe directory without the leading '/'>", or
//!         an empty string when no home directory can be determined.
inline memepp::string user_data_dir_for(const char* _exec_path)
{
    if (_exec_path == NULL || _exec_path[0] == '\0')
        return {};

    const char* slash = strrchr(_exec_path, '/');
    if (slash == NULL || slash[1] == '\0')
        return {};

    memepp::variable_buffer buffer;
    const char* data_home = getenv("XDG_DATA_HOME");
    if (data_home != NULL && data_home[0] != '\0')
    {
        // XDG_DATA_HOME already is the data directory; nothing is appended to it.
        buffer.append(memepp::string_view{ data_home });
    }
    else
    {
        const char* home = getenv("HOME");
        if (home == NULL || home[0] == '\0')
        {
            // Processes started without HOME (e.g. from some service managers)
            // still have a passwd entry.
            struct passwd* pw = getpwuid(getuid());
            home = (pw != NULL) ? pw->pw_dir : NULL;
        }

        if (home == NULL || home[0] == '\0')
            return {};

        buffer.append(memepp::string_view{ home });
        buffer.append(memepp::string_view{ "/.local/share" });
    }

    // "<data dir>/<exe name>/<dir>", where <dir> drops its leading '/' so the
    // result never contains a doubled separator.
    char dirbuf[PATH_MAX];
    const size_t dir_len = static_cast<size_t>(slash - _exec_path);
    if (dir_len >= sizeof(dirbuf))
        return {};
    memcpy(dirbuf, _exec_path, dir_len);
    dirbuf[dir_len] = '\0';

    const char* dir = dirbuf;
    if (dir[0] == '/')
        ++dir;

    buffer.append(memepp::string_view{ "/" });
    buffer.append(memepp::string_view{ slash + 1 });
    buffer.append(memepp::string_view{ "/" });
    buffer.append(memepp::string_view{ dir });

    memepp::string str;
    buffer.release(str);
    return str;
}

} // namespace detail
#endif // !MG_OS__WIN_AVAIL

#if MG_OS__WIN_AVAIL
namespace detail {

inline wchar_t ascii_to_lower(wchar_t _c)
{
    return (_c >= L'A' && _c <= L'Z') ? static_cast<wchar_t>(_c - L'A' + L'a') : _c;
}

inline std::wstring ascii_to_lower(std::wstring _s)
{
    for (wchar_t& c : _s)
        c = ascii_to_lower(c);
    return _s;
}

//! @brief Builds the per-executable Windows user data directory for @p _exec_path.
//!
//! Split out of rec_writable_dir_path() so the fallback rules can be tested
//! without a read-only executable directory.
//!
//! @param _exec_path Absolute executable path, e.g. "C:\\Program Files\\MyApp\\myapp.exe".
//! @param _local_app_data LocalAppData directory, e.g. "C:\\Users\\u\\AppData\\Local".
//! @return "<local app data>\\<exe stem>\\<drive letter>\\<directory without the drive>",
//!         lowercased, or an empty string when a required part is missing.
inline std::wstring win_user_data_dir_for(const wchar_t* _exec_path, const wchar_t* _local_app_data)
{
    if (_exec_path == nullptr || _exec_path[0] == L'\0' ||
        _local_app_data == nullptr || _local_app_data[0] == L'\0')
        return {};

    const std::wstring exe{ _exec_path };

    // Require an absolute drive path: "<drive>:\\...".
    if (exe.size() < 4 || exe[1] != L':' || exe[2] != L'\\')
        return {};
    const wchar_t drive = exe[0];
    if (!((drive >= L'A' && drive <= L'Z') || (drive >= L'a' && drive <= L'z')))
        return {};

    const auto sep = exe.find_last_of(L'\\');
    if (sep == std::wstring::npos || sep < 2 || sep + 1 >= exe.size())
        return {};

    const std::wstring filename = exe.substr(sep + 1);
    // The executable name must end with ".exe" (case-insensitive); the stem
    // becomes the per-application directory name.
    if (filename.size() <= 4)
        return {};
    if (ascii_to_lower(filename[filename.size() - 4]) != L'.' ||
        ascii_to_lower(filename[filename.size() - 3]) != L'e' ||
        ascii_to_lower(filename[filename.size() - 2]) != L'x' ||
        ascii_to_lower(filename[filename.size() - 1]) != L'e')
        return {};

    const std::wstring stem = filename.substr(0, filename.size() - 4);
    std::wstring dir = (sep > 2) ? exe.substr(3, sep - 3) : std::wstring{};
    while (!dir.empty() && dir.back() == L'\\')
        dir.pop_back();

    std::wstring result{ _local_app_data };
    while (!result.empty() && result.back() == L'\\')
        result.pop_back();
    if (result.empty())
        return {};

    result += L'\\';
    result += ascii_to_lower(stem);
    result += L'\\';
    result += ascii_to_lower(drive);
    if (!dir.empty()) {
        result += L'\\';
        result += ascii_to_lower(dir);
    }
    return result;
}

} // namespace detail
#endif // MG_OS__WIN_AVAIL


/**
 * @brief 推荐一个可写的目录路径，用于存储应用程序记录、日志或其他持久化数据。
 *
 * 此函数根据当前操作系统确定一个合适的、可写的目录路径。
 * 它优先考虑可执行文件所在的目录，如果该目录可写，则适合便携式或开发场景。
 * 如果可执行目录不可写（例如，由于系统权限限制），则回退到遵循操作系统约定的用户特定数据目录。
 *
 * @details
 * - **跨平台行为**：
 *   - 在Windows上：使用宽字符路径（wchar_t）以兼容Unicode。首先检查可执行文件的目录。如果不可写，则通过SHGetKnownFolderPath获取LocalAppData文件夹（例如，C:\Users\用户名\AppData\Local），并基于可执行文件的名称和驱动器路径构建子目录。构建的路径通过包含可执行文件的名称（不带.exe后缀）和相对于驱动器的完整路径来确保唯一性（例如，LocalAppData\myapp\c\path\to\exe）。
 *   - 在非Windows上（例如，Linux/macOS）：使用窄字符路径。首先检查可执行文件的目录。如果不可写，则按 XDG 基目录规范构建路径：优先使用非空的 XDG_DATA_HOME，否则使用 $HOME/.local/share，$HOME 缺失时用 getpwuid 查询。路径为 <数据目录>/<可执行文件名>/<去掉前导 '/' 的可执行文件绝对路径>（例如，/home/用户名/.local/share/myapp/usr/bin）。
 *
 * - **优先级和回退机制**：
 *   1. 使用mgu_get_exec_[w_]path检索可执行文件的路径并提取目录部分。
 *   2. 使用mgfs__is_[w_]dir_writable检查此目录是否可写。
 *   3. 如果可写，直接返回该路径。
 *   4. 如果不可写，构建并返回位于用户可写位置的回退路径。
 *
 * - **错误处理**：
 *   - 如果检索可执行路径失败（例如，plen < 0），返回空memepp::string。
 *   - 在Windows上，如果SHGetKnownFolderPath失败或路径构建元素缺失（例如，没有".exe"或驱动器字母），返回空字符串。
 *   - @note The Windows fallback directory embeds the lowercased drive letter and path.
 *           Data written by older versions (without the drive letter) stays in the
 *           old directory; callers can read the old path as a read-only fallback.
 *   - 不抛出异常；错误通过空返回值来指示。
 *
 * - **依赖**：
 *   - 依赖mego库函数（mgu_get_exec_[w_]path, mgfs__is_[w_]dir_writable）用于路径检索和可写性检查。
 *   - 使用memepp库进行高效字符串处理和转换（例如，从std::wstring转换）。
 *   - 在Windows上，链接到Shell32.lib和Ole32.lib用于SHGetKnownFolderPath和CoTaskMemFree。
 *
 * - **限制**：
 *   - 路径长度受MAX_PATH（Windows上为260）或PATH_MAX（Unix上通常为4096）的限制。
 *   - 假设可执行路径包含标准元素（例如，Windows上的".exe"，驱动器字母）。
 *   - 不创建目录；调用者必须确保目录存在且可写（如需要）。
 *   - 线程安全：此函数是线程安全的，因为它不修改共享状态，但底层系统调用可能有限制。
 *
 * - **用例**：
 *   - 存储应用程序日志：将"/app.log"附加到返回的路径。
 *   - 在持久的、用户特定的位置保存用户配置或缓存。
 *
 * - **示例**：
 * @code
 *   auto log_dir = mmupp::fs::rec_writable_dir_path();
 *   if (!log_dir.empty()) {
 *       // 使用 log_dir + "/mylog.txt" 写入文件
 *   } else {
 *       // 处理错误：未找到可写目录
 *   }
 * @endcode
 *
 *   - 在Windows上（可执行文件：C:\Program Files\MyApp\myapp.exe）：可能返回 "C:\Users\Username\AppData\Local\myapp\c\program files\myapp"
 *   - 在Linux上（可执行文件：/usr/bin/myapp）：可能返回 "/home/username/.local/share/myapp/usr/bin"
 *
 * @return 包含推荐可写目录路径的memepp::string，如果失败则为空字符串。
 *         路径不包含尾部斜杠，除非它是根目录。
 */
inline memepp::string rec_writable_dir_path()
{
#if MG_OS__WIN_AVAIL
    wchar_t exec_path[MAX_PATH];
    int dir_pos = -1;
    int plen = mgu_get_exec_w_path(exec_path, MAX_PATH, &dir_pos);
    if (plen < 0 || plen >= MAX_PATH || dir_pos < 0 || dir_pos >= plen)
        return {};

    const std::wstring exe_path{ exec_path, static_cast<size_t>(plen) };

    exec_path[dir_pos] = L'\0';
    if (mgfs__is_w_dir_writable(exec_path, dir_pos))
    {
        std::wstring wpath{ exec_path, static_cast<size_t>(dir_pos) };
        return memepp::from(wpath);
    }

    memepp::string str;
    PWSTR local_path = NULL;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, NULL, &local_path);
    if (SUCCEEDED(hr) && local_path != NULL) {
        std::wstring wpath = detail::win_user_data_dir_for(exe_path.c_str(), local_path);
        if (!wpath.empty())
            str = memepp::from(wpath);
    }

    if (local_path)
        CoTaskMemFree(local_path);

    return str;
#else
    char exec_path[PATH_MAX];
    int dir_pos = -1;
    int plen = mgu_get_exec_path(exec_path, PATH_MAX, &dir_pos);
    if (plen < 0 || plen >= static_cast<int>(sizeof(exec_path)))
        return {};

    // Keep the full path: the fallback builder needs the executable name too.
    char exe_path[PATH_MAX];
    memcpy(exe_path, exec_path, static_cast<size_t>(plen));
    exe_path[plen] = ' ';

    exec_path[dir_pos] = ' ';
    if (mgfs__is_dir_writable(exec_path, dir_pos))
        return memepp::string{ exec_path, dir_pos };

    // XDG / HOME rules live in detail::user_data_dir_for() so that they can be
    // covered by tests without a read-only executable directory.
    return detail::user_data_dir_for(exe_path);
#endif
}

}
}

#endif // !MMUPP_FS_REC_DIR_PATH_HPP_INCLUDED
