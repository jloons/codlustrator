#include "toon/formatter.h"

#include "toon/parser.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace codlustrator::toon {

namespace {

enum class LineKind {
    Blank,
    CommentOnly,
    Code,
};

struct RawLine {
    uint32_t line_no = 0; // 1-based
    LineKind kind = LineKind::Blank;
    uint32_t raw_indent = 0;
    uint32_t canon_indent = 0;
    std::string code;           // trimmed logical code (without inline comment)
    std::string pre_comment_ws; // whitespace between code and inline comment
    std::string comment;        // '//...' comment text (trailing spaces stripped)
};

enum class FrameKind {
    ObjectOrList,
    ListItemObject,
    Table,
};

struct ScopeFrame {
    FrameKind kind = FrameKind::ObjectOrList;
    uint32_t parent_raw_indent = 0; // pop when next Code line has raw_indent <= this
    uint32_t canon_indent = 0;      // child_canon_indent for ObjectOrList, item_canon_indent for
                                    // ListItemObject, row_canon_indent for Table
    // For ListItemObject:
    uint32_t dash_canon_indent = 0;
    uint32_t item_raw_indent = 0;
    // For Table:
    size_t header_line_idx = 0;
    size_t lbrack_offset = 0;
    size_t rbrack_offset = 0;
    std::optional<uint32_t> row_raw_indent;
    size_t actual_rows = 0;
};

struct LineSnapshot {
    uint32_t opener_raw_indent = 0;
    uint32_t opener_child_canon = 0;
    bool opened_block = false;
    std::vector<ScopeFrame> stack;
};

struct ArrayHeaderInfo {
    size_t lbrack = 0; // byte offset in the inspected key/line string
    size_t rbrack = 0; // byte offset of ']'
    bool has_columns = false;
    std::string_view rhs;
};

std::string_view trim_spaces(std::string_view sv) noexcept {
    while (!sv.empty() && sv.front() == ' ') {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && sv.back() == ' ') {
        sv.remove_suffix(1);
    }
    return sv;
}

bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_all_digits(std::string_view sv) noexcept {
    if (sv.empty())
        return false;
    for (char c : sv) {
        if (!is_digit(c))
            return false;
    }
    return true;
}

bool is_list_marker(std::string_view sv) noexcept {
    return sv == "-" || (sv.size() >= 2 && sv[0] == '-' && sv[1] == ' ');
}

// Finds the key-separating ':' outside quotes, brackets, and braces (mirrors parser.cpp).
std::optional<size_t> find_key_colon(std::string_view sv) noexcept {
    bool in_quotes = false;
    bool escaped = false;
    int bracket_depth = 0;
    int brace_depth = 0;

    for (size_t i = 0; i < sv.size(); ++i) {
        const char c = sv[i];
        if (in_quotes) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_quotes = false;
            }
            continue;
        }
        if (c == '"') {
            in_quotes = true;
        } else if (c == '[') {
            ++bracket_depth;
        } else if (c == ']' && bracket_depth > 0) {
            --bracket_depth;
        } else if (c == '{') {
            ++brace_depth;
        } else if (c == '}' && brace_depth > 0) {
            --brace_depth;
        } else if (c == ':' && bracket_depth == 0 && brace_depth == 0) {
            if (i + 1 == sv.size() || sv[i + 1] == ' ') {
                return i;
            }
        }
    }
    return std::nullopt;
}

size_t split_comma_count(std::string_view sv) noexcept {
    if (sv.empty())
        return 0;
    bool in_quotes = false;
    bool escaped = false;
    size_t count = 1;
    for (size_t i = 0; i < sv.size(); ++i) {
        const char c = sv[i];
        if (in_quotes) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_quotes = false;
            }
            continue;
        }
        if (c == '"') {
            in_quotes = true;
        } else if (c == ',') {
            ++count;
        }
    }
    return count;
}

std::optional<ArrayHeaderInfo> parse_array_header(std::string_view sv,
                                                  bool allow_empty_brackets) noexcept {
    const auto colon = find_key_colon(sv);
    if (!colon.has_value())
        return std::nullopt;

    std::string_view raw_lhs = sv.substr(0, *colon);
    size_t lhs_lead = 0;
    while (lhs_lead < raw_lhs.size() && raw_lhs[lhs_lead] == ' ')
        ++lhs_lead;
    std::string_view lhs = trim_spaces(raw_lhs);
    if (lhs.empty() || lhs.front() == '"')
        return std::nullopt;

    const size_t lbrack_rel = lhs.find('[');
    if (lbrack_rel == std::string_view::npos)
        return std::nullopt;
    const size_t rbrack_rel = lhs.find(']', lbrack_rel + 1);
    if (rbrack_rel == std::string_view::npos)
        return std::nullopt;

    const std::string_view count_part =
        trim_spaces(lhs.substr(lbrack_rel + 1, rbrack_rel - lbrack_rel - 1));
    if (count_part.empty()) {
        if (!allow_empty_brackets)
            return std::nullopt;
    } else if (!is_all_digits(count_part)) {
        return std::nullopt;
    }

    const std::string_view rest = trim_spaces(lhs.substr(rbrack_rel + 1));
    bool has_columns = false;
    if (!rest.empty()) {
        if (rest.front() != '{' || rest.back() != '}')
            return std::nullopt;
        has_columns = true;
    }

    const std::string_view rhs = trim_spaces(sv.substr(*colon + 1));
    return ArrayHeaderInfo{lhs_lead + lbrack_rel, lhs_lead + rbrack_rel, has_columns, rhs};
}

