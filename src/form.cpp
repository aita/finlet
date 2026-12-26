#include "finlet/form.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>

#include "finlet/choices.hpp"
#include "finlet/fields.hpp"
#include "finlet/lists.hpp"
#include "finlet/panes.hpp"
#include "finlet/rich.hpp"
#include "json.hpp"

namespace finlet {

namespace {

struct Kind {
    std::string name;
    Widget &(*make)(Ui &);
};
template <class W>
Kind kind_of() {
    return {W::type, [](Ui &ui) -> Widget & { return make<W>(ui); }};
}
Vector<Kind> &kinds() {
    static Vector<Kind> all{
        kind_of<Widget>(), kind_of<Panel>(), kind_of<Root>(), kind_of<Center>(), kind_of<Spacer>(), kind_of<Flex>(),
        kind_of<HBox>(), kind_of<VBox>(), kind_of<Grid>(), kind_of<Scroll>(), kind_of<Label>(), kind_of<Bullet>(),
        kind_of<RichText>(), kind_of<Button>(), kind_of<Link>(), kind_of<Selectable>(), kind_of<ArrowButton>(), kind_of<PictureButton>(),
        kind_of<Checkbox>(), kind_of<Toggle>(), kind_of<RadioButton>(), kind_of<Slider>(), kind_of<RangeSlider>(),
        kind_of<ProgressBar>(), kind_of<Spinner>(), kind_of<Separator>(), kind_of<Picture>(),
        kind_of<TextInput>(), kind_of<NumberField>(), kind_of<SpinBox>(), kind_of<DragNumber>(), kind_of<AngleField>(),
        kind_of<VectorField>(), kind_of<Dropdown>(), kind_of<MenuButton>(), kind_of<MenuBar>(),
        kind_of<ComboBox>(), kind_of<Split>(), kind_of<TabPage>(), kind_of<Tabs>(), kind_of<Collapsing>(),
        kind_of<InnerWindow>(), kind_of<ZoomView>(), kind_of<ListView>(), kind_of<TreeView>()};
    return all;
}
const Kind *find_kind(std::string_view name) noexcept {
    for (const Kind &k : kinds())
        if (k.name == name) return &k;
    return nullptr;
}

constexpr const char *align_names[] = {"stretch", "start", "center", "end"};
constexpr const char *self_names[] = {"auto", "stretch", "start", "center", "end"};
constexpr const char *justify_names[] = {"start", "center", "end", "space_between", "space_around", "space_evenly"};
constexpr const char *direction_names[] = {"row", "column"};
constexpr const char *cursor_names[] = {"arrow", "text", "pointer", "crosshair", "move", "not_allowed", "wait", "progress",
                                        "resize_ew", "resize_ns", "resize_nwse", "resize_nesw", "hidden"};
static_assert(std::size(cursor_names) == static_cast<std::size_t>(Cursor::hidden) + 1);
struct NamedAnchor {
    const char *name;
    Anchor at;
};
constexpr NamedAnchor anchors[] = {
    {"full", {0.0f, 0.0f, 1.0f, 1.0f}}, {"center", {0.5f, 0.5f, 0.5f, 0.5f}}, {"top_left", {0.0f, 0.0f, 0.0f, 0.0f}},
    {"top", {0.5f, 0.0f, 0.5f, 0.0f}}, {"top_right", {1.0f, 0.0f, 1.0f, 0.0f}}, {"left", {0.0f, 0.5f, 0.0f, 0.5f}},
    {"right", {1.0f, 0.5f, 1.0f, 0.5f}}, {"bottom_left", {0.0f, 1.0f, 0.0f, 1.0f}}, {"bottom", {0.5f, 1.0f, 0.5f, 1.0f}},
    {"bottom_right", {1.0f, 1.0f, 1.0f, 1.0f}}, {"top_wide", {0.0f, 0.0f, 1.0f, 0.0f}},
    {"bottom_wide", {0.0f, 1.0f, 1.0f, 1.0f}}, {"left_tall", {0.0f, 0.0f, 0.0f, 1.0f}},
    {"right_tall", {1.0f, 0.0f, 1.0f, 1.0f}}};

std::string color_text(Color color) {
    const auto c = as<basic::Color>(color);
    std::string out = "#";
    for (std::uint8_t v : {c.r, c.g, c.b, c.a}) {
        out += "0123456789abcdef"[v >> 4];
        out += "0123456789abcdef"[v & 15];
    }
    return out;
}
std::optional<Color> color_from(std::string_view s) noexcept {
    if ((s.size() != 7 && s.size() != 9) || s[0] != '#') return std::nullopt;
    std::uint32_t v = 0;
    auto [stop, problem] = std::from_chars(s.data() + 1, s.data() + s.size(), v, 16);
    if (problem != std::errc{} || stop != s.data() + s.size()) return std::nullopt;
    return color_hex(s.size() == 7 ? v << 8 | 0xFF : v);
}
Json sides_json(Edges e) {
    const float v[] = {static_cast<float>(e.left), static_cast<float>(e.top), static_cast<float>(e.right), static_cast<float>(e.bottom)};
    if (v[0] == v[1] && v[1] == v[2] && v[2] == v[3]) return Json::of(static_cast<double>(v[0]));
    Json out = Json::of(Json::Kind::array);
    for (float x : v) out.items.push_back(Json::of(static_cast<double>(x)));
    return out;
}

bool read_file(const std::string &path, Vector<std::uint8_t> &out) {
    std::ifstream f(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamoff size = f.tellg();
    if (size < 0) return false;
    out.resize(static_cast<std::size_t>(size));
    f.seekg(0);
    return out.empty() || f.read(reinterpret_cast<char *>(out.data()), size).good();
}

}  // namespace

void register_widget(std::string_view kind, Widget &(*make)(Ui &)) {
    for (Kind &k : kinds())
        if (k.name == kind) {
            k.make = make;
            return;
        }
    kinds().push_back({std::string(kind), make});
}

/* What one load or one save has in common. */
struct Fields::Work {
    explicit Work(Ui &u) : ui(u) {}
    Ui &ui;
    Form form;
    const FormOptions *options = nullptr;
    bool embed = false;
    std::optional<std::string_view> only;             // the one field that is wanted
    Vector<ControlId> made;                           // to destroy when it goes wrong
    std::map<std::string, ImageRef, std::less<>> images;    // by way, smoothness and ID or URI
    std::map<std::string, Json, std::less<>> plain;   // each kind's fields, as in a new widget

