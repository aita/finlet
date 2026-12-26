#include "json.hpp"

#include <charconv>
#include <cmath>
#include <system_error>
#include <utility>

namespace finlet {

namespace {

class JsonReader {
public:
    JsonReader(std::string_view text, std::string &error, int deepest) : text_(text), error_(error), deepest_(deepest) {}

    bool read(Json &out) {
        if (!value(out, 0)) return false;
        space();
        return at_ == text_.size() || fail("text after the end");
    }

private:
    bool fail(std::string_view what) {
        std::size_t line = 1;
        for (std::size_t i = 0; i < at_ && i < text_.size(); ++i) line += text_[i] == '\n';
        if (error_.empty()) error_ = "line " + std::to_string(line) + ": " + std::string(what);
        return false;
    }
    void space() {
        while (at_ < text_.size() && std::string_view(" \t\r\n").find(text_[at_]) != std::string_view::npos) ++at_;
    }
    bool eat(char c) {
        space();
        if (at_ >= text_.size() || text_[at_] != c) return false;
        ++at_;
        return true;
    }
    bool word(std::string_view w) {
        if (text_.substr(at_, w.size()) != w) return false;
        at_ += w.size();
        return true;
    }
    bool value(Json &out, int depth) {
        if (depth > deepest_) return fail("nested too deeply");
        space();
        if (at_ >= text_.size()) return fail("a value is missing");
        char c = text_[at_];
        if (c == '{' || c == '[') {
            const char end = c == '{' ? '}' : ']';
            out.kind = c == '{' ? Json::Kind::object : Json::Kind::array;
            ++at_;
            if (eat(end)) return true;
            do {
                if (end == '}') {
                    space();
                    std::string key;
                    if (!string(key)) return false;
                    if (!eat(':')) return fail("':' expected");
                    out.keys.push_back(std::move(key));
                }
                if (!value(out.items.emplace_back(), depth + 1)) return false;
            } while (eat(','));
            return eat(end) || fail(end == '}' ? "'}' expected" : "']' expected");
        }
        if (c == '"') {
            out.kind = Json::Kind::string;
            return string(out.string);
        }
        if (word("null")) return true;
        if (word("true") || word("false")) {
            out.kind = Json::Kind::boolean;
            out.number = c == 't' ? 1.0 : 0.0;
            return true;
        }
        out.kind = Json::Kind::number;
        const char *begin = text_.data() + at_, *end = text_.data() + text_.size();
        auto [stop, problem] = std::from_chars(begin, end, out.number);
        if (problem != std::errc{} || stop == begin || !std::isfinite(out.number)) return fail("a value expected");
        at_ += static_cast<std::size_t>(stop - begin);
        return true;
    }
    /* The four digits after a \u, and the second half of a pair; stops on the last digit. */
    bool unit(std::uint32_t &out) {
        const char *from = text_.data() + at_ + 1, *end = text_.data() + text_.size();
        if (end - from < 4) return false;
        auto [stop, problem] = std::from_chars(from, from + 4, out, 16);
        at_ += 4;
        return problem == std::errc{} && stop == from + 4;
    }
    bool code(std::string &out) {
        std::uint32_t c = 0, low = 0;
        if (!unit(c) || (c >= 0xDC00 && c < 0xE000)) return false;
        if (c >= 0xD800 && c < 0xDC00) {
            if (text_.substr(at_ + 1, 2) != "\\u") return false;
            at_ += 2;
            if (!unit(low) || low < 0xDC00 || low >= 0xE000) return false;
            c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
        }
        auto put = [&out](std::uint32_t byte) { out += static_cast<char>(byte); };
        if (c < 0x80) put(c);
        else if (c < 0x800) put(0xC0 | c >> 6), put(0x80 | (c & 63));
        else if (c < 0x10000) put(0xE0 | c >> 12), put(0x80 | (c >> 6 & 63)), put(0x80 | (c & 63));
        else put(0xF0 | c >> 18), put(0x80 | (c >> 12 & 63)), put(0x80 | (c >> 6 & 63)), put(0x80 | (c & 63));
        return true;
    }
    bool string(std::string &out) {
        if (at_ >= text_.size() || text_[at_] != '"') return fail("a string expected");
        for (++at_; at_ < text_.size(); ++at_) {
            char c = text_[at_];
            if (c == '"') {
                ++at_;
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) return fail("a line break in a string");
            if (c == '\\') {
                if (++at_ >= text_.size()) break;
                switch (text_[at_]) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case '"': case '\\': case '/': c = text_[at_]; break;
                case 'u':
                    if (!code(out)) return fail("a \\u without its four digits, or half a character");
                    continue;
                default: return fail("an unknown escape");
                }
            }
            out += c;
        }
        return fail("a string without its end");
    }

    std::string_view text_;
    std::string &error_;
    std::size_t at_ = 0;
    int deepest_;
};

void write_text(std::string &out, std::string_view s) {
    out += '"';
    for (char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                out += "\\u00";
                out += "0123456789abcdef"[c >> 4];
                out += "0123456789abcdef"[c & 15];
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

void write_number(std::string &out, double v) {
    char text[64];
    char *end = std::to_chars(text, text + sizeof text, v, std::chars_format::general, 7).ptr;
    std::from_chars(text, end, v);    // (as it is with 7 digits)
    if (v == 0.0) v = 0.0;            // (no "-0")
    if (v == std::trunc(v) && std::fabs(v) < 1.0e17) end = std::to_chars(text, text + sizeof text, v + 0.0, std::chars_format::fixed, 0).ptr;
    out.append(text, end);
}

void write_value(std::string &out, const Json &v, int level) {
    const auto line = [&out](int n) { out += '\n', out.append(static_cast<std::size_t>(n) * 2, ' '); };
    switch (v.kind) {
    case Json::Kind::null: out += "null"; break;
    case Json::Kind::boolean: out += v.number != 0.0 ? "true" : "false"; break;
    case Json::Kind::number: write_number(out, v.number); break;
    case Json::Kind::string: write_text(out, v.string); break;
    case Json::Kind::array:
    case Json::Kind::object: {
        const bool object = v.kind == Json::Kind::object;
        out += object ? '{' : '[';
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            if (i > 0) out += ',';
            line(level + 1);
            if (object) write_text(out, v.keys[i]), out += ": ";
            write_value(out, v.items[i], level + 1);
        }
        if (!v.items.empty()) line(level);
        out += object ? '}' : ']';
    }
    }
}

}  // namespace

void Json::put(std::string_view key, Json value) {
    kind = Kind::object;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key) {
            items[i] = std::move(value);
            return;
        }
    keys.emplace_back(key);
    items.push_back(std::move(value));
}
void Json::remove(std::string_view key) {
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key) {
            keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(i));
            items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
}

bool read_json(std::string_view text, Json &out, std::string &error, int depth) {
    return JsonReader(text, error, depth).read(out);
}
std::string write_json(const Json &value) {
    std::string out;
    write_value(out, value, 0);
    return out;
}

}  // namespace finlet