void rewrite_count_header(std::string& code, size_t lbrack, size_t rbrack, size_t actual_count,
                          size_t& fixed_counter) {
    if (lbrack >= code.size() || rbrack <= lbrack || rbrack >= code.size())
        return;
    if (code[lbrack] != '[' || code[rbrack] != ']')
        return;
    const std::string_view old_text(code.data() + lbrack + 1, rbrack - lbrack - 1);
    const std::string new_text = std::to_string(actual_count);
    if (old_text != new_text) {
        code.replace(lbrack + 1, rbrack - lbrack - 1, new_text);
        ++fixed_counter;
    }
}

bool has_empty_rhs(std::string_view sv) noexcept {
    const auto colon = find_key_colon(sv);
    if (!colon.has_value())
        return false;
    return trim_spaces(sv.substr(*colon + 1)).empty();
}

} // namespace

Result<FormatResult> format_string(std::string_view source, std::string_view filename,
                                   const FormatOptions& options) {
    Diagnostics diags;
    std::vector<RawLine> lines;

    // 1. Decompose source into raw lines while rejecting tabs and splitting '//' comments.
    size_t pos = 0;
    uint32_t line_no = 1;
    while (pos <= source.size()) {
        const size_t nl = source.find('\n', pos);
        const size_t end = (nl == std::string_view::npos) ? source.size() : nl;
        std::string_view raw = source.substr(pos, end - pos);
        if (!raw.empty() && raw.back() == '\r') {
            raw.remove_suffix(1);
        }

        // Handle trailing empty slice after final '\n' cleanly (not a separate blank line).
        if (nl == std::string_view::npos && raw.empty() && pos == source.size() && !lines.empty()) {
            break;
        }

        RawLine rl;
        rl.line_no = line_no;

        uint32_t indent = 0;
        size_t i = 0;
        while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t')) {
            if (raw[i] == '\t') {
                diags.add_error(
                    "E101", "tabs are not allowed for indentation",
                    SourceSpan{std::string(filename), line_no, static_cast<uint32_t>(i + 1), 1});
                return Result<FormatResult>::err(std::move(diags));
            }
            ++indent;
            ++i;
        }

        if (i >= raw.size()) {
            rl.kind = LineKind::Blank;
        } else {
            size_t comment_pos = raw.size();
            bool in_quotes = false;
            bool escaped = false;
            for (size_t k = i; k < raw.size(); ++k) {
                const char c = raw[k];
                if (in_quotes) {
                    if (escaped) {
                        escaped = false;
                    } else if (c == '\\') {
                        escaped = true;
                    } else if (c == '"') {
                        in_quotes = false;
                    }
                    continue;
                }
                if (c == '"') {
                    in_quotes = true;
                } else if (c == '/' && k + 1 < raw.size() && raw[k + 1] == '/') {
                    if (k == i || raw[k - 1] == ' ') {
                        comment_pos = k;
                        break;
                    }
                }
            }

            rl.raw_indent = indent;
            if (comment_pos == i) {
                rl.kind = LineKind::CommentOnly;
                std::string_view comm = raw.substr(comment_pos);
                while (!comm.empty() && comm.back() == ' ') {
                    comm.remove_suffix(1);
                }
                rl.comment = std::string(comm);
            } else {
                rl.kind = LineKind::Code;
                std::string_view code_part = raw.substr(i, comment_pos - i);
                size_t code_end = code_part.size();
                while (code_end > 0 && code_part[code_end - 1] == ' ') {
                    --code_end;
                }
                rl.code = std::string(code_part.substr(0, code_end));
                if (comment_pos < raw.size()) {
                    rl.pre_comment_ws = std::string(code_part.substr(code_end));
                    std::string_view comm = raw.substr(comment_pos);
                    while (!comm.empty() && comm.back() == ' ') {
                        comm.remove_suffix(1);
                    }
                    rl.comment = std::string(comm);
                }
            }
        }

        lines.push_back(std::move(rl));
        if (nl == std::string_view::npos)
            break;
        pos = nl + 1;
        ++line_no;
    }

    // 2. Structural pass: assign canonical 2-space indent to Code lines & track table row counts.
    std::vector<ScopeFrame> stack;
    std::vector<LineSnapshot> snapshots(lines.size());
    size_t fixed_count_headers = 0;

    auto pop_top = [&]() {
        const ScopeFrame popped = stack.back();
        stack.pop_back();
        if (popped.kind == FrameKind::Table && options.fix_counts) {
            rewrite_count_header(lines[popped.header_line_idx].code, popped.lbrack_offset,
                                 popped.rbrack_offset, popped.actual_rows, fixed_count_headers);
        }
    };

    for (size_t idx = 0; idx < lines.size(); ++idx) {
        RawLine& line = lines[idx];
        if (line.kind != LineKind::Code) {
            if (!stack.empty()) {
                snapshots[idx].stack = stack;
            }
            if (idx > 0 && snapshots[idx - 1].opened_block) {
                snapshots[idx].opened_block = true;
                snapshots[idx].opener_raw_indent = snapshots[idx - 1].opener_raw_indent;
                snapshots[idx].opener_child_canon = snapshots[idx - 1].opener_child_canon;
            }
            continue;
        }

        while (!stack.empty() && line.raw_indent <= stack.back().parent_raw_indent) {
            pop_top();
        }

        bool is_table_row = false;
        while (!stack.empty() && stack.back().kind == FrameKind::Table) {
            ScopeFrame& tbl = stack.back();
            if (!tbl.row_raw_indent.has_value()) {
                tbl.row_raw_indent = line.raw_indent;
            }
            if (line.raw_indent == *tbl.row_raw_indent) {
                line.canon_indent = tbl.canon_indent;
                ++tbl.actual_rows;
                is_table_row = true;
                break;
            }
            // Unexpected indentation inside table; close table and re-evaluate against parent.
            pop_top();
            while (!stack.empty() && line.raw_indent <= stack.back().parent_raw_indent) {
                pop_top();
            }
        }

        if (is_table_row) {
            snapshots[idx].stack = stack;
            continue;
        }

        line.canon_indent = stack.empty() ? 0u : stack.back().canon_indent;

        LineSnapshot snap;
        const std::string_view code_sv = line.code;

        if (is_list_marker(code_sv)) {
            if (code_sv == "-") {
                stack.push_back(ScopeFrame{FrameKind::ObjectOrList, line.raw_indent,
                                           line.canon_indent + 2, 0, 0, 0, 0, 0, std::nullopt, 0});
                snap.opened_block = true;
                snap.opener_raw_indent = line.raw_indent;
                snap.opener_child_canon = line.canon_indent + 2;
            } else {
                size_t sp = 1;
                while (sp < code_sv.size() && code_sv[sp] == ' ')
                    ++sp;
                const uint32_t item_raw_indent = line.raw_indent + static_cast<uint32_t>(sp);
                const std::string after_dash(code_sv.substr(sp));
                line.code = "- " + after_dash;
                const std::string_view after_sv = after_dash;

                if (find_key_colon(after_sv).has_value()) {
                    const uint32_t item_canon_indent = line.canon_indent + 2;
                    stack.push_back(ScopeFrame{FrameKind::ListItemObject, line.raw_indent,
                                               item_canon_indent, line.canon_indent,
                                               item_raw_indent, 0, 0, 0, std::nullopt, 0});

                    if (auto ah = parse_array_header(after_sv, options.fix_counts)) {
                        if (!ah->rhs.empty() && !ah->has_columns && options.fix_counts) {
                            const size_t n = split_comma_count(ah->rhs);
                            rewrite_count_header(line.code, ah->lbrack + 2, ah->rbrack + 2, n,
                                                 fixed_count_headers);
                        } else if (ah->rhs.empty()) {
                            stack.push_back(ScopeFrame{
                                FrameKind::Table, item_raw_indent, item_canon_indent + 2, 0, 0, idx,
                                ah->lbrack + 2, ah->rbrack + 2, std::nullopt, 0});
                            snap.opened_block = true;
                            snap.opener_raw_indent = item_raw_indent;
                            snap.opener_child_canon = item_canon_indent + 2;
                        }
                    } else if (has_empty_rhs(after_sv)) {
                        stack.push_back(ScopeFrame{FrameKind::ObjectOrList, item_raw_indent,
                                                   item_canon_indent + 2, 0, 0, 0, 0, 0,
                                                   std::nullopt, 0});
                        snap.opened_block = true;
                        snap.opener_raw_indent = item_raw_indent;
                        snap.opener_child_canon = item_canon_indent + 2;
                    }
                }
            }
        } else {
            if (auto ah = parse_array_header(code_sv, options.fix_counts)) {
                if (!ah->rhs.empty() && !ah->has_columns && options.fix_counts) {
                    const size_t n = split_comma_count(ah->rhs);
                    rewrite_count_header(line.code, ah->lbrack, ah->rbrack, n, fixed_count_headers);
                } else if (ah->rhs.empty()) {
                    stack.push_back(ScopeFrame{FrameKind::Table, line.raw_indent,
                                               line.canon_indent + 2, 0, 0, idx, ah->lbrack,
                                               ah->rbrack, std::nullopt, 0});
                    snap.opened_block = true;
                    snap.opener_raw_indent = line.raw_indent;
                    snap.opener_child_canon = line.canon_indent + 2;
                }
            } else if (has_empty_rhs(code_sv)) {
                stack.push_back(ScopeFrame{FrameKind::ObjectOrList, line.raw_indent,
                                           line.canon_indent + 2, 0, 0, 0, 0, 0, std::nullopt, 0});
                snap.opened_block = true;
                snap.opener_raw_indent = line.raw_indent;
                snap.opener_child_canon = line.canon_indent + 2;
            }
        }

        snap.stack = stack;
        snapshots[idx] = std::move(snap);
    }

    while (!stack.empty()) {
        pop_top();
    }

    // 3. Assign canonical indentation to CommentOnly lines.
    for (size_t idx = 0; idx < lines.size(); ++idx) {
        RawLine& line = lines[idx];
        if (line.kind != LineKind::CommentOnly)
            continue;

        if (line.raw_indent == 0) {
            line.canon_indent = 0;
            continue;
        }

        bool matched_next = false;
        for (size_t j = idx + 1; j < lines.size(); ++j) {
            if (lines[j].kind == LineKind::Code) {
                if (lines[j].raw_indent == line.raw_indent) {
                    line.canon_indent = lines[j].canon_indent;
                    matched_next = true;
                }
                break;
            }
        }
        if (matched_next)
            continue;

        const LineSnapshot& snap = snapshots[idx];
        if (snap.opened_block && line.raw_indent > snap.opener_raw_indent) {
            line.canon_indent = snap.opener_child_canon;
            continue;
        }

        uint32_t chosen = 0;
        for (auto it = snap.stack.rbegin(); it != snap.stack.rend(); ++it) {
            if (it->kind == FrameKind::ListItemObject) {
                if (it->item_raw_indent <= line.raw_indent) {
                    chosen = it->canon_indent;
                    break;
                }
            } else if (it->kind == FrameKind::Table) {
                if (it->row_raw_indent.has_value() && *it->row_raw_indent <= line.raw_indent) {
                    chosen = it->canon_indent;
                    break;
                }
                if (it->parent_raw_indent < line.raw_indent) {
                    chosen = it->canon_indent;
                    break;
                }
            } else {
                if (it->parent_raw_indent < line.raw_indent) {
                    chosen = it->canon_indent;
                    break;
                }
            }
        }
        line.canon_indent = chosen;
    }

    // 4. Emit formatted output (collapse >=2 blank lines to 1, trim trailing blanks, single '\n').
    size_t last_non_blank = lines.size();
    for (size_t idx = lines.size(); idx > 0; --idx) {
        if (lines[idx - 1].kind != LineKind::Blank) {
            last_non_blank = idx - 1;
            break;
        }
    }

    std::string out;
    out.reserve(source.size() + 32);

    if (last_non_blank < lines.size()) {
        bool prev_blank = false;
        size_t first_non_blank = 0;
        while (first_non_blank <= last_non_blank &&
               lines[first_non_blank].kind == LineKind::Blank) {
            ++first_non_blank;
        }
        for (size_t idx = first_non_blank; idx <= last_non_blank; ++idx) {
            const RawLine& line = lines[idx];
            if (line.kind == LineKind::Blank) {
                if (!prev_blank) {
                    out.push_back('\n');
                    prev_blank = true;
                }
                continue;
            }
            prev_blank = false;
            out.append(line.canon_indent, ' ');
            if (line.kind == LineKind::CommentOnly) {
                out += line.comment;
            } else {
                out += line.code;
                if (!line.comment.empty()) {
                    out += line.pre_comment_ws;
                    out += line.comment;
                }
            }
            out.push_back('\n');
        }
    }

    // 5. Post-validate formatted TOON with the strict parser.
    auto parsed = parse_string(out, filename);
    if (!parsed.ok()) {
        return Result<FormatResult>::err(parsed.take_diagnostics());
    }

    FormatResult result;
    result.changed = (out != source);
    result.formatted = std::move(out);
    result.fixed_count_headers = fixed_count_headers;
    return Result<FormatResult>::ok(std::move(result));
}

} // namespace codlustrator::toon
