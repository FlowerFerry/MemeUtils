
#ifndef MMUPP_UTIL_OS_WIN_COM_H_INCLUDED
#define MMUPP_UTIL_OS_WIN_COM_H_INCLUDED

#include <mego/predef/os/windows.h>

#if MG_OS__WIN_AVAIL
#  include <mego/util/os/windows/windows_simplify.h>
#  include <oleauto.h>
#endif

namespace mmupp {
namespace util {
namespace os {
namespace win {

/// COM apartment initializer for the current thread.
///
/// Construction calls CoInitializeEx() and destruction balances it with
/// CoUninitialize() when the call succeeded.  COM apartment state is tracked
/// per thread, so an instance must be constructed and destroyed on the same
/// thread.  Copying is disabled so the init/uninit calls stay paired.
struct com_env
{
    inline com_env() noexcept
    {
#if MG_OS__WIN_AVAIL
        result_ = CoInitializeEx(
            0,
            COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE
        );
#endif
    }

    inline com_env(int _coinit) noexcept
    {
#if MG_OS__WIN_AVAIL
        result_ = CoInitializeEx(
            0,
            _coinit
        );
#endif
    }

    com_env(const com_env&) = delete;
    com_env& operator=(const com_env&) = delete;

    inline ~com_env() noexcept
    {
#if MG_OS__WIN_AVAIL
        if (SUCCEEDED(result_))
        {
            CoUninitialize();
        }
#endif
    }

private:
    HRESULT result_;
};

}
}
}
}

#endif // !MMUPP_UTIL_OS_WIN_COM_H_INCLUDED
