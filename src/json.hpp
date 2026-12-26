/* JSON, as much as Finlet's own files need: themes and forms. Not a part of the API. */
#ifndef FINLET_JSON_HPP
#define FINLET_JSON_HPP

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "finlet/memory.hpp"
#include "finlet/style.hpp"

namespace finlet {

struct Json {
    enum class Kind : std::uint8_t { null, boolean, number, string, array, object };
    Kind kind = Kind::null;
    double number = 0.0;         // of a boolean: 0 or 1
    std::string string;
    Vector<Json> items;
    Vector<std::string> keys;    // of an object, one for each item

    static Json of(Kind kind) {
        Json v;
        v.kind = kind;
        return v;
    }
    static Json of(double number) {
        Json v = of(Kind::number);
        v.number = number;
        return v;
    }
    static Json of(bool on) {
        Json v = of(Kind::boolean);
        v.number = on ? 1.0 : 0.0;
        return v;
    }
    static Json of(const char *text) { return of(std::string_view(text)); }    // (not as a bool)
    static Json of(std::string_view text) {
        Json v = of(Kind::string);
        v.string = text;
        return v;
    }

    const Json *get(std::string_view key) const noexcept {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == key) return &items[i];
        return nullptr;
    }
    /* Of an object: a new member, or a member's new value. */
    void put(std::string_view key, Json value);
    void remove(std::string_view key);
    bool same(const Json &o) const noexcept {
        if (kind != o.kind || number != o.number || string != o.string || keys != o.keys || items.size() != o.items.size()) return false;
        for (std::size_t i = 0; i < items.size(); ++i)
            if (!items[i].same(o.items[i])) return false;
        return true;
    }
};

/* False, with the line in `error`, for what is no JSON or is nested more than `depth` deep. */
bool read_json(std::string_view text, Json &out, std::string &error, int depth = 16);
/* With line breaks, two spaces a level. Numbers have 7 digits, as many as a float holds. */
std::string write_json(const Json &value);

/* "#rrggbb" or "#rrggbbaa". */
std::optional<Color> color_from(std::string_view text) noexcept;
std::string color_text(Color color);
/* A gradient or a shadow, as in finlet/theme.hpp; false, and why, for another object. */
bool read_style_object(const Json &j, StyleValue &out, std::string &error);
/* Kind::null for one that has none. */
Json style_json(const StyleValue &value);

}  // namespace finlet

#endif
