#ifndef MMUPP_OPENEXT_EXPRTK_EXTRACT_H_INCLUDED
#define MMUPP_OPENEXT_EXPRTK_EXTRACT_H_INCLUDED

// extract.h — Parse IDs out of exprtk-style formula strings.
//
// Scans a formula for calls to specified functions and extracts the value of
// a nominated argument (which must be a single-quoted string literal) as an ID.
//
// Does NOT depend on exprtk.hpp. Uses the shared formula
// scanner that correctly skips // line comments, # line comments, /* block
// comments */, single-quoted string literals (with \\ escapes), and all other
// tokens irrelevant to ID extraction.
//
// Usage (variadic / compile-time):
//   auto ids = mmupp::openext::exprtk::extract_formula_ids(
//       "getValue('abc1') + getDailyValue('abc2', 1)",
//       mmupp::openext::exprtk::func_id_config{"getValue",      0},
//       mmupp::openext::exprtk::func_id_config{"getDailyValue", 0});
//
// Usage (runtime / std::vector):
//   std::vector<mmupp::openext::exprtk::func_id_config> cfgs = buildConfigs();
//   auto ids = mmupp::openext::exprtk::extract_formula_ids(formula, cfgs);

#include "detail/formula_scanner.h"

#include <cstddef>
#include <string_view>
#include <vector>

namespace mmupp {
namespace openext {
namespace exprtk {

/// Describes which function to look for and which argument (0-based index) is
/// the ID.  The argument must be a single-quoted string literal at the call
/// site; if it is not, the call is silently ignored.
struct func_id_config
{
    std::string_view func_name;   ///< Name of the function to match
    std::size_t      param_index; ///< 0-based index of the argument that is the ID
};

/// One extracted result.  Both views point into the original data:
///   - func_name  → func_id_config::func_name supplied by the caller
///   - id         → the content of the single-quoted string in the formula
///                  (without surrounding quotes)
///
/// The caller must ensure that the original formula string and the
/// func_id_config objects outlive every formula_id_result.
struct formula_id_result
{
    std::string_view func_name;
    std::string_view id;
};

// ─────────────────────────────────────────────────────────────────────────────
// Implementation detail — not part of the public API
// ─────────────────────────────────────────────────────────────────────────────
namespace detail {

// Core extraction logic operating on a plain C array of configs so that it can
// live in the .h without being a template (avoids code bloat for every
// param-pack size).
inline std::vector<formula_id_result> do_extract(
    std::string_view      formula,
    const func_id_config* configs,
    std::size_t           config_count)
{
    // One entry per open parenthesis while scanning.  Configured calls carry
    // their config and per-argument match state; unknown parentheses use a
    // null config so their commas never disturb an enclosing call.
    struct call_frame
    {
        const func_id_config* config;
        std::size_t           current_arg;
        bool                  first_of_arg; // Only the first token can match, once per argument.
    };

    std::vector<formula_id_result> results;
    std::vector<call_frame>        stack;
    pos_scanner sc{formula};

    for (;;)
    {
        sc.skip_noise();
        if (sc.at_end()) break;

        const char c = sc.peek();
        if (c == '(' || pos_scanner::is_ident_start(c))
        {
            if (!stack.empty())
                stack.back().first_of_arg = false;

            const func_id_config* matched = nullptr;
            if (c != '(')
            {
                const auto name = sc.read_symbol();
                sc.skip_noise();
                if (sc.peek() != '(') continue;

                // Names often share a prefix or suffix. Reject mismatches
                // cheaply, then compare the entire name in config order.
                const auto middle = name.size() / 2; // read_symbol consumed at least one byte
                for (std::size_t i = 0; i < config_count; ++i)
                {
                    const auto candidate = configs[i].func_name;
                    if (candidate.size() == name.size() &&
                        candidate[middle] == name[middle] && candidate == name)
                    {
                        matched = &configs[i];
                        break;
                    }
                }
            }
            sc.advance(); // opening parenthesis
            stack.push_back({matched, 0, true});
            continue;
        }

        if (c == '\'')
        {
            const auto literal = sc.read_string();
            if (!stack.empty())
            {
                call_frame& f = stack.back();
                if (f.config != nullptr && f.first_of_arg &&
                    f.current_arg == f.config->param_index)
                    results.push_back({f.config->func_name, literal});
                f.first_of_arg = false;
            }
            continue;
        }

        sc.advance();
        if (stack.empty()) continue;
        if (c == ')')
            stack.pop_back();
        else if (c == ',')
        {
            ++stack.back().current_arg;
            stack.back().first_of_arg = true;
        }
        else
            stack.back().first_of_arg = false;
    }

    return results;
}

} // namespace detail

// ─────────────────────────────────────────────────────────────────────────────
// Public API
// ─────────────────────────────────────────────────────────────────────────────

/// Extract IDs from an exprtk-style formula string.
///
/// The function scans `formula` token by token, correctly skipping:
///   - `//` and `#` single-line comments
///   - `/* ... */` block comments
///   - String literals that are not the target argument
///
/// Duplicate occurrences of the same ID are preserved in order of appearance.
///
/// Both `func_name` and `id` in each result are non-owning views whose
/// lifetimes are bounded by `formula` and the supplied `func_id_config` objects.

// ── Runtime overload: std::vector ────────────────────────────────────────────
inline std::vector<formula_id_result> extract_formula_ids(
    std::string_view                   formula,
    const std::vector<func_id_config>& configs)
{
    return detail::do_extract(formula, configs.data(), configs.size());
}

// ── Compile-time variadic overload ───────────────────────────────────────────

// Zero-argument fallback — nothing to search for.
inline std::vector<formula_id_result> extract_formula_ids(
    std::string_view /*formula*/)
{
    return {};
}

// One-or-more configs.  The pack is expanded into a fixed-size array so the
// compiler can verify every element is convertible to func_id_config and the
// array size is always >= 1 (avoids the MSVC C2466 zero-size array error).
template <typename Cfg0, typename... Cfgs>
std::vector<formula_id_result> extract_formula_ids(
    std::string_view formula,
    Cfg0             cfg0,
    Cfgs...          cfgs)
{
    const func_id_config configs[] = {
        static_cast<func_id_config>(cfg0),
        static_cast<func_id_config>(cfgs)...
    };
    return detail::do_extract(formula, configs, 1 + sizeof...(Cfgs));
}

} // namespace exprtk
} // namespace openext
} // namespace mmupp

#endif // MMUPP_OPENEXT_EXPRTK_EXTRACT_H_INCLUDED