    ImageRef picture(Fields &f, std::string_view way, const std::string &text, bool smooth);
};

// ---- Form ----

Widget *Form::find(std::string_view name) const noexcept {
    for (const auto &[n, id] : names_)
        if (n == name) return Widget::of(ui_->tree().get(id));
    return nullptr;
}
RadioGroupRef Form::group(std::string_view name) const noexcept {
    for (const auto &[n, g] : groups_)
        if (n == name) return g;
    return nullptr;
}

// ---- Fields ----

bool Fields::failed() const noexcept { return !work_.form.error.empty(); }
void Fields::fail(std::string_view name, std::string_view what) {
    if (!failed()) work_.form.error = path_ + "." + std::string(name) + ": " + std::string(what);
}
bool Fields::single() const noexcept { return work_.only.has_value(); }
bool Fields::skips(std::string_view name) const noexcept { return work_.only && *work_.only != name; }
bool Fields::has(std::string_view name) const noexcept { return reading_ && data_.get(name); }

const Json *Fields::read(std::string_view name, int kind, std::string_view what) {
    if (std::find(known_.begin(), known_.end(), name) == known_.end()) known_.emplace_back(name);
    const Json *v = data_.get(name);
    if (!v) return nullptr;
    if (kind >= 0 && v->kind != static_cast<Json::Kind>(kind)) {
        fail(name, what);
        return nullptr;
    }
    return v;
}
void Fields::finish() {
    for (const std::string &key : data_.keys)
        if (std::find(known_.begin(), known_.end(), key) == known_.end()) fail(key, "there is no such field here");
}

constexpr int is_flag = static_cast<int>(Json::Kind::boolean), is_number = static_cast<int>(Json::Kind::number),
              is_text = static_cast<int>(Json::Kind::string), is_list = static_cast<int>(Json::Kind::array),
              is_object = static_cast<int>(Json::Kind::object);

void Fields::number(std::string_view name, double &v) {
    if (skips(name)) return;
    if (!reading_) return data_.put(name, Json::of(v));
    if (const Json *j = read(name, is_number, "a number is wanted")) v = j->number;
}
void Fields::number(std::string_view name, float &v) {
    double d = static_cast<double>(v);
    number(name, d);
    if (has(name)) v = static_cast<float>(d);
}
void Fields::whole(std::string_view name, int &v) {
    double d = v;
    number(name, d);
    if (d != std::trunc(d) || std::fabs(d) > 2.0e9) return fail(name, "a whole number is wanted");
    v = static_cast<int>(d);
}
void Fields::flag(std::string_view name, bool &v) {
    if (skips(name)) return;
    if (!reading_) return data_.put(name, Json::of(v));
    if (const Json *j = read(name, is_flag, "true or false is wanted")) v = j->number != 0.0;
}
void Fields::text(std::string_view name, std::string &v) {
    if (skips(name)) return;
    if (!reading_) return data_.put(name, Json::of(std::string_view(v)));
    if (const Json *j = read(name, is_text, "a text is wanted")) v = j->string;
}
void Fields::color(std::string_view name, Color &v) {
    if (skips(name)) return;
    if (!reading_) return data_.put(name, Json::of(std::string_view(color_text(v))));
    const Json *j = read(name, is_text, "a text is wanted");
    if (!j) return;
    if (const std::optional<Color> c = color_from(j->string)) v = *c;
    else fail(name, "a colour is wanted, as \"#rrggbb\" or \"#rrggbbaa\"");
}
void Fields::numbers(std::string_view name, Vector<double> &v) {
    if (skips(name)) return;
    if (!reading_) {
        Json list = Json::of(Json::Kind::array);
        for (double d : v) list.items.push_back(Json::of(d));
        return data_.put(name, std::move(list));
    }
    const Json *j = read(name, is_list, "a list is wanted");
    if (!j) return;
    v.clear();
    for (const Json &i : j->items) {
        if (i.kind != Json::Kind::number) return fail(name, "a number is wanted");
        v.push_back(i.number);
    }
}
void Fields::texts(std::string_view name, Vector<std::string> &v) {
    if (skips(name)) return;
    if (!reading_) {
        Json list = Json::of(Json::Kind::array);
        for (const std::string &s : v) list.items.push_back(Json::of(std::string_view(s)));
        return data_.put(name, std::move(list));
    }
    const Json *j = read(name, is_list, "a list is wanted");
    if (!j) return;
    v.clear();
    for (const Json &i : j->items) {
        if (i.kind != Json::Kind::string) return fail(name, "texts are wanted");
        v.push_back(i.string);
    }
}
void Fields::sides(std::string_view name, Edges &v) {
    if (skips(name)) return;
    if (!reading_) return data_.put(name, sides_json(v));
    const Json *j = read(name, -1, {});
    if (!j) return;
    if (j->kind == Json::Kind::number) {
        const auto x = static_cast<float>(j->number);
        v = edges(x, x, x, x);
        return;
    }
    Vector<double> n;
    numbers(name, n);
    if (n.size() != 4) return fail(name, "four numbers are wanted, or one");
    v = edges(static_cast<float>(n[0]), static_cast<float>(n[1]), static_cast<float>(n[2]), static_cast<float>(n[3]));
}
void Fields::index(std::string_view name, std::size_t &i, const char *const *names, std::size_t count) {
    if (skips(name)) return;
    if (!reading_) return data_.put(name, Json::of(names[std::min(i, count - 1)]));
    const Json *j = read(name, is_text, "a text is wanted");
    if (!j) return;
    std::string all;
    for (std::size_t k = 0; k < count; ++k) {
        if (j->string == names[k]) {
            i = k;
            return;
        }
        all += (k ? ", " : "") + std::string(names[k]);
    }
    fail(name, "'" + j->string + "' is none of " + all);
}

ImageRef Fields::Work::picture(Fields &f, std::string_view way, const std::string &text, bool smooth) {
    const std::string key = way == "base64" ? std::string() : std::string(way) + (smooth ? " s " : " - ") + text;
    if (auto known = images.find(key); !key.empty() && known != images.end()) return known->second;
    const auto keep = [&](ImageRef i) {
        if (!key.empty()) images[key] = i;
        return i;
    };
    if (way == "id") {
        ImageRef i;
        if (options->find_image) {
            i = options->find_image(text);
            if (!i) {
                f.fail(way, "the program has no picture '" + text + "'");
                return nullptr;
            }
        } else {
            i = std::make_shared<Image>();
        }
        i->resource = text;
        return keep(std::move(i));
    }
    Vector<std::uint8_t> file;
    if (way == "base64") {
        if (!from_base64(text, file)) {
            f.fail(way, "this is no base64");
            return nullptr;
        }
    } else if (options->read_uri) {
        if (!options->read_uri(text, file)) {
            f.fail(way, "'" + text + "' cannot be read");
            return nullptr;
        }
    } else if (text.find("://") != std::string::npos || text.starts_with("data:")) {
        f.fail(way, "only a file's path is read without `read_uri`");
        return nullptr;
    } else {
        const bool rooted = text.starts_with('/') || (text.size() > 1 && text[1] == ':');
        if (!read_file(rooted || options->folder.empty() ? text : options->folder + "/" + text, file)) {
            f.fail(way, "'" + text + "' cannot be read");
            return nullptr;
        }
    }
    ImageRef i = decode_image(ui, file, smooth);
    if (!i) {
        f.fail(way, "no picture that Finlet can read (PNG, JPEG, BMP, GIF)");
        return nullptr;
    }
    if (way == "uri") i->uri = text;
    return keep(std::move(i));
}
void Fields::image(std::string_view name, ImageRef &v) {
    if (skips(name)) return;
    if (!reading_) {
        if (!v) return;
        Json out = Json::of(Json::Kind::object);
        if (!v->resource.empty() && !work_.embed) {
            out.put("id", Json::of(std::string_view(v->resource)));
        } else if (!v->uri.empty() && !work_.embed) {
            out.put("uri", Json::of(std::string_view(v->uri)));
        } else if (const Vector<std::uint8_t> png = v->bitmap() ? v->bitmap()->encode_png() : Vector<std::uint8_t>(); !png.empty()) {
            out.put("base64", Json::of(std::string_view(to_base64(png))));
        } else if (!v->resource.empty()) {    // (one that the program has not given yet)
            out.put("id", Json::of(std::string_view(v->resource)));
        } else {
            return;
        }
        if (!v->smooth()) out.put("smooth", Json::of(false));
        return data_.put(name, std::move(out));
    }
    const Json *j = read(name, is_object, "an object is wanted, with \"id\", \"uri\" or \"base64\"");
    if (!j) return;
    Json inside = *j;
    Fields f(work_, inside, path_ + "." + std::string(name), true);
    bool smooth = true;
    f.flag("smooth", smooth);
    std::string_view way;
    std::string text;
    int ways = 0;
    for (std::string_view one : {"id", "uri", "base64"}) {
        if (!f.has(one)) continue;
        ++ways;
        way = one;
        f.text(one, text);
    }
    f.finish();
    if (failed()) return;
    if (ways != 1) return fail(name, "one of \"id\", \"uri\" and \"base64\" is wanted");
    if (text.empty()) return f.fail(way, "it is empty");
    if (ImageRef made = work_.picture(f, way, text, smooth)) v = std::move(made);
}

void Fields::group(std::string_view name, RadioGroupRef &v) {
    if (skips(name)) return;
    auto &all = work_.form.groups_;
    if (!reading_) {
        std::size_t at = 0;
        while (at < all.size() && all[at].second != v) ++at;
        if (at == all.size()) all.push_back({"group " + std::to_string(at + 1), v});
        return data_.put(name, Json::of(std::string_view(all[at].first)));
    }
    std::string which;    // (the buttons that name none are in one group)
    text(name, which);
    v = work_.form.group(which);
    if (v) return;
    v = std::make_shared<RadioGroup>();
    all.push_back({which, v});
}

void Fields::objects(std::string_view name, std::size_t count, const std::function<void(std::size_t, Fields &)> &each) {
    if (skips(name)) return;
    if (!reading_) {
        Json list = Json::of(Json::Kind::array);
        for (std::size_t i = 0; i < count; ++i) {
            Json one = Json::of(Json::Kind::object);
            Fields f(work_, one, path_ + "." + std::string(name) + "[" + std::to_string(i) + "]", false);
            each(i, f);
            list.items.push_back(std::move(one));
        }
        return data_.put(name, std::move(list));
    }
    const Json *j = read(name, is_list, "a list is wanted");
    if (!j) return;
    for (std::size_t i = 0; i < j->items.size() && !failed(); ++i) {
        if (j->items[i].kind != Json::Kind::object) return fail(name, "a list of objects is wanted");
        Json one = j->items[i];
        Fields f(work_, one, path_ + "." + std::string(name) + "[" + std::to_string(i) + "]", true);
        each(i, f);
        f.finish();
    }
}
void Fields::widgets(std::string_view name, Vector<Widget *> &list) {
    if (skips(name)) return;
    if (!reading_) {
        Json out = Json::of(Json::Kind::array);
        for (Widget *w : list) out.items.push_back(save(work_, *w, path_ + "." + std::string(name) + "[" + std::to_string(out.items.size()) + "]"));
        if (!out.items.empty()) data_.put(name, std::move(out));
        return;
    }
    const Json *j = read(name, is_list, "a list is wanted");
    if (!j) return;
    for (std::size_t i = 0; i < j->items.size() && !failed(); ++i) {
        if (j->items[i].kind != Json::Kind::object) return fail(name, "a list of objects is wanted");
        Json one = j->items[i];
        if (Widget *w = load(work_, one, path_ + "." + std::string(name) + "[" + std::to_string(i) + "]")) list.push_back(w);
    }
}
void Fields::children(Widget &of, std::string_view name) {
    if (skips(name)) return;
    Vector<Widget *> list;
    if (!reading_) list = of.children();
    widgets(name, list);
    if (reading_)
        for (Widget *w : list) of.add_child(*w);
}

/* What every control has. */
void Fields::general(Widget &w) {
    Control &c = w.control();
    const auto refuse = [&](std::string_view name) { fail(name, "a control cannot have that"); };
    const auto omit = [&](std::string_view name) {
        // (Reading: when the widget took it itself. Another one is read as usual.)
        return std::find(left_out_.begin(), left_out_.end(), name) != left_out_.end() &&
               (!reading_ || std::find(known_.begin(), known_.end(), name) != known_.end());
    };
    const Styles &names = w.ui().styles();

    std::string classes;
    for (StyleName n : c.classes()) classes += (classes.empty() ? "" : " ") + std::string(names.text(n));
    if (!omit("classes")) text("classes", classes);
    if (has("classes") && !c.set_classes(classes)) fail("classes", "no classes: '" + classes + "'");
    text("tooltip", w.tooltip);

    const auto pair = [&](std::string_view x, std::string_view y, basic::Vec2 now, auto set) {
        if (omit(x)) return;
        number(x, now.x);
        number(y, now.y);
        if ((has(x) || has(y)) && !failed() && !set(now)) refuse(has(x) ? x : y);
    };
    const auto limit = [](float v) { return v == unlimited ? -1.0f : v; };
    const auto unlimit = [](float v) { return v < 0.0f ? unlimited : v; };
    pair("x", "y", as<basic::Vec2>(c.position()), [&](basic::Vec2 v) { return c.set_position(vec2(v.x, v.y)); });
    pair("width", "height", as<basic::Vec2>(c.size()), [&](basic::Vec2 v) { return c.set_size(vec2(v.x, v.y)); });
    pair("min_width", "min_height", as<basic::Vec2>(c.min_size_asked()), [&](basic::Vec2 v) { return c.set_min_size(vec2(v.x, v.y)); });
    const auto most = as<basic::Vec2>(c.max_size());
    pair("max_width", "max_height", {limit(most.x), limit(most.y)},
         [&](basic::Vec2 v) { return c.set_max_size(vec2(unlimit(v.x), unlimit(v.y))); });

    const auto one = [&](std::string_view name, float now, auto set) {
        if (omit(name)) return;
        number(name, now);
        if (has(name) && !failed() && !set(now)) refuse(name);
    };
    one("grow", c.grow(), [&](float v) { return c.set_grow(v); });
    one("shrink", c.shrink(), [&](float v) { return c.set_shrink(v); });
    one("basis", c.basis().value_or(-1.0f), [&](float v) { return c.set_basis(v < 0.0f ? std::nullopt : std::optional(v)); });
    one("opacity", c.opacity(), [&](float v) { return c.set_opacity(v); });
    one("scale", c.scale(), [&](float v) { return c.set_scale(v); });
    int z = c.z();
    if (!omit("z_index")) whole("z_index", z);
    if (has("z_index")) c.set_z(z);

    const auto onoff = [&](std::string_view name, bool now, auto set) {
        if (omit(name)) return;
        flag(name, now);
        if (has(name)) set(now);
    };
    onoff("visible", c.visible(), [&](bool v) { c.set_visible(v); });
    onoff("disabled", c.disabled(), [&](bool v) { c.set_disabled(v); });
    onoff("focusable", c.focusable(), [&](bool v) { c.set_focusable(v); });
    onoff("modal", c.modal(), [&](bool v) { c.set_modal(v); });
    onoff("takes_mouse", c.takes_pointer(), [&](bool v) { c.set_takes_pointer(v); });
    onoff("clips", c.clips(), [&](bool v) { c.set_clips(v); });
    AlignSelf self = c.align_self();
    choice("align_self", self, self_names);
    if (has("align_self")) c.set_align_self(self);
    self = c.justify_self();
    choice("justify_self", self, self_names);
    if (has("justify_self")) c.set_justify_self(self);

    if (reading_) {
        if (const Json *j = read("anchor", -1, {}); j && j->kind == Json::Kind::string) {
            const auto *named = std::find_if(std::begin(anchors), std::end(anchors), [&](const NamedAnchor &a) { return j->string == a.name; });
            if (named != std::end(anchors)) c.set_anchor(named->at);
            else if (j->string.empty()) c.set_anchor(std::nullopt);
            else fail("anchor", "no anchor is named '" + j->string + "'");
        } else if (j) {
            Edges e = edges(0.0f, 0.0f, 0.0f, 0.0f);
            sides("anchor", e);
            const Anchor a{static_cast<float>(e.left), static_cast<float>(e.top), static_cast<float>(e.right), static_cast<float>(e.bottom)};
            if (!failed() && !c.set_anchor(a)) refuse("anchor");
        }
    } else {
        std::string name;
        for (const NamedAnchor &a : anchors)
            if (c.anchor() && a.at == *c.anchor()) name = a.name;
        if (name.empty() && c.anchor()) data_.put("anchor", sides_json(edges(c.anchor()->left, c.anchor()->top, c.anchor()->right, c.anchor()->bottom)));
        else text("anchor", name);
    }
    Edges e = c.offset();
    sides("offset", e);
    if (has("offset") && !failed() && !c.set_offset(e)) refuse("offset");
    std::string cursor = c.cursor() ? cursor_names[static_cast<std::size_t>(*c.cursor())] : "";
    text("cursor", cursor);
    if (has("cursor")) {
        const auto *named = std::find(std::begin(cursor_names), std::end(cursor_names), std::string_view(cursor));
        if (named != std::end(cursor_names)) c.set_cursor(static_cast<Cursor>(named - std::begin(cursor_names)));
        else if (cursor.empty()) c.set_cursor(std::nullopt);
        else fail("cursor", "no cursor is named '" + cursor + "'");
    }

    if (reading_) {
        for (auto [name, value] : {std::pair{"padding", style::padding}, std::pair{"margin", style::margin}}) {
            Edges s = edges(0.0f, 0.0f, 0.0f, 0.0f);
            sides(name, s);
            if (has(name) && !failed() && !c.set_style(value, s)) refuse(name);
        }
        float gap = 0.0f;
        number("gap", gap);
        if (has("gap") && !failed() && !c.set_gap(gap)) refuse("gap");
        const Json *own = read("style", is_object, "an object is wanted");
        if (!own) return;
        Json inside = *own;
        Fields f(work_, inside, path_ + ".style", true);
        for (std::size_t i = 0; i < inside.keys.size() && !failed(); ++i) {
            const std::string &name = inside.keys[i];
            StyleValue v;
            if (inside.items[i].kind == Json::Kind::string) {
                Color color = rgba8(0, 0, 0);
                f.color(name, color);
                v = color;
            } else {
                float number = 0.0f;
                f.number(name, number);
                v = number;
            }
            if (!failed() && !c.set_style(names.find(name), v)) f.fail(name, "no style has that");
        }
        return;
    }
    Json own = Json::of(Json::Kind::object);
    for (const auto &[name, value] : c.own_styles()) {
        const std::string_view key = names.text(name);
        if (const auto *sides = std::get_if<Edges>(&value)) {
            if (!omit(key)) data_.put(key, sides_json(*sides));
        } else if (const auto *n = std::get_if<float>(&value)) {
            if (name == style::gap) data_.put(key, Json::of(static_cast<double>(*n)));
            else own.put(key, Json::of(static_cast<double>(*n)));
        }
    }
    for (const auto &[name, value] : c.own_styles())
        if (const auto *color = std::get_if<Color>(&value)) own.put(names.text(name), Json::of(std::string_view(color_text(*color))));
    if (!own.items.empty()) data_.put("style", std::move(own));
}

Widget *Fields::load(Work &work, Json &data, const std::string &path) {
    Fields f(work, data, path, true);
    std::string kind;
    f.text("type", kind);
    if (f.failed()) return nullptr;
    const Kind *k = find_kind(kind);
    if (!k) {
        f.fail("type", "'" + kind + "' is no widget that is known here (see `register_widget`)");
        return nullptr;
    }
    Widget &w = k->make(work.ui);
    work.made.push_back(w.id());
    f.text("name", w.name);
    if (!w.name.empty()) {
        for (const auto &[name, id] : work.form.names_)
            if (name == w.name) f.fail("name", "another control is named '" + name + "'");
        work.form.names_.push_back({w.name, w.id()});
    }
    if (!f.failed()) w.describe(f);
    if (!f.failed()) f.general(w);
    if (!f.failed()) f.finish();
    return f.failed() ? nullptr : &w;
}

Json Fields::save(Work &work, Widget &w, const std::string &path) {
    Json data = Json::of(Json::Kind::object);
    const std::string kind = w.kind();
    data.put("type", Json::of(std::string_view(kind)));
    Fields f(work, data, path, false);
    if (!w.name.empty()) {
        for (const auto &[name, id] : work.form.names_)
            if (name == w.name) f.fail("name", "another control is named '" + name + "'");
        work.form.names_.push_back({w.name, w.id()});
        data.put("name", Json::of(std::string_view(w.name)));
    }
    auto known = work.plain.find(kind);
    if (known == work.plain.end()) {
        Json plain = Json::of(Json::Kind::object);
        if (const Kind *k = find_kind(kind)) {
            Work other(work.ui);
            Widget &made = k->make(work.ui);
            Fields p(other, plain, kind, false);
            made.describe(p);
            p.general(made);
            made.destroy();
        }
        known = work.plain.emplace(kind, std::move(plain)).first;
    }
    w.describe(f);
    f.general(w);
    for (std::size_t i = 0; i < known->second.keys.size(); ++i) {
        const std::string &key = known->second.keys[i];
        const Json *v = data.get(key);
        if (v && key != "children" && v->same(known->second.items[i])) data.remove(key);
    }
    if (const Json *inside = data.get("children")) {    // last, as it is long
        Json last = *inside;
        data.remove("children");
        data.put("children", std::move(last));
    }
    return data;
}

Form load_form(Ui &ui, std::string_view text, const FormOptions &options) {
    Fields::Work work(ui);
    work.options = &options;
    Form &form = work.form;
    form.ui_ = &ui;
    Json file;
    if (!read_json(text, file, form.error, 256)) return std::move(form);
    if (file.kind != Json::Kind::object) {
        form.error = "\"format\": \"finlet.ui\" is wanted";
        return std::move(form);
    }
    Fields top(work, file, "file", true);
    top.known_.clear();
    std::string format;
    int version = 0;
    top.text("format", format);
    if (format != "finlet.ui") top.fail("format", "\"finlet.ui\" is wanted");
    top.whole("version", version);
    if (version != 1) top.fail("version", "this Finlet reads version 1");
    const Json *root = top.read("root", is_object, "a control is wanted");
    if (!root) top.fail("root", "a control is wanted");
    top.finish();
    if (form.error.empty()) {
        Json data = *root;
        form.root = Fields::load(work, data, "root");
    }
    if (!form.error.empty()) {
        form.root = nullptr;
        for (ControlId id : work.made)
            if (Widget *w = Widget::of(ui.tree().get(id))) w->destroy();
        form.names_.clear();
        form.groups_.clear();
    }
    return std::move(form);
}

std::string save_form(Widget &root, bool embed, std::string *error) {
    Fields::Work work(root.ui());
    work.embed = embed;
    Json file = Json::of(Json::Kind::object);
    file.put("format", Json::of("finlet.ui"));
    file.put("version", Json::of(1.0));
    file.put("root", Fields::save(work, root, "root"));
    if (error) *error = work.form.error;
    if (!work.form.error.empty()) return {};
    return write_json(file) + "\n";
}

FieldValue field(Widget &widget, std::string_view name) {
    Fields::Work work(widget.ui());
    work.only = name;
    Json data = Json::of(Json::Kind::object);
    Fields f(work, data, widget.kind(), false);
    widget.describe(f);
    const Json *v = data.get(name);
    if (v && v->kind == Json::Kind::boolean) return v->number != 0.0;
    if (v && v->kind == Json::Kind::number) return v->number;
    if (v && v->kind == Json::Kind::string) return v->string;
    return {};
}
bool set_field(Widget &widget, std::string_view name, const FieldValue &value, std::string *error) {
    Fields::Work work(widget.ui());
    work.only = name;
    Json data = Json::of(Json::Kind::object);
    if (const bool *on = std::get_if<bool>(&value)) data.put(name, Json::of(*on));
    else if (const double *n = std::get_if<double>(&value)) data.put(name, Json::of(*n));
    else if (const std::string *s = std::get_if<std::string>(&value)) data.put(name, Json::of(std::string_view(*s)));
    Fields f(work, data, widget.kind(), true);
    widget.describe(f);
    f.finish();
    if (error) *error = work.form.error;
    return work.form.error.empty();
}

// ---- the boxes of widget.hpp ----

void Flex::describe(Fields &f) {
    Control &c = control();
    Direction direction = c.direction();
    Align align = c.align();
    Justify justify = c.justify();
    bool wrap = c.wrap();
    if (std::string_view(kind()) == type) f.choice("direction", direction, direction_names);
    f.choice("align", align, align_names);
    f.choice("justify", justify, justify_names);
    f.flag("wrap", wrap);
    if (f.reading()) {
        c.set_direction(direction);
        c.set_align(align);
        c.set_justify(justify);
        c.set_wrap(wrap);
    }
    f.children(*this);
}
void Grid::describe(Fields &f) {
    int columns = static_cast<int>(control().columns());
    f.whole("columns", columns);
    if (f.reading()) control().set_columns(static_cast<std::uint32_t>(std::max(columns, 1)));
    f.children(*this);
}
void Scroll::describe(Fields &f) {
    bool x = control().scrolls_x(), y = control().scrolls_y();
    f.flag("horizontal", x);
    f.flag("vertical", y);
    if (!f.reading()) return f.children(*this);
    control().set_scroll_axes(x, y);
    if (f.single()) return;
    Vector<Widget *> inside;
    f.widgets("children", inside);
    // One thing scrolls: more of them are in a column.
    Widget &content = inside.size() == 1 ? *inside[0] : make<VBox>(ui());
    if (inside.size() != 1)
        for (Widget *w : inside) content.add_child(*w);
    add_child(content);
}

}  // namespace finlet
