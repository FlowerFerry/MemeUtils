#ifndef MMUPP_OPENEXT_EXPRTK_LOOP_GUARD_H_INCLUDED
#define MMUPP_OPENEXT_EXPRTK_LOOP_GUARD_H_INCLUDED

// loop_guard.h — Inject iteration-count guards into exprtk formula loops.
//
// Rewrites every `for`, `while`, and `repeat...until` loop in an exprtk
// formula string so that each loop terminates after at most `max_iterations`
// iterations, preventing user-supplied formulas from containing infinite loops.
//
// Does NOT depend on exprtk.hpp. Uses the same scanner as extract.h
// to skip
//   - `//` and `#` single-line comments
//   - `/* ... */` block comments
//   - single-quoted string literals (with backslash-escape sequences)
//
// Guard variables injected into the formula are named
//   mmutils_loop_guard_0__, mmutils_loop_guard_1__, ...
// They are declared directly inside the returned formula string using exprtk's
// `var` keyword, so no extra symbol_table registration is required.  The
// `loop_count` field of the returned struct tells the caller how many guard
// variables were declared.
//
// Usage:
//   auto res = mmupp::openext::exprtk::guard_formula_loops(
//       "while (x < 100) { x := x + 1; }");
//   // res.loop_count == 1
//   // res.formula begins with: var mmutils_loop_guard_0__ := 0;
//   // No sym_table.add_variable() calls needed.
//
// Guard injection strategy:
//   while (COND)        → while (((mmutils_loop_guard_N__ := mmutils_loop_guard_N__ + 1) <= MAX) and (COND))
//   for (I; COND; S)    → for (I; ((mmutils_loop_guard_N__ := mmutils_loop_guard_N__ + 1) <= MAX) and (COND); S)
//   for (I; ; S)        → for (I; (mmutils_loop_guard_N__ := mmutils_loop_guard_N__ + 1) <= MAX; S)
//   repeat B until (C)  → repeat B until ((C) or ((mmutils_loop_guard_N__ := mmutils_loop_guard_N__ + 1) >= MAX))

