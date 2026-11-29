
#ifndef MMUTILSPP_LOCALE_TAG_H_INCLUDED
#define MMUTILSPP_LOCALE_TAG_H_INCLUDED

#include <cctype>
#include <cstdint>
#include <cstring>
#include <algorithm>

#include <memepp/string.hpp>
#include <memepp/string_view.hpp>
#include <memepp/hash/std_hash.hpp>

namespace mmupp {
namespace locale {

// Compact inline storage for a single BCP 47 subtag (language / script / region).
// The longest standard subtag is 4 bytes (ISO 15924 script codes), so 7 bytes of
// payload is more than enough. Total size: 8 bytes (1 byte size + 7 bytes data).
struct subtag
{
    static constexpr size_t max_size = 4;

    subtag() noexcept = default;

    // A value longer than max_size cannot be represented, so it is rejected
    // (stored as empty) rather than silently truncated: a truncated subtag
    // would otherwise look well-formed while holding the wrong text.
    subtag(const uint8_t* _data, size_t _size) noexcept
        : size_{ (_size > max_size) ? static_cast<uint8_t>(0)
                                    : static_cast<uint8_t>(_size) }
    {
        for (size_t i = 0; i < size_; ++i)
            data_[i] = _data[i];
    }

    const uint8_t* data() const noexcept { return data_; }
    uint8_t* data() noexcept { return data_; }
    size_t size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }

    const uint8_t* begin() const noexcept { return data_; }
    const uint8_t* end() const noexcept { return data_ + size_; }
    uint8_t* begin() noexcept { return data_; }
    uint8_t* end() noexcept { return data_ + size_; }

    bool operator==(const subtag& _other) const noexcept
    {
        return size_ == _other.size_ &&
            (size_ == 0 || std::memcmp(data_, _other.data_, size_) == 0);
    }

    bool operator!=(const subtag& _other) const noexcept { return !(*this == _other); }

private:
    uint8_t size_ = 0;
    uint8_t data_[7] = {};
};

struct simple_tag
{
    simple_tag() = default;

    //! @brief Builds a tag from its parts.
    //! @details The parts go through the same validation and case normalization
    //!          as parse_from() (language lower case, script title case, region
    //!          upper case), so a tag built here compares equal to the tag parsed
    //!          from the equivalent string.
    //!          A part that is not a well-formed BCP 47 subtag makes the whole tag
    //!          invalid; it is never silently truncated or dropped.
    simple_tag(
        const memepp::string_view& _language,
        const memepp::string_view& _script = {},
        const memepp::string_view& _region = {})
    {
        valid_ = normalize_subtag(subtag_kind::language, _language, language_);

        if (valid_ && !_script.empty())
            valid_ = normalize_subtag(subtag_kind::script, _script, script_);

        if (valid_ && !_region.empty())
            valid_ = normalize_subtag(subtag_kind::region, _region, region_);
    }

    simple_tag(const simple_tag& _other) = default;
    simple_tag(simple_tag&& _other) noexcept = default;
    ~simple_tag() = default;
    
    simple_tag& operator=(const simple_tag& _other) = default;
    simple_tag& operator=(simple_tag&& _other) noexcept = default;

    inline constexpr bool valid() const noexcept { return valid_; }

    inline constexpr const subtag& language() const noexcept { return language_; }
    inline constexpr const subtag& script() const noexcept { return script_; }
    inline constexpr const subtag& region() const noexcept { return region_; }

    inline simple_tag to_lang_only() const noexcept
    {
        simple_tag tag;
        tag.language_ = language_;
        tag.valid_ = valid_;
        return tag;
    }

    inline simple_tag to_lang_region_only() const noexcept
    {
        simple_tag tag;
        tag.language_ = language_;
        tag.region_ = region_;
        tag.valid_ = valid_;
        return tag;
    }

    //! \brief Serialize into a BCP 47 tag string, e.g. "zh-Hans-CN".
    //! \details Empty subtags are skipped together with their separator, so a
    //!          language-only tag yields "en" and a lang-region tag yields
    //!          "en-US". An invalid tag yields an empty string.
    inline memepp::string to_string() const
    {
        // Longest well-formed tag: "zho-Hans-419" = 3 + 1 + 4 + 1 + 3 = 12 bytes.
        char buf[16] = { 0 };
        size_t len = 0;

        auto append_subtag = [&buf, &len](const subtag& _part) noexcept {
            for (size_t i = 0; i < _part.size(); ++i)
                buf[len++] = static_cast<char>(_part.data()[i]);
        };

        if (!valid_)
            return memepp::string{};

        append_subtag(language_);

        if (!script_.empty()) {
            buf[len++] = '-';
            append_subtag(script_);
        }

        if (!region_.empty()) {
            buf[len++] = '-';
            append_subtag(region_);
        }

        return memepp::string{ buf, static_cast<memepp::string::size_type>(len) };
    }

