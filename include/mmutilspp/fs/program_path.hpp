
#ifndef MMUPP_FS_RELATIVE_EXEC_PATH_HPP_INCLUDED
#define MMUPP_FS_RELATIVE_EXEC_PATH_HPP_INCLUDED

#include <meme/native.h>
#include <mego/predef/os/linux.h>
#include <mego/predef/os/windows.h>
#include <mego/util/get_exec_path.h>
#include <memepp/string.hpp>
#include <memepp/variable_buffer.hpp>

namespace mmupp {
namespace fs {

namespace detail {

    //! Which part of the executable path to return.
    enum class exec_path_part
    {
        directory,  //!< Directory part, length given by the API's position output.
        file        //!< Full executable path, length given by the API.
    };

    //! @brief Fetches the executable path once and returns the requested part.
    //! @return An empty string when the path cannot be determined.
    inline memepp::string exec_path(exec_path_part _part)
    {
        int pos = 0;
        int len = MegoUtil_GetExecutablePath(NULL, 0, NULL);
        if (len <= 0)
        {
            return {};
        }
        memepp::variable_buffer vb{ len + 1, 0 };
        len = MegoUtil_GetExecutablePath(
            reinterpret_cast<char*>(vb.data()), len + 1, &pos);
        if (len <= 0)
        {
            return {};
        }

        return memepp::string{ vb.data(), (_part == exec_path_part::directory) ? pos : len };
    }

} // namespace detail

    inline memepp::string program_directory_path()
    {
        return detail::exec_path(detail::exec_path_part::directory);
    }

    inline memepp::string program_file_path()
    {
        return detail::exec_path(detail::exec_path_part::file);
    }

    inline memepp::string relative_with_program_path(const memepp::string_view& _path)
    {
        auto path = _path.trim_space();
        if (path.empty())
            return {};
        
        if (path.starts_with("/"))
            return path.to_string();

#if MG_OS__WIN_AVAIL
        if (path.starts_with("\\"))
            return path.to_string();

        bool has_drive_separator = false;
        auto pos = path.find(":/");
        if (pos != memepp::string_view::npos)
            has_drive_separator = true;
    
        pos = path.find(":\\");
        if (pos != memepp::string_view::npos)
            has_drive_separator = true;

        if (has_drive_separator) {
            mmbyte_t ch[] = { 0xE2, 0x80, 0xAA, 0x00 };
            if (path.starts_with(ch, 3))
                path = path.substr(3);
            return path.to_string();
        }
        
#endif

        auto dir = program_directory_path();
        
        memepp::variable_buffer vb{ dir.bytes(), dir.size() };
        vb.push_back(uint8_t(MMN_PATH_SEP_CH));
        vb.append(path);

        memepp::string s;
        vb.release(s);
        return s;
    }
} // namespace fs
} // namespace mmupp


#endif // MMUPP_FS_RELATIVE_EXEC_PATH_HPP_INCLUDED
