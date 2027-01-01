#include "toon/parser.h"

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace codlustrator::toon {

namespace {

struct LogicalLine {
    uint32_t line_no = 0; // 1-based
    uint32_t indent = 0;  // leading spaces count
    std::string text;     // trimmed logical content (starts at column indent + 1)
};

struct Slice {
    std::string_view text;
    uint32_t col = 1; // 1-based column
};

struct KeyHeader {
    std::string key;
    SourceSpan key_span;
    bool is_table = false;
    size_t expected_rows = 0;
    std::vector<std::string> columns;
    Slice rhs;
};

Slice trim_slice(std::string_view sv, uint32_t base_col) {
    size_t start = 0;
    while (start < sv.size() && sv[start] == ' ') {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && sv[end - 1] == ' ') {
        --end;
    }
    return Slice{sv.substr(start, end - start), base_col + static_cast<uint32_t>(start)};
}

bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_strict_int(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    size_t i = (sv[0] == '-') ? 1 : 0;
    if (i >= sv.size()) {
        return false;
    }
    for (; i < sv.size(); ++i) {
        if (!is_digit(sv[i])) {
            return false;
        }
    }
    return true;
}

bool is_strict_float(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    size_t i = (sv[0] == '-') ? 1 : 0;
    if (i >= sv.size() || !is_digit(sv[i])) {
        return false;
    }
    while (i < sv.size() && is_digit(sv[i])) {
        ++i;
    }
    bool has_dot = false;
    bool has_exp = false;
    if (i < sv.size() && sv[i] == '.') {
        has_dot = true;
        ++i;
        if (i >= sv.size() || !is_digit(sv[i])) {
            return false;
        }
        while (i < sv.size() && is_digit(sv[i])) {
            ++i;
        }
    }
    if (i < sv.size() && (sv[i] == 'e' || sv[i] == 'E')) {
        has_exp = true;
        ++i;
        if (i < sv.size() && (sv[i] == '+' || sv[i] == '-')) {
            ++i;
        }
        if (i >= sv.size() || !is_digit(sv[i])) {
            return false;
        }
        while (i < sv.size() && is_digit(sv[i])) {
            ++i;
        }
    }
    return (has_dot || has_exp) && i == sv.size();
}

// Finds the key-separating ':' outside quotes, brackets, and braces.
std::optional<size_t> find_key_colon(std::string_view sv) {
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
            // Require ':' at end of line or followed by space so URLs like https:// aren't split.
            if (i + 1 == sv.size() || sv[i + 1] == ' ') {
                return i;
            }
        }
    }
    return std::nullopt;
}

bool is_list_marker(std::string_view sv) noexcept {
    return sv == "-" || (sv.size() >= 2 && sv[0] == '-' && sv[1] == ' ');
}

class Parser {
public:
    Parser(std::string_view source, std::string filename)
        : filename_(std::move(filename)) {
        preprocess_lines(source);
    }

    Result<DocNode> parse() {
        DocNode root;
        root.span = SourceSpan{filename_, 1, 1, 0};
        root.value = DocNode::Object{};

        if (lines_.empty()) {
            if (diags_.has_errors()) {
                return Result<DocNode>::err(std::move(diags_));
            }
            return Result<DocNode>::ok(std::move(root), std::move(diags_));
        }

        const uint32_t root_indent = lines_[0].indent;
        if (root_indent != 0) {
            diags_.add_error("E102", "top-level entries must not be indented",
                             make_span(lines_[0].line_no, 1, root_indent));
        }

        if (is_list_marker(lines_[0].text)) {
            root = parse_list_block(root_indent);
        } else {
            root = parse_object_block(root_indent, false, 0);
        }

        if (idx_ < lines_.size()) {
            diags_.add_error("E102", "inconsistent indentation",
                             make_span(lines_[idx_].line_no, 1, lines_[idx_].indent + 1));
        }

        if (diags_.has_errors()) {
            return Result<DocNode>::err(std::move(diags_));
        }
        return Result<DocNode>::ok(std::move(root), std::move(diags_));
    }

private:
    SourceSpan make_span(uint32_t line, uint32_t col, uint32_t len) const {
        return SourceSpan{filename_, line, col, len};
    }

