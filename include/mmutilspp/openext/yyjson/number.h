
#ifndef MMUPP_OPENEXT_NUMBER_H_INCLUDED
#define MMUPP_OPENEXT_NUMBER_H_INCLUDED

#include <charconv>
#include <cstring>
#include <string>
#include <system_error>
#include <type_traits>

#include <yyjson.h>
#include <meme/string_fwd.h>

namespace mmupp{
namespace openext {

namespace detail {

//! Parses a complete integer string exactly. Returns false when the string is
//! not a full integer literal or does not fit the widest signed/unsigned type;
//! the caller then falls back to its previous floating-point parse.
template<typename T>
inline bool parse_integer_string(const char* _str, size_t _len, T& _out)
{
    if (_str == nullptr || _len == 0)
        return false;

    const char* end = _str + _len;
    if constexpr (std::is_signed_v<T>) {
        long long value = 0;
        const auto res = std::from_chars(_str, end, value);
        if (res.ec != std::errc() || res.ptr != end)
            return false;
        _out = static_cast<T>(value);
        return true;
    }
    else {
        unsigned long long value = 0;
        const auto res = std::from_chars(_str, end, value);
        if (res.ec != std::errc() || res.ptr != end)
            return false;
        _out = static_cast<T>(value);
        return true;
    }
}

} // namespace detail

    template<typename T>
    inline T get_num_with_default(yyjson_val *_val, const char* _key, mmint_t _slen, T _default) 
    {
        if (_slen < 0) {
            if (!_key)
                return _default;
            _slen = strlen(_key);
        }
        yyjson_val *v = yyjson_obj_getn(_val, _key, static_cast<size_t>(_slen));
        if (v == nullptr) 
            return _default;
            
        switch (yyjson_get_type(v)) 
        {
        case YYJSON_TYPE_BOOL: 
            return static_cast<T>(yyjson_get_bool(v) ? 1 : 0);
        case YYJSON_TYPE_NUM: 
            if constexpr (std::is_floating_point_v<T>) {
                return static_cast<T>(yyjson_get_real(v));
            }
            else if constexpr (std::is_integral_v<T>) {
                // Read the integer subtype directly so values above 2^53 keep
                // their precision. Out-of-range values follow C++ static_cast
                // semantics, like every other narrowing conversion here.
                if (yyjson_is_sint(v))
                    return static_cast<T>(yyjson_get_sint(v));
                if (yyjson_is_uint(v))
                    return static_cast<T>(yyjson_get_uint(v));
                return static_cast<T>(yyjson_get_real(v));
            }
            else {
                return static_cast<T>(yyjson_get_num(v));
            }
        case YYJSON_TYPE_STR: 
            if constexpr (std::is_integral_v<T>) {
                T parsed{};
                if (detail::parse_integer_string<T>(
                        yyjson_get_str(v), yyjson_get_len(v), parsed))
                    return parsed;
            }
            return static_cast<T>(std::stod(yyjson_get_str(v)));
        default: 
            return _default;
        }
    }

}
}

#endif // !MMUPP_OPENEXT_NUMBER_H_INCLUDED
