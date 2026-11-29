
#ifndef MMUPP_OPENEXT_NUMBER_H_INCLUDED
#define MMUPP_OPENEXT_NUMBER_H_INCLUDED

#include <cstring>
#include <string>

#include <yyjson.h>
#include <meme/string_fwd.h>

namespace mmupp{
namespace openext {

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
            return static_cast<T>(yyjson_get_num(v));
        case YYJSON_TYPE_STR: 
            return static_cast<T>(std::stod(yyjson_get_str(v)));
        default: 
            return _default;
        }
    }

}
}

#endif // !MMUPP_OPENEXT_NUMBER_H_INCLUDED