    void preprocess_lines(std::string_view source) {
        size_t pos = 0;
        uint32_t line_no = 1;
        while (pos <= source.size()) {
            size_t nl = source.find('\n', pos);
            size_t end = (nl == std::string_view::npos) ? source.size() : nl;
            std::string_view raw = source.substr(pos, end - pos);
            if (!raw.empty() && raw.back() == '\r') {
                raw.remove_suffix(1);
            }

            // Count leading indentation and reject tabs.
            uint32_t indent = 0;
            bool has_tab = false;
            size_t i = 0;
            while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t')) {
                if (raw[i] == '\t') {
                    diags_.add_error("E101", "tabs are not allowed for indentation",
                                     make_span(line_no, static_cast<uint32_t>(i + 1), 1));
                    has_tab = true;
                    break;
                }
                ++indent;
                ++i;
            }

            if (!has_tab && i < raw.size()) {
                // Strip '//' comments at start of logical line or preceded by whitespace outside quotes.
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

                std::string_view content = raw.substr(i, comment_pos - i);
                while (!content.empty() && content.back() == ' ') {
                    content.remove_suffix(1);
                }

                if (!content.empty()) {
                    lines_.push_back(LogicalLine{line_no, indent, std::string(content)});
                }
            }

            if (nl == std::string_view::npos) {
                break;
            }
            pos = nl + 1;
            ++line_no;
        }
    }

    std::string parse_quoted_string(std::string_view sv, uint32_t line_no, uint32_t col) {
        std::string out;
        out.reserve(sv.size());
        size_t i = 1; // skip opening '"'
        bool closed = false;
        while (i < sv.size()) {
            const char c = sv[i];
            if (c == '"') {
                closed = true;
                ++i;
                break;
            }
            if (c == '\\') {
                if (i + 1 >= sv.size()) {
                    diags_.add_error("E107", "incomplete escape sequence in string literal",
                                     make_span(line_no, col + static_cast<uint32_t>(i), 1));
                    return out;
                }
                const char esc = sv[i + 1];
                switch (esc) {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    default:
                        diags_.add_error(
                            "E107",
                            std::string("invalid escape sequence '\\") + esc + "'",
                            make_span(line_no, col + static_cast<uint32_t>(i), 2));
                        break;
                }
                i += 2;
                continue;
            }
            out.push_back(c);
            ++i;
        }

        if (!closed) {
            diags_.add_error("E108", "unterminated string literal",
                             make_span(line_no, col, static_cast<uint32_t>(sv.size())));
            return out;
        }

        // Check for unexpected trailing characters after closing quote.
        while (i < sv.size() && sv[i] == ' ') {
            ++i;
        }
        if (i < sv.size()) {
            diags_.add_error("E109", "unexpected trailing characters after quoted string",
                             make_span(line_no, col + static_cast<uint32_t>(i),
                                       static_cast<uint32_t>(sv.size() - i)));
        }
        return out;
    }

    std::vector<Slice> split_comma_slices(std::string_view sv, uint32_t base_col,
                                          bool respect_brackets) {
        std::vector<Slice> parts;
        bool in_quotes = false;
        bool escaped = false;
        int bracket_depth = 0;
        int brace_depth = 0;
        int paren_depth = 0;
        size_t start = 0;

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
            } else if (respect_brackets && c == '[') {
                ++bracket_depth;
            } else if (respect_brackets && c == ']' && bracket_depth > 0) {
                --bracket_depth;
            } else if (respect_brackets && c == '{') {
                ++brace_depth;
            } else if (respect_brackets && c == '}' && brace_depth > 0) {
                --brace_depth;
            } else if (respect_brackets && c == '(') {
                ++paren_depth;
            } else if (respect_brackets && c == ')' && paren_depth > 0) {
                --paren_depth;
            } else if (c == ',' && bracket_depth == 0 && brace_depth == 0 && paren_depth == 0) {
                parts.push_back(
                    trim_slice(sv.substr(start, i - start), base_col + static_cast<uint32_t>(start)));
                start = i + 1;
            }
        }
        parts.push_back(
            trim_slice(sv.substr(start), base_col + static_cast<uint32_t>(start)));
        return parts;
    }

    DocNode parse_inline_object(std::string_view sv, uint32_t line_no, uint32_t col) {
        DocNode node;
        node.span = make_span(line_no, col, static_cast<uint32_t>(sv.size()));
        node.value = DocNode::Object{};

        bool in_quotes = false;
        bool escaped = false;
        int depth = 0;
        size_t close_pos = std::string_view::npos;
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
            } else if (c == '{') {
                ++depth;
            } else if (c == '}') {
                --depth;
                if (depth == 0) {
                    close_pos = i;
                    break;
                }
            }
        }

        if (close_pos == std::string_view::npos) {
            diags_.add_error("E104", "unterminated inline object '{'", make_span(line_no, col, 1));
            return node;
        }

        size_t trailing = close_pos + 1;
        while (trailing < sv.size() && sv[trailing] == ' ') {
            ++trailing;
        }
        if (trailing < sv.size()) {
            diags_.add_error("E104", "unexpected trailing characters after inline object",
                             make_span(line_no, col + static_cast<uint32_t>(trailing),
                                       static_cast<uint32_t>(sv.size() - trailing)));
        }

        const Slice inner = trim_slice(sv.substr(1, close_pos - 1), col + 1);
        if (inner.text.empty()) {
            return node;
        }

        auto& fields = std::get<DocNode::Object>(node.value);
        auto parts = split_comma_slices(inner.text, inner.col, true);
        fields.reserve(parts.size());
        for (const auto& part : parts) {
            if (part.text.empty()) {
                diags_.add_error("E104", "empty entry in inline object",
                                 make_span(line_no, part.col, 1));
                continue;
            }
            const auto colon = find_key_colon(part.text);
            if (!colon.has_value()) {
                diags_.add_error("E104", "expected 'key: value' entry in inline object",
                                 make_span(line_no, part.col,
                                           static_cast<uint32_t>(part.text.size())));
                continue;
            }
            const Slice lhs = trim_slice(part.text.substr(0, *colon), part.col);
            const Slice rhs = trim_slice(part.text.substr(*colon + 1),
                                         part.col + static_cast<uint32_t>(*colon + 1));
            if (lhs.text.empty()) {
                diags_.add_error("E104", "missing key before ':' in inline object",
                                 make_span(line_no, part.col + static_cast<uint32_t>(*colon), 1));
                continue;
            }
            std::string key;
            if (lhs.text.front() == '"') {
                key = parse_quoted_string(lhs.text, line_no, lhs.col);
            } else {
                key = std::string(lhs.text);
            }
            SourceSpan key_span =
                make_span(line_no, lhs.col, static_cast<uint32_t>(lhs.text.size()));
            DocNode val = parse_inline_value(rhs.text, line_no, rhs.col);
            fields.push_back(DocField{std::move(key), key_span, std::move(val)});
        }
        return node;
    }

    DocNode parse_inline_array(std::string_view sv, uint32_t line_no, uint32_t col) {
        DocNode node;
        node.span = make_span(line_no, col, static_cast<uint32_t>(sv.size()));
        node.value = DocNode::Array{};

        bool in_quotes = false;
        bool escaped = false;
        int depth = 0;
        size_t close_pos = std::string_view::npos;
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
                ++depth;
            } else if (c == ']') {
                --depth;
                if (depth == 0) {
                    close_pos = i;
                    break;
                }
            }
        }

        if (close_pos == std::string_view::npos) {
            diags_.add_error("E104", "unterminated inline array '['", make_span(line_no, col, 1));
            return node;
        }

        size_t trailing = close_pos + 1;
        while (trailing < sv.size() && sv[trailing] == ' ') {
            ++trailing;
        }
        if (trailing < sv.size()) {
            diags_.add_error("E104", "unexpected trailing characters after inline array",
                             make_span(line_no, col + static_cast<uint32_t>(trailing),
                                       static_cast<uint32_t>(sv.size() - trailing)));
        }

        const Slice inner = trim_slice(sv.substr(1, close_pos - 1), col + 1);
        if (inner.text.empty()) {
            return node;
        }

        auto& arr = std::get<DocNode::Array>(node.value);
        auto parts = split_comma_slices(inner.text, inner.col, true);
        arr.reserve(parts.size());
        for (const auto& part : parts) {
            if (part.text.empty()) {
                diags_.add_error("E104", "empty element in inline array",
                                 make_span(line_no, part.col, 1));
                continue;
            }
            arr.push_back(parse_inline_value(part.text, line_no, part.col));
        }
        return node;
    }

    DocNode parse_inline_value(std::string_view raw, uint32_t line_no, uint32_t base_col) {
        const Slice s = trim_slice(raw, base_col);
        DocNode node;
        node.span = make_span(line_no, s.col, static_cast<uint32_t>(s.text.size()));

        if (s.text.empty() || s.text == "null") {
            node.value = std::monostate{};
            return node;
        }
        if (s.text.front() == '[') {
            return parse_inline_array(s.text, line_no, s.col);
        }
        if (s.text.front() == '{') {
            return parse_inline_object(s.text, line_no, s.col);
        }
        if (s.text.front() == '"') {
            node.value = parse_quoted_string(s.text, line_no, s.col);
            node.was_quoted = true;
            return node;
        }
        if (s.text == "true") {
            node.value = true;
            return node;
        }
        if (s.text == "false") {
            node.value = false;
            return node;
        }
        if (is_strict_int(s.text)) {
            int64_t val = 0;
            const auto res = std::from_chars(s.text.data(), s.text.data() + s.text.size(), val);
            if (res.ec == std::errc{} && res.ptr == s.text.data() + s.text.size()) {
                node.value = val;
                return node;
            }
        }
        if (is_strict_float(s.text)) {
            std::string tmp(s.text);
            char* end = nullptr;
            const double val = std::strtod(tmp.c_str(), &end);
            if (end == tmp.c_str() + tmp.size()) {
                node.value = val;
                return node;
            }
        }

        node.value = std::string(s.text);
        return node;
    }

    std::optional<KeyHeader> parse_key_header(std::string_view sv, uint32_t line_no,
                                              uint32_t base_col) {
        const auto colon = find_key_colon(sv);
        if (!colon.has_value()) {
            return std::nullopt;
        }

        KeyHeader hdr;
        const Slice lhs = trim_slice(sv.substr(0, *colon), base_col);
        hdr.rhs = trim_slice(sv.substr(*colon + 1), base_col + static_cast<uint32_t>(*colon + 1));

        if (lhs.text.empty()) {
            diags_.add_error("E102", "missing key before ':'",
                             make_span(line_no, base_col + static_cast<uint32_t>(*colon), 1));
            return std::nullopt;
        }

        if (lhs.text.front() == '"') {
            hdr.key = parse_quoted_string(lhs.text, line_no, lhs.col);
            hdr.key_span = make_span(line_no, lhs.col, static_cast<uint32_t>(lhs.text.size()));
            return hdr;
        }

        // Check for TOON tabular header: name[N]{col1,col2} or name[N]
        const size_t lbrack = lhs.text.find('[');
        if (lbrack != std::string_view::npos) {
            const size_t rbrack = lhs.text.find(']', lbrack + 1);
            if (rbrack == std::string_view::npos) {
                diags_.add_error("E105", "unterminated '[' in tabular array header",
                                 make_span(line_no, lhs.col + static_cast<uint32_t>(lbrack), 1));
                return std::nullopt;
            }

            const Slice name_part = trim_slice(lhs.text.substr(0, lbrack), lhs.col);
            const Slice count_part =
                trim_slice(lhs.text.substr(lbrack + 1, rbrack - lbrack - 1),
                           lhs.col + static_cast<uint32_t>(lbrack + 1));

            size_t count = 0;
            const auto cres =
                std::from_chars(count_part.text.data(),
                                count_part.text.data() + count_part.text.size(), count);
            if (count_part.text.empty() || cres.ec != std::errc{} ||
                cres.ptr != count_part.text.data() + count_part.text.size()) {
                diags_.add_error("E105", "expected non-negative integer row count inside '[...]'",
                                 make_span(line_no, count_part.col,
                                           static_cast<uint32_t>(count_part.text.size())));
                return std::nullopt;
            }

            hdr.key = std::string(name_part.text);
            hdr.key_span =
                make_span(line_no, name_part.col, static_cast<uint32_t>(name_part.text.size()));
            hdr.is_table = true;
            hdr.expected_rows = count;

            const Slice rest =
                trim_slice(lhs.text.substr(rbrack + 1), lhs.col + static_cast<uint32_t>(rbrack + 1));
            if (!rest.text.empty()) {
                if (rest.text.front() != '{' || rest.text.back() != '}') {
                    diags_.add_error("E105", "expected '{col1,col2,...}' after '[N]' in table header",
                                     make_span(line_no, rest.col,
                                               static_cast<uint32_t>(rest.text.size())));
                    return std::nullopt;
                }
                const Slice cols_inner =
                    trim_slice(rest.text.substr(1, rest.text.size() - 2), rest.col + 1);
                if (cols_inner.text.empty()) {
                    diags_.add_error("E105", "tabular column header '{}' cannot be empty",
                                     make_span(line_no, rest.col,
                                               static_cast<uint32_t>(rest.text.size())));
                    return std::nullopt;
                }
                auto col_parts = split_comma_slices(cols_inner.text, cols_inner.col, false);
                for (const auto& cp : col_parts) {
                    if (cp.text.empty()) {
                        diags_.add_error("E105", "empty column name in tabular header",
                                         make_span(line_no, cp.col, 1));
                        return std::nullopt;
                    }
                    hdr.columns.emplace_back(cp.text);
                }
            }
            return hdr;
        }

        hdr.key = std::string(lhs.text);
        hdr.key_span = make_span(line_no, lhs.col, static_cast<uint32_t>(lhs.text.size()));
        return hdr;
    }

    DocNode parse_table_value(const KeyHeader& hdr, uint32_t header_indent) {
        DocNode arr_node;
        arr_node.span = hdr.key_span;
        arr_node.value = DocNode::Array{};
        auto& rows = std::get<DocNode::Array>(arr_node.value);

        // Inline primitive TOON array: tags[3]: a,b,c
        if (!hdr.rhs.text.empty()) {
            if (!hdr.columns.empty()) {
                diags_.add_error("E105", "tabular array with '{columns}' cannot have inline values",
                                 make_span(hdr.key_span.line, hdr.rhs.col,
                                           static_cast<uint32_t>(hdr.rhs.text.size())));
                return arr_node;
            }
            auto parts = split_comma_slices(hdr.rhs.text, hdr.rhs.col, false);
            for (const auto& part : parts) {
                rows.push_back(parse_inline_value(part.text, hdr.key_span.line, part.col));
            }
            if (rows.size() != hdr.expected_rows) {
                diags_.add_error(
                    "E105",
                    "array '" + hdr.key + "' declared " + std::to_string(hdr.expected_rows) +
                        " items, found " + std::to_string(rows.size()),
                    hdr.key_span);
            }
            return arr_node;
        }

        // Indented rows below header.
        if (idx_ < lines_.size() && lines_[idx_].indent > header_indent) {
            const uint32_t row_indent = lines_[idx_].indent;
            while (idx_ < lines_.size() && lines_[idx_].indent == row_indent) {
                const LogicalLine& row_line = lines_[idx_++];
                const uint32_t row_col = row_line.indent + 1;

                if (hdr.columns.empty()) {
                    rows.push_back(parse_inline_value(row_line.text, row_line.line_no, row_col));
                    continue;
                }

                auto cells = split_comma_slices(row_line.text, row_col, false);
                if (cells.size() != hdr.columns.size()) {
                    std::string msg = "table '" + hdr.key + "' expects " +
                                      std::to_string(hdr.columns.size()) + " columns, found " +
                                      std::to_string(cells.size());
                    if (cells.size() > hdr.columns.size()) {
                        msg += " (hint: wrap expressions containing commas in double quotes)";
                    }
                    diags_.add_error(
                        "E106", std::move(msg),
                        make_span(row_line.line_no, row_col,
                                  static_cast<uint32_t>(row_line.text.size())));
                    continue;
                }

                DocNode row_obj;
                row_obj.span = make_span(row_line.line_no, row_col,
                                         static_cast<uint32_t>(row_line.text.size()));
                row_obj.value = DocNode::Object{};
                auto& fields = std::get<DocNode::Object>(row_obj.value);
                fields.reserve(hdr.columns.size());

                for (size_t c = 0; c < hdr.columns.size(); ++c) {
                    DocNode cell_val =
                        parse_inline_value(cells[c].text, row_line.line_no, cells[c].col);
                    SourceSpan cell_span = cell_val.span;
                    fields.push_back(DocField{hdr.columns[c], cell_span, std::move(cell_val)});
                }
                rows.push_back(std::move(row_obj));
            }
        }

        if (rows.size() != hdr.expected_rows) {
            diags_.add_error(
                "E105",
                "table '" + hdr.key + "' declared " + std::to_string(hdr.expected_rows) +
                    " rows, found " + std::to_string(rows.size()),
                hdr.key_span);
        }
        return arr_node;
    }

    DocNode parse_field_value(const KeyHeader& hdr, uint32_t field_indent) {
        if (hdr.is_table) {
            return parse_table_value(hdr, field_indent);
        }
        if (!hdr.rhs.text.empty()) {
            return parse_inline_value(hdr.rhs.text, hdr.key_span.line, hdr.rhs.col);
        }
        if (idx_ < lines_.size() && lines_[idx_].indent > field_indent) {
            const uint32_t child_indent = lines_[idx_].indent;
            if (is_list_marker(lines_[idx_].text)) {
                return parse_list_block(child_indent);
            }
            return parse_object_block(child_indent, true, field_indent);
        }

        DocNode empty_obj;
        empty_obj.span = hdr.key_span;
        empty_obj.value = DocNode::Object{};
        return empty_obj;
    }

    void insert_field(DocNode::Object& obj, DocField field) {
        for (const auto& existing : obj) {
            if (existing.key == field.key) {
                diags_.add_error(
                    "E103", "duplicate key '" + field.key + "'", field.key_span,
                    {DiagnosticNote{"first defined here", existing.key_span}});
                return;
            }
        }
        obj.push_back(std::move(field));
    }

    DocNode parse_object_block(uint32_t expected_indent, bool has_parent, uint32_t parent_indent) {
        DocNode obj_node;
        if (idx_ < lines_.size()) {
            obj_node.span = make_span(lines_[idx_].line_no, expected_indent + 1, 1);
        }
        obj_node.value = DocNode::Object{};
        auto& fields = std::get<DocNode::Object>(obj_node.value);

        while (idx_ < lines_.size() && lines_[idx_].indent == expected_indent) {
            const LogicalLine line = lines_[idx_];
            if (is_list_marker(line.text)) {
                diags_.add_error(
                    "E102",
                    "unexpected list item '-' inside object block (hint: indent block list items "
                    "deeper than their parent key)",
                    make_span(line.line_no, line.indent + 1, 1));
                ++idx_;
                continue;
            }

            ++idx_;
            auto hdr = parse_key_header(line.text, line.line_no, line.indent + 1);
            if (!hdr.has_value()) {
                std::string msg = "expected 'key: value' entry";
                if (!line.text.empty() && line.text.front() == '#') {
                    msg += " (hint: use '//' for comments, not '#')";
                }
                diags_.add_error("E102", std::move(msg),
                                 make_span(line.line_no, line.indent + 1,
                                           static_cast<uint32_t>(line.text.size())));
                continue;
            }

            DocNode val = parse_field_value(*hdr, expected_indent);
            insert_field(fields, DocField{std::move(hdr->key), hdr->key_span, std::move(val)});
        }

        if (has_parent && idx_ < lines_.size() && lines_[idx_].indent > parent_indent &&
            lines_[idx_].indent < expected_indent) {
            diags_.add_error("E102", "inconsistent indentation",
                             make_span(lines_[idx_].line_no, 1, lines_[idx_].indent + 1));
        }

        return obj_node;
    }

    DocNode parse_list_block(uint32_t list_indent) {
        DocNode list_node;
        if (idx_ < lines_.size()) {
            list_node.span = make_span(lines_[idx_].line_no, list_indent + 1, 1);
        }
        list_node.value = DocNode::Array{};
        auto& items = std::get<DocNode::Array>(list_node.value);

        while (idx_ < lines_.size() && lines_[idx_].indent == list_indent &&
               is_list_marker(lines_[idx_].text)) {
            const LogicalLine line = lines_[idx_++];
            const uint32_t dash_col = line.indent + 1;

            if (line.text.size() == 1) {
                // Bare '-' line: nested block below it.
                if (idx_ < lines_.size() && lines_[idx_].indent > list_indent) {
                    const uint32_t child_indent = lines_[idx_].indent;
                    if (is_list_marker(lines_[idx_].text)) {
                        items.push_back(parse_list_block(child_indent));
                    } else {
                        items.push_back(parse_object_block(child_indent, true, list_indent));
                    }
                } else {
                    DocNode null_node;
                    null_node.span = make_span(line.line_no, dash_col, 1);
                    items.push_back(std::move(null_node));
                }
                continue;
            }

            const Slice after_dash = trim_slice(std::string_view(line.text).substr(1), dash_col + 1);
            const uint32_t item_field_indent = after_dash.col - 1;

            if (find_key_colon(after_dash.text).has_value()) {
                // Object list item: '- id: hero_card' followed by sibling fields indented > list_indent.
                DocNode item_obj;
                item_obj.span = make_span(line.line_no, after_dash.col,
                                          static_cast<uint32_t>(after_dash.text.size()));
                item_obj.value = DocNode::Object{};
                auto& fields = std::get<DocNode::Object>(item_obj.value);

                auto first_hdr = parse_key_header(after_dash.text, line.line_no, after_dash.col);
                if (first_hdr.has_value()) {
                    DocNode first_val = parse_field_value(*first_hdr, item_field_indent);
                    insert_field(fields, DocField{std::move(first_hdr->key), first_hdr->key_span,
                                                  std::move(first_val)});
                }

                // Parse remaining sibling fields belonging to this list item object.
                if (idx_ < lines_.size() && lines_[idx_].indent > list_indent) {
                    const uint32_t cont_indent = lines_[idx_].indent;
                    if (cont_indent != item_field_indent) {
                        diags_.add_error("E102",
                                         "list item continuation fields must align with first field",
                                         make_span(lines_[idx_].line_no, 1, cont_indent + 1));
                    }
                    DocNode rest = parse_object_block(cont_indent, true, list_indent);
                    for (auto& f : std::get<DocNode::Object>(rest.value)) {
                        insert_field(fields, std::move(f));
                    }
                }
                items.push_back(std::move(item_obj));
            } else {
                items.push_back(parse_inline_value(after_dash.text, line.line_no, after_dash.col));
            }
        }

        return list_node;
    }

    std::string filename_;
    std::vector<LogicalLine> lines_;
    size_t idx_ = 0;
    Diagnostics diags_;
};

} // namespace

Result<DocNode> parse_string(std::string_view source, std::string_view filename) {
    Parser parser(source, std::string(filename));
    return parser.parse();
}

Result<DocNode> parse_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        return Result<DocNode>::err("E100", "failed to open file '" + path.string() + "'",
                                    SourceSpan{path.string(), 0, 0, 0});
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    if (file.bad()) {
        return Result<DocNode>::err("E100", "failed to read file '" + path.string() + "'",
                                    SourceSpan{path.string(), 0, 0, 0});
    }
    // File handle closes immediately here (non-locking snapshot contract).
    file.close();
    return parse_string(ss.str(), path.string());
}

} // namespace codlustrator::toon