#include "detail/formula_scanner.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mmupp {
namespace openext {
namespace exprtk {

/// Result of guard_formula_loops().
struct loop_guard_result
{
    std::string formula;      ///< Rewritten formula with iteration guards injected.
                              ///< Prepended with `var mmutils_loop_guard_N__ := 0;`
                              ///< declarations for each guarded loop.
    std::size_t loop_count;   ///< Number of loops guarded; equals the number of
                              ///< `var mmutils_loop_guard_N__` declarations
                              ///< prepended to the formula.
};

namespace detail {
inline constexpr char guard_prefix[] = "mmutils_loop_guard_";
}

inline std::string guard_var_name_prefix()
{
    return detail::guard_prefix;
}

// ─────────────────────────────────────────────────────────────────────────────
// Implementation detail — not part of the public API
// ─────────────────────────────────────────────────────────────────────────────
namespace detail {

// Each edit refers to the original formula and, for a guard check, to
// the name in the declaration block. Offsets survive preamble reallocation.
enum class edit_kind { declarations, regular, empty_for, until, open, close };

struct splice
{
    std::size_t offset;
    edit_kind kind;
    unsigned name_size = 0; // Fixed prefix, decimal loop index and two underscores.
    std::size_t name_pos = 0;
};

// Use the same fragments for sizing and writing. No edit owns a string.
template <typename Emit>
inline void emit_splice(const splice& edit, std::string_view preamble,
                        std::string_view limit, Emit emit)
{
    switch (edit.kind)
    {
    case edit_kind::declarations: emit(preamble); return;
    case edit_kind::open:  emit("("); return;
    case edit_kind::close: emit(")"); return;
    default: break;
    }

    const auto name = preamble.substr(edit.name_pos, edit.name_size);
    const bool until = edit.kind == edit_kind::until;
    emit(until ? ") or ((" : (edit.kind == edit_kind::empty_for ? " (" : "(("));
    emit(name);
    emit(" := ");
    emit(name);
    emit(until ? " + 1) >= " : " + 1) <= ");
    emit(limit);
    if (until) emit(")");
    else if (edit.kind == edit_kind::regular) emit(") and (");
}

// Emit each original interval and each insertion once. Keep the old descending
// sort and walk it backwards: successive inserts at the same offset used to
// put the last insertion first (e.g. an empty while condition).
inline std::string apply_splices(std::string_view original, std::vector<splice>& splices,
                                 std::string_view preamble, std::string_view limit)
{
    if (splices.empty())
        return std::string(original);

    std::sort(splices.begin(), splices.end(),
              [](const splice& a, const splice& b){ return a.offset > b.offset; });

    std::string result;
    std::size_t length = original.size();
    auto count = [&](std::string_view piece) {
        // Let reserve report an impossible length just as string::insert did.
        if (length > result.max_size() - piece.size())
            length = std::string::npos;
        else
            length += piece.size();
    };
    for (const splice& s : splices)
        emit_splice(s, preamble, limit, count);

    auto write = [&](std::string_view piece) { result.append(piece); };
    result.reserve(length);
    std::size_t pos = 0;
    for (auto it = splices.rbegin(); it != splices.rend(); ++it)
    {
        result.append(original.substr(pos, it->offset - pos));
        emit_splice(*it, preamble, limit, write);
        pos = it->offset;
    }
    result.append(original.substr(pos));
    return result;
}

// Core rewriter.
inline loop_guard_result do_guard(std::string_view formula,
                                  std::size_t      max_iterations)
{
    std::vector<splice> splices;
    std::size_t loop_count = 0;
    std::string preamble;
    std::string limit;
    pos_scanner sc{formula};

    for (;;)
    {
        sc.skip_noise();
        if (sc.at_end()) break;
        if (sc.peek() == '\'') { sc.skip_string(); continue; }
        if (!pos_scanner::is_ident_start(sc.peek()))
        {
            sc.advance();
            continue;
        }

        // Locate the condition first. Ordinary symbols and incomplete loops
        // require neither a guard name nor any formatting.
        const std::string_view sym = sc.read_symbol();
        edit_kind kind = edit_kind::regular;
        std::size_t begin, end;
        if (sym == "for")
        {
            sc.skip_noise();
            if (sc.peek() != '(') continue;
            sc.advance();
            const auto first = sc.find_semicolon_at_depth0();
            if (first == std::string_view::npos) continue;
            sc.seek(first + 1);
            end = sc.find_semicolon_at_depth0();
            if (end == std::string_view::npos) continue;

            // Insert an empty condition before its whitespace and comments.
            // Otherwise leave that prefix outside the guarded expression.
            pos_scanner cond{formula};
            cond.seek(first + 1);
            cond.skip_noise();
            begin = cond.pos();
            if (begin >= end)
            {
                begin = first + 1;
                kind = edit_kind::empty_for;
            }
            sc.seek(end + 1);
        }
        else if (sym == "while" || sym == "repeat")
        {
            const auto body = sc.pos();
            if (sym == "repeat")
            {
                if (sc.find_keyword_at_depth0("until") == std::string_view::npos)
                    continue;
                kind = edit_kind::until;
            }
            sc.skip_noise();
            if (sc.peek() != '(') continue;
            sc.advance();
            begin = sc.pos();
            end = sc.find_matching_rparen();
            if (end == std::string_view::npos) continue;

            // A repeat body may itself contain loops. Revisit it after
            // assigning the outer guard its number in source order.
            sc.seek(kind == edit_kind::until ? body : end + 1);
        }
        else continue;

        if (loop_count == 0)
            limit = std::to_string(max_iterations);
        preamble.append("var ");
        const auto name_pos = preamble.size();
        preamble.append(guard_prefix).append(std::to_string(loop_count++)).append("__");
        const auto name_size = static_cast<unsigned>(preamble.size() - name_pos);
        preamble.append(" := 0; ");

        if (kind == edit_kind::until)
            splices.push_back({begin, edit_kind::open});
        splices.push_back({kind == edit_kind::until ? end : begin, kind, name_size, name_pos});
        if (kind == edit_kind::regular)
            splices.push_back({end, edit_kind::close});
    }

    if (loop_count > 0)
        splices.push_back({0, edit_kind::declarations});
    return {apply_splices(formula, splices, preamble, limit), loop_count};
}

} // namespace detail

// ─────────────────────────────────────────────────────────────────────────────
// Public API
// ─────────────────────────────────────────────────────────────────────────────

/// Rewrites every `for`, `while`, and `repeat...until` loop in `formula` to
/// terminate after at most `max_iterations` iterations.
///
/// For each loop N (0-based, in textual order) a guard variable named
///   mmutils_loop_guard_N__
/// is injected into the loop's controlling condition.  A corresponding
/// `var mmutils_loop_guard_N__ := 0;` declaration is prepended to the
/// returned formula so no symbol_table registration is required.
///
/// Comments (`//`, `#`, `/* */`) and single-quoted string literals are
/// correctly skipped; keywords appearing inside them are not modified.
inline loop_guard_result guard_formula_loops(
    std::string_view formula,
    std::size_t      max_iterations = 1'000'000)
{
    return detail::do_guard(formula, max_iterations);
}

} // namespace exprtk
} // namespace openext
} // namespace mmupp

#endif // MMUPP_OPENEXT_EXPRTK_LOOP_GUARD_H_INCLUDED