    inline static simple_tag parse_from(const memepp::string_view& _sv)
    {
        simple_tag tag;
        size_t start = 0;
        const size_t len = _sv.size();
        size_t part_index = 0;

        for (size_t end = 0; end <= len; ++end) {
            if (end != len && _sv.at(end) != '-' && _sv.at(end) != '_')
                continue;

            const memepp::string_view part = _sv.substr(start, end - start);
            start = end + 1;

            if (part_index == 0) {
                // Language: 2-3 alpha chars. An invalid language aborts parsing.
                if (!normalize_subtag(subtag_kind::language, part, tag.language_))
                    break;
                part_index++;
            } else if (part_index == 1) {
                // Script (4 alpha) or region (2 alpha / 3 digit).
                // An invalid part is skipped and parsing continues.
                if (normalize_subtag(subtag_kind::script, part, tag.script_))
                    part_index++;
                else if (normalize_subtag(subtag_kind::region, part, tag.region_))
                    part_index++;
            } else if (part_index == 2) {
                // Region: only when none has been picked up yet.
                if (tag.region_.empty() &&
                    normalize_subtag(subtag_kind::region, part, tag.region_))
                    part_index++;
            }
        }

        tag.valid_ = (part_index > 0);
        return tag;
    }
    
    bool operator==(const simple_tag& _other) const noexcept
    {
        return language_ == _other.language_
            && script_ == _other.script_
            && region_ == _other.region_
            && valid_ == _other.valid_;
    }

    bool operator!=(const simple_tag& _other) const noexcept
    {
        return !(*this == _other);
    }
private:
    static bool is_alpha(const memepp::string_view& _sv) {
        return !_sv.empty() &&
            std::all_of(_sv.begin(), _sv.end(), [](unsigned char c){ return std::isalpha(c); });
    }

    static bool is_digit(const memepp::string_view& _sv) {
        return !_sv.empty() &&
            std::all_of(_sv.begin(), _sv.end(), [](unsigned char c){ return std::isdigit(c); });
    }

    enum class subtag_kind { language, script, region };

    //! @brief Validates @p _part as a subtag of @p _kind and stores its
    //!        normalized form in @p _out.
    //! @details This is the single place where the subtag rules live, so the
    //!          three-argument constructor and parse_from() cannot drift apart.
    //!          Normalization follows BCP 47 conventions: language lower case,
    //!          script title case, region upper case.
    //! @return false when @p _part is not well formed; @p _out is then untouched.
    static bool normalize_subtag(subtag_kind _kind,
                                 const memepp::string_view& _part,
                                 subtag& _out)
    {
        switch (_kind) {
        case subtag_kind::language:
            if (_part.size() < 2 || _part.size() > 3 || !is_alpha(_part))
                return false;
            break;
        case subtag_kind::script:
            if (_part.size() != 4 || !is_alpha(_part))
                return false;
            break;
        case subtag_kind::region:
            if (!((_part.size() == 2 && is_alpha(_part)) ||
                  (_part.size() == 3 && is_digit(_part))))
                return false;
            break;
        }

        _out = subtag{ _part.bytes(), static_cast<size_t>(_part.size()) };

        switch (_kind) {
        case subtag_kind::language:
            std::transform(_out.begin(), _out.end(), _out.begin(),
                [](unsigned char c) { return std::tolower(c); });
            break;
        case subtag_kind::script:
            std::transform(_out.begin(), _out.end(), _out.begin(),
                [](unsigned char c) { return std::tolower(c); });
            _out.data()[0] = static_cast<uint8_t>(
                std::toupper(static_cast<unsigned char>(_out.data()[0])));
            break;
        case subtag_kind::region:
            std::transform(_out.begin(), _out.end(), _out.begin(),
                [](unsigned char c) { return std::toupper(c); });
            break;
        }

        return true;
    }

    subtag language_;
    subtag script_;
    subtag region_;
    bool valid_ = false;

}; 

}
}

namespace std {

template<>
struct hash<mmupp::locale::simple_tag>
{
    size_t operator()(const mmupp::locale::simple_tag& _tag) const noexcept
    {
        // FNV-1a via memepp's shared primitive. Feed each subtag separately
        // and combine with std::hash<size_t> so that field boundaries matter
        // (e.g. {"en","US"} vs {"enU","S"} produce different hashes).
        size_t h = 0;
        auto combine = [&h](size_t _part) noexcept {
            h ^= _part + 0x9e3779b9 + (h << 6) + (h >> 2);
        };
        combine(memepp::hash::details::hash_value_with_bytes(
            _tag.language().data(), _tag.language().size()));
        combine(memepp::hash::details::hash_value_with_bytes(
            _tag.script().data(), _tag.script().size()));
        combine(memepp::hash::details::hash_value_with_bytes(
            _tag.region().data(), _tag.region().size()));
        combine(static_cast<size_t>(_tag.valid()));
        return h;
    }
};

}

#endif // !MMUTILSPP_LOCALE_TAG_H_INCLUDED
