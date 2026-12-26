#include "finlet/fields.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>

#include "finlet/form.hpp"

namespace finlet {

namespace {

constexpr double blink = 0.53;
constexpr std::string_view dot = "\xE2\x80\xA2";
constexpr const char *input_kind_names[] = {"text", "multiline", "number", "email", "url", "password"};
constexpr const char *axes[] = {"X ", "Y ", "Z ", "W "};

bool continues(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }
std::size_t boundary(std::string_view s, std::size_t i) noexcept {
    i = std::min(i, s.size());
    while (i > 0 && i < s.size() && continues(s[i])) --i;
    return i;
}
std::size_t characters(std::string_view s) noexcept {
    std::size_t n = 0;
    for (std::size_t i = 0; i < s.size(); ++n) next_code_point(s, i);
    return n;
}
/* The offset after `n` characters. */
std::size_t after_characters(std::string_view s, std::size_t n) noexcept {
    std::size_t i = 0;
    while (n-- > 0 && i < s.size()) next_code_point(s, i);
    return i;
}

char32_t at(std::string_view s, std::size_t i) noexcept { return next_code_point(s, i); }
bool is_space(char32_t c) noexcept {
    return c == U' ' || (c >= 9 && c <= 13) || (c >= 28 && c <= 31) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
/* A letter, a digit or "_". Beyond ASCII: all but the usual blocks of punctuation and symbols. */
bool is_word(char32_t c) noexcept {
    if (c < 0x80) return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'_';
    if (c < 0xC0) return c == 0xAA || c == 0xB5 || c == 0xBA || c == 0xB2 || c == 0xB3 || c == 0xB9 || (c >= 0xBC && c <= 0xBE);
    const bool mark = c == 0xD7 || c == 0xF7 || (c >= 0x2000 && c <= 0x2BFF) || (c >= 0x3000 && c <= 0x3004) ||
                      (c >= 0x3008 && c <= 0x3020) || c == 0x30A0 || c == 0x30FB || (c >= 0xFE10 && c <= 0xFE6F) ||
                      (c >= 0xFF00 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20) || (c >= 0xFF3B && c <= 0xFF3E) ||
                      c == 0xFF40 || (c >= 0xFF5B && c <= 0xFF65) || (c >= 0x1F000 && c <= 0x1FAFF) || c == 0xFFFD;
    return !mark && !is_space(c);
}

/* Where Ctrl+Left goes from i: the start of the word before it. */
std::size_t word_left(std::string_view s, std::size_t i) noexcept {
    const auto before = [&] { return at(s, previous_offset(s, i)); };
    while (i > 0 && is_space(before())) i = previous_offset(s, i);
    if (i > 0 && !is_word(before())) {
        while (i > 0 && !is_word(before()) && !is_space(before())) i = previous_offset(s, i);
        return i;
    }
    while (i > 0 && is_word(before())) i = previous_offset(s, i);
    return i;
}
/* ... and Ctrl+Right: past the word and the spaces after it. */
std::size_t word_right(std::string_view s, std::size_t i) noexcept {
    const std::size_t n = s.size();
    if (i < n && is_word(at(s, i))) {
        while (i < n && is_word(at(s, i))) i = next_offset(s, i);
    } else {
        while (i < n && !is_word(at(s, i)) && !is_space(at(s, i))) i = next_offset(s, i);
    }
    while (i < n && is_space(at(s, i))) i = next_offset(s, i);
    return i;
}

/* A whole text as a number. */
bool parse(std::string_view s, double &v) noexcept {
    if (s.size() > 1 && s[0] == '+' && s[1] != '-') s.remove_prefix(1);
    const auto [stop, problem] = std::from_chars(s.data(), s.data() + s.size(), v);
    return problem == std::errc() && stop == s.data() + s.size();
}

double radians(double degrees) noexcept { return degrees * (std::numbers::pi / 180.0); }
double degrees(double radians) noexcept { return radians * (180.0 / std::numbers::pi); }

}  // namespace

std::string number_text(double value, int digits) {
    digits = std::clamp(digits, 0, 100);
    if (digits == 0) value = std::nearbyint(value) + 0.0;    // (no "-0")
    char text[512];    // (the longest double has 309 digits before its point)
    return {text, std::to_chars(text, text + sizeof text, value, std::chars_format::fixed, digits).ptr};
}

// ---- TextInput ----

TextInput::TextInput(Ui &ui, std::string_view text)
    : Is(ui, "TextInput"), text_(text), caret_(text.size()), mark_(text.size()) {
    control().set_cursor(Cursor::text);
    control().set_clips(true);
}

void TextInput::set_text(std::string_view text) {
    if (text == text_) return;
    text_ = text;
    caret_ = boundary(text_, caret_);
    mark_ = caret_;
    undo_.clear();
    redo_.clear();
    run_ = Run::none;
}

std::pair<std::size_t, std::size_t> TextInput::selection() const noexcept {
    return std::minmax(caret_, mark_);
}
std::string TextInput::selected_text() const {
    const auto [a, b] = selection();
    return text_.substr(a, b - a);
}
void TextInput::select(std::size_t begin, std::size_t end) {
    mark_ = boundary(text_, begin);
    move(boundary(text_, end), true);
}

std::string TextInput::allowed(std::string_view text) const {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        if (multiline) out += c == '\r' ? '\n' : c;
        else if (c == '\n') out += ' ';
        else if (static_cast<unsigned char>(c) >= ' ') out += c;
    }
    return out;
}

void TextInput::insert(std::string_view typed, Run run) {
    std::string in = allowed(typed);
    const auto [a, b] = selection();
    if (max_length > 0) {
        const std::size_t kept = characters(text_) - characters(std::string_view(text_).substr(a, b - a));
        const auto most = static_cast<std::size_t>(max_length);
        in.resize(after_characters(in, most > kept ? most - kept : 0));
    }
    if (in.empty() && a == b) return;
    change(text_.substr(0, a) + in + text_.substr(b), a + in.size(), run);
}

void TextInput::change(std::string text, std::size_t caret, Run run) {
    begin_edit();
    if (!alive()) return;
    if (run == Run::none || run != run_) {
        undo_.push_back({text_, caret_, mark_});
        if (undo_.size() > 200) undo_.erase(undo_.begin());
    }
    redo_.clear();
    run_ = run;
    show_text(std::move(text), caret, caret);
}

void TextInput::show_text(std::string text, std::size_t caret, std::size_t mark) {
    text_ = std::move(text);
    caret_ = caret;
    mark_ = mark;
    moved();
    changed();
}

void TextInput::changed() { call(on_change, std::string(text_)); }

bool TextInput::step(Vector<Snapshot> &back, Vector<Snapshot> &forth) {
    if (back.empty()) return false;
    Snapshot s = std::move(back.back());
    back.pop_back();
    forth.push_back({text_, caret_, mark_});
    run_ = Run::none;
    begin_edit();
    if (alive()) show_text(std::move(s.text), s.caret, s.mark);
    return true;
}

void TextInput::submit() {
    end_edit();
    if (alive()) call(on_submit, std::string(text_));
}

void TextInput::copy() {
    if (caret_ != mark_ && !password) ui().copy(selected_text());
}
void TextInput::cut() {
    if (caret_ == mark_ || password) return;
    ui().copy(selected_text());
    insert("");
}

// ---- where things are ----

std::string TextInput::plain() const {
    std::string out = text_;
    if (!composing_.empty()) out.insert(caret_, composing_);
    return out;
}
std::string TextInput::shown() const {
    std::string out = plain();
    if (!password) return out;
    std::string hidden;
    for (std::size_t n = characters(out); n > 0; --n) hidden += dot;
    return hidden;
}
std::size_t TextInput::to_shown(std::string_view of, std::size_t i) const {
    return password ? characters(of.substr(0, i)) * dot.size() : i;
}
std::size_t TextInput::from_shown(std::string_view of, std::size_t i) const {
    return password ? after_characters(of, i / dot.size()) : i;
}

const Vector<TextInput::Line> &TextInput::lines(const TextBox &look) {
    std::string text = shown();
    if (!multiline) {
        lines_.assign(1, {0, text.size()});
        lines_width_ = -1.0f;
        return lines_;
    }
    const float width = std::max(inner().w, 1.0f);
    if (width == lines_width_ && look.size == lines_size_ && look.font == lines_font_ && text == lines_of_) return lines_;
    TextLines laid;
    ui().fonts().lay_out(look.font, look.size, text, {width}, laid);
    lines_.clear();
    for (const TextLine &l : laid.lines) lines_.push_back({l.begin, l.end});
    if (lines_.empty()) lines_.push_back({});
    lines_of_ = std::move(text);
    lines_width_ = width;
    lines_size_ = look.size;
    lines_font_ = look.font;
    return lines_;
}
std::size_t TextInput::line_of(const Vector<Line> &lines, std::size_t i) noexcept {
    std::size_t found = 0;
    for (std::size_t k = 0; k < lines.size(); ++k)
        if (lines[k].begin <= i) found = k;
    return found;
}

std::size_t TextInput::index_at(Vec2 point) {
    const TextBox how = look();
    const basic::Rect in = inner();
    const auto p = finlet::as<basic::Vec2>(point);
    float x = p.x;
    const Vector<Line> &all = lines(how);
    std::size_t k = 0;
    if (multiline) {
        const float row = std::floor((p.y + scroll_ - in.y) / (how.size * leading));
        k = static_cast<std::size_t>(std::min(std::max(row, 0.0f), static_cast<float>(all.size() - 1)));
    } else {
        x += scroll_;
    }
    const std::string text = shown();
    const std::string_view line = std::string_view(text).substr(all[k].begin, all[k].end - all[k].begin);
    const std::size_t i = all[k].begin + ui().fonts().offset_at(how.font, how.size, line, std::max(x - in.x, 0.0f));
    return boundary(text_, from_shown(plain(), i));
}

Vec2 TextInput::measure(std::optional<float>) {
    const TextBox how = look();
    return vec2(how.size * columns, multiline ? how.size * leading * static_cast<float>(rows) : line_height(how));
}

// ---- moving ----

void TextInput::move(std::size_t to, bool keep) {
    caret_ = to;
    if (!keep) mark_ = to;
    run_ = Run::none;
    moved();
}
void TextInput::moved() noexcept {
    restart_ = follow_ = true;
    goal_ = -1.0f;
}

void TextInput::vertical(int by, bool keep) {
    const TextBox how = look();
    const Vector<Line> &all = lines(how);
    const std::string text = shown(), unhidden = plain();
    const std::string_view view = text;
    const std::size_t here = to_shown(unhidden, caret_), current = line_of(all, here);
    float x = goal_;
    if (x < 0.0f)
        x = ui().fonts().width(how.font, how.size,
                               view.substr(all[current].begin, std::min(here, all[current].end) - all[current].begin));
    const std::ptrdiff_t k = static_cast<std::ptrdiff_t>(current) + by;
    std::size_t to = 0;
    if (k >= static_cast<std::ptrdiff_t>(all.size())) {
        to = text_.size();
    } else if (k >= 0) {
        const Line line = all[static_cast<std::size_t>(k)];
        const std::size_t i =
            line.begin + ui().fonts().offset_at(how.font, how.size, view.substr(line.begin, line.end - line.begin), x);
        to = boundary(text_, from_shown(unhidden, i));
    }
    move(to, keep);
    goal_ = x;
}

void TextInput::erase(std::size_t to, Run run) {
    if (caret_ != mark_) return insert("");
    const auto [a, b] = std::minmax(caret_, to);
    if (a != b) change(text_.substr(0, a) + text_.substr(b), a, run);
}

bool TextInput::key(const ControlEvent &e) {
    const Key k = e.key;
    const bool keep = e.mods & mod_shift, primary = e.mods & mod_primary, alt = e.mods & mod_alt;
    const bool enter = k == Key::enter || k == Key::kp_enter;
    if (!composing_.empty())
        return k == Key::left || k == Key::right || k == Key::up || k == Key::down || k == Key::home ||
               k == Key::end || k == Key::backspace || k == Key::delete_ || enter;
    if (k == Key::left || k == Key::right) {
        const bool left = k == Key::left;
        const auto [a, b] = selection();
        if (primary) move(left ? word_left(text_, caret_) : word_right(text_, caret_), keep);
        else if (a != b && !keep) move(left ? a : b, false);
        else move(left ? previous_offset(text_, caret_) : next_offset(text_, caret_), keep);
        return true;
    }
    if (k == Key::home || k == Key::end) {
        std::size_t to = k == Key::home ? 0 : text_.size();
        if (!primary) {
            const Vector<Line> &all = lines(look());
            const std::string unhidden = plain();
            const Line line = all[line_of(all, to_shown(unhidden, caret_))];
            to = boundary(text_, from_shown(unhidden, k == Key::home ? line.begin : line.end));
        }
        move(to, keep);
        return true;
    }
    if (multiline && (k == Key::up || k == Key::down || k == Key::page_up || k == Key::page_down)) {
        const int page = std::max(static_cast<int>(inner().h / (look().size * leading)) - 1, 1);
        const int by = k == Key::up || k == Key::down ? 1 : page;
        vertical(k == Key::up || k == Key::page_up ? -by : by, keep);
        return true;
    }
    if (k == Key::backspace) {
        erase(primary ? word_left(text_, caret_) : previous_offset(text_, caret_), Run::erase);
        return true;
    }
    if (k == Key::delete_) {
        if (keep && caret_ != mark_) cut();
        else erase(primary ? word_right(text_, caret_) : next_offset(text_, caret_), Run::forward_erase);
        return true;
    }
    if (enter) {
        if (multiline && !primary) insert("\n");
        else submit();
        return true;
    }
    const char32_t c = e.codepoint >= U'A' && e.codepoint <= U'Z' ? e.codepoint + 32 : e.codepoint;
    if (primary && !alt) {
        if (c == U'a') select_all();
        else if (c == U'c') copy();
        else if (c == U'x') cut();
        else if (c == U'v') ui().paste(control());
        else if (c == U'z' && !keep) undo();
        else if (c == U'y' || (c == U'z' && keep)) redo();
        else return false;
        return true;
    }
    // (A key that types: its text comes by itself; no shortcut takes it.)
    return c != 0 && !primary && !alt && k != Key::tab && k != Key::escape;
}

/* What an input method composes becomes text when the user goes on elsewhere, as the fields of
   Windows do. The input method is told to forget it. */
void TextInput::take_composition() {
    if (composing_.empty()) return;
    const std::string text = std::exchange(composing_, {});
    ui().stop_text_input(control());
    insert(text);
}

bool TextInput::on_event(const ControlEvent &e) {
    const bool left = e.button == PointerButton::left;
    switch (e.kind) {
    case ControlEventKind::down: {
        if (!left) return false;
        take_composition();
        if (!alive()) return true;
        const std::size_t i = index_at(e.pos);
        if (e.clicks == 2) {
            std::size_t a = word_left(text_, next_offset(text_, i)), b = a;
            while (b < text_.size() && is_word(at(text_, b))) b = next_offset(text_, b);
            select(a, std::max(b, next_offset(text_, a)));
        } else if (e.clicks > 2) {
            select_all();
        } else {
            move(i, e.mods & mod_shift);
        }
        return true;
    }
    case ControlEventKind::drag:
        if (!left) return false;
        if (e.clicks < 2) move(index_at(e.pos), true);
        return true;
    case ControlEventKind::up:
    case ControlEventKind::click:
    case ControlEventKind::drag_start: return left;
    case ControlEventKind::wheel: {
        if (!multiline) return false;
        const float before = scroll_;
        scroll_to(scroll_ - static_cast<float>(finlet::as<basic::Vec2>(e.delta).y) * 40.0f);
        follow_ = false;    // (not back to the caret)
        return scroll_ != before;
    }
    case ControlEventKind::focus: restart_ = follow_ = true; return true;
    case ControlEventKind::blur:
        take_composition();
        if (!alive()) return true;
        end_edit();
        if (alive()) ui().stop_text_input(control());
        return true;
    case ControlEventKind::text:
        composing_.clear();
        insert(e.text, characters(e.text) > 1 || (!e.text.empty() && is_space(at(e.text, 0))) ? Run::none : Run::type);
        return true;
    case ControlEventKind::composition: {
        const std::string text(e.text);
        if (!text.empty() && caret_ != mark_) insert("");
        if (!alive()) return true;
        composing_ = text;
        composing_cursor_ = after_characters(composing_, static_cast<std::size_t>(std::max(e.cursor, 0)));
        restart_ = follow_ = true;
        return true;
    }
    case ControlEventKind::key: return key(e);
    case ControlEventKind::dismiss: return !composing_.empty();
    default: return false;
    }
}

// ---- drawing ----

void TextInput::scroll_to(float v) {
    const TextBox how = look();
    const basic::Rect in = inner();
    const float room = multiline ? static_cast<float>(lines(how).size()) * how.size * leading - in.h
                                 : ui().fonts().width(how.font, how.size, shown()) + 2.0f - in.w;
    scroll_ = std::max(0.0f, std::min(v, room));
}

void TextInput::paint(Painter &p) {
    p.box(control(), bounds());
    const TextBox how = look();
    const basic::Rect in = inner();
    const float step = how.size * leading, baseline = ui().fonts().baseline(how.font, how.size);
    const std::string text = shown(), unhidden = plain();
    const std::string_view view = text;
    const bool focused = control().states() & state::focus;
    const Vector<Line> &all = lines(how);
    const auto width = [&](std::string_view s) { return ui().fonts().width(how.font, how.size, s); };

    const std::size_t here = to_shown(unhidden, caret_ + (composing_.empty() ? 0 : composing_cursor_));
    const std::size_t current = line_of(all, here);
    const float caret_x = width(view.substr(all[current].begin, std::min(here, all[current].end) - all[current].begin));
    const float caret_y = static_cast<float>(current) * step;
    if (focused) {
        // Scrolls so that the caret shows.
        const float at = multiline ? caret_y : caret_x, room = multiline ? in.h - step : in.w - 2.0f;
        if (follow_) scroll_ = std::max(std::min(scroll_, at), at - room);
        scroll_to(scroll_);
    }
    const float left = multiline ? in.x : in.x - scroll_;
    const float top = multiline ? in.y - scroll_ : in.y + (in.h - how.size) * 0.5f;

    p.push_clip(rect(in.x - 1.0f, in.y - 2.0f, in.w + 2.0f, in.h + 4.0f));
    if (text.empty() && !placeholder.empty()) {
        const TextBox hint = look("placeholder");
        p.text(hint.font, hint.size, placeholder, vec2(in.x, top + baseline), hint.color);
    }
    const auto [from, to] = selection();
    const std::size_t a = to_shown(unhidden, from), b = to_shown(unhidden, to);
    const std::size_t composed = to_shown(unhidden, caret_), composed_end = to_shown(unhidden, caret_ + composing_.size());
    for (std::size_t k = 0; k < all.size(); ++k) {
        const float y = top + static_cast<float>(k) * step;
        if (y > in.y + in.h || y + step < in.y) continue;
        const Line line = all[k];
        const std::string_view words = view.substr(line.begin, line.end - line.begin);
        if (focused && a != b && a <= line.end && b >= line.begin && composing_.empty()) {
            const float x0 = width(words.substr(0, a > line.begin ? a - line.begin : 0));
            float x1 = width(words.substr(0, b - line.begin));
            if (b > line.end) x1 += how.size * 0.3f;
            p.fill_rect(rect(left + x0, y - 2.0f, x1 - x0, how.size + 4.0f),
                        color("background", rgba8(0, 0, 0, 0), "selection"));
        }
        p.text(how.font, how.size, words, vec2(left, y + baseline), how.color);
        if (!composing_.empty()) {
            const std::size_t u0 = composed > line.begin ? composed - line.begin : 0;
            const std::size_t end = std::min(composed_end, line.end);
            if (end > line.begin && end - line.begin > u0)
                p.fill_rect(rect(left + width(words.substr(0, u0)), y + how.size + 1.0f,
                                 width(words.substr(u0, end - line.begin - u0)), 1.0f),
                            how.color);
        }
    }
    if (focused) {
        const double now = ui().now();
        if (std::exchange(restart_, false)) seen_ = now;
        const double since = std::max(now - seen_, 0.0);
        if (static_cast<long long>(since / blink) % 2 == 0)
            p.fill_rect(rect(left + caret_x, top + caret_y - 1.0f, 1.5f, how.size + 2.0f),
                        color("border_color", how.color, "caret"));
        ui().animate_after(blink - std::fmod(since, blink));
        const TextInputKind kind = password ? TextInputKind::password : multiline ? TextInputKind::multiline : input_kind;
        ui().set_text_input(control(), kind, rect(left + caret_x, top + caret_y, 1.0f, how.size));
    }
    p.pop_clip();
}

void TextInput::describe(Fields &f) {
    const bool one = f.single();
    f.flag("password", password);
    std::string text = password && !one ? std::string() : text_;    // (a file does not have it)
    f.text("text", text);
    f.text("placeholder", placeholder);
    f.flag("multiline", multiline);
    f.whole("max_length", max_length);
    if (f.reading() || one || (!password && !multiline)) f.choice("kind", input_kind, input_kind_names);
    f.whole("rows", rows);
    f.number("columns", columns);
    if (!f.reading()) return;
    set_text(text);
    if (!one) caret_ = mark_ = text_.size();
    mark();
}

// ---- NumberField ----

NumberField::NumberField(Ui &ui, double value, double from, double to, double by, int after,
                         std::function<void(double)> heard)
    : Is(ui, number_text(value, after)), min(from), max(to), step(by), digits(after), on_value(std::move(heard)),
      value_(value) {
    input_kind = TextInputKind::number;
    columns = 4.0f;
}

void NumberField::set_value(double value) {
    value_ = value;
    if (!alive() || !(control().states() & state::focus) || !editing()) set_text(number_text(value, digits));
}

std::string NumberField::allowed(std::string_view text) const {
    std::string out;
    for (char c : text)
        if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.' || c == 'e' || c == 'E') out += c;
    return out;
}

void NumberField::choose(double value) {
    const double v = std::min(std::max(value, min), max);
    if (v == value_) return;
    value_ = v;
    call(on_value, v);
}

/* Takes the number that is typed; whether it is one. */
bool NumberField::read() {
    double v = 0.0;
    if (!parse(text(), v) || std::isnan(v) || v < min || v > max) return false;
    choose(v);
    return true;
}

void NumberField::changed() {
    const bool good = read();
    if (alive()) set_state("invalid", !good);
}

void NumberField::step_by(double n) {
    begin_edit();
    if (!alive()) return;
    choose(snapped(value_ + n * step, min, max, 0.0));
    if (alive()) write();
}

void NumberField::show_value() {
    set_text(number_text(value_, digits));
}

void NumberField::write() {
    show_value();
    set_state("invalid", false);
    select_all();
}

bool NumberField::on_event(const ControlEvent &e) {
    if (e.kind == ControlEventKind::key && (e.key == Key::up || e.key == Key::down)) {
        step_by((e.key == Key::up ? 1.0 : -1.0) * (e.mods & mod_shift ? 10.0 : 1.0));
        return true;
    }
    if (e.kind == ControlEventKind::blur) {
        const bool taken = TextInput::on_event(e);
        if (alive()) write();
        return taken;
    }
    if (e.kind == ControlEventKind::focus) select_all();
    return TextInput::on_event(e);
}

void NumberField::submit() {
    write();
    TextInput::submit();
}

void NumberField::describe_number(Fields &f) {
    if (f.single()) TextInput::describe(f);    // (a file has only what is a number's)
    f.number("value", value_);
    f.number("min", min);
    f.number("max", max);
    f.whole("digits", digits);
    f.text("placeholder", placeholder);
    f.number("columns", columns);
}

void NumberField::describe(Fields &f) {
    describe_number(f);
    f.number("step", step);
    if (!f.reading()) return;
    f.single() ? set_value(value_) : show_value();
    mark();
}

// ---- SpinBox ----

SpinBox::SpinBox(Ui &ui, double value, double from, double to, double by, int after, std::function<void(double)> heard)
    : Is(ui, value, from, to, by, after, std::move(heard)) {
    set_type("SpinBox");
    control().set_padding(edges(8.0f, 6.0f, 44.0f, 6.0f));
}

void SpinBox::repeat_after(double seconds) {
    timer_ = ui().after(seconds, [this] {
        repeat_after(static_cast<double>(number("repeat_interval", 0.06f)));
        step_by(side_);
    });
}
void SpinBox::let_go() {
    side_ = 0.0;
    ui().cancel_after(std::exchange(timer_, 0));
}
void SpinBox::gone() {
    let_go();
    NumberField::gone();
}

bool SpinBox::on_event(const ControlEvent &e) {
    if (e.kind == ControlEventKind::down && e.button == PointerButton::left) {
        const float x = static_cast<float>(finlet::as<basic::Vec2>(e.pos).x), w = width();
        const double side = x >= w - 20.0f ? 1.0 : x >= w - 40.0f ? -1.0 : 0.0;
        if (side != 0.0) {
            let_go();
            side_ = side;
            repeat_after(static_cast<double>(number("repeat_delay", 0.4f)));
            step_by(side);
            return true;
        }
    }
    const bool moving = e.kind == ControlEventKind::drag || e.kind == ControlEventKind::drag_start;
    if (side_ != 0.0 && (moving || e.kind == ControlEventKind::up || e.kind == ControlEventKind::cancel ||
                         e.kind == ControlEventKind::click)) {
        if (!moving) {
            let_go();
            end_edit();
        }
        return true;
    }
    return NumberField::on_event(e);
}

void SpinBox::paint(Painter &p) {
    NumberField::paint(p);
    const float w = width(), h = height();
    const Color c = color("border_color", rgba8(255, 255, 255), "sign");
    for (const bool more : {false, true}) {
        const float x = more ? w - 20.0f : w - 40.0f;
        p.box(control(), rect(x + 1.0f, 3.0f, 17.0f, h - 6.0f), style_name("button"));
        const float mx = x + 9.5f, my = h * 0.5f;
        p.fill_rect(rect(mx - 4.0f, my - 0.75f, 8.0f, 1.5f), c);
        if (more) p.fill_rect(rect(mx - 0.75f, my - 4.0f, 1.5f, 8.0f), c);
    }
}

// ---- DragNumber ----

DragNumber::DragNumber(Ui &ui, double value, double from, double to, double speed, int after,
                       std::function<void(double)> heard)
    : Is(ui, value, from, to, speed, after, std::move(heard)) {
    set_type("DragNumber");
    control().set_cursor(Cursor::resize_ew);
}

Vec2 DragNumber::measure(std::optional<float>) {
    const TextBox how = look();
    return vec2(std::max(ui().fonts().width(how.font, how.size, shown_text()), how.size * 3.0f), line_height(how));
}

void DragNumber::start_typing() {
    if (typing_ || !alive()) return;
    typing_ = true;
    control().set_cursor(Cursor::text);
    show_value();
    ui().router().focus(control());
    if (alive()) select_all();
}

void DragNumber::stop_typing() {
    if (!typing_ || !alive()) return;
    typing_ = false;
    control().set_cursor(Cursor::resize_ew);
}

void DragNumber::submit() {
    NumberField::submit();
    stop_typing();
}

bool DragNumber::on_event(const ControlEvent &e) {
    const ControlEventKind kind = e.kind;
    const bool left = e.button == PointerButton::left;
    if (kind == ControlEventKind::blur) {
        const bool taken = NumberField::on_event(e);
        stop_typing();
        return taken;
    }
    if (typing_) {
        if (kind == ControlEventKind::dismiss && composition().empty()) {
            submit();
            return true;
        }
        return NumberField::on_event(e);
    }
    const float x = static_cast<float>(finlet::as<basic::Vec2>(e.pos).x);
    if (kind == ControlEventKind::down) {
        if (!left) return false;
        from_ = value();
        from_x_ = x;
        dragged_ = false;
        return true;
    }
    if (kind == ControlEventKind::drag && left) {
        const float by = x - from_x_;
        if (!dragged_ && std::fabs(by) < 3.0f) return true;
        dragged_ = true;
        begin_edit();
        if (!alive()) return true;
        const double fast = e.mods & mod_shift ? 10.0 : e.mods & mod_alt ? 0.1 : 1.0;
        // (From here on: another speed does not jump.)
        from_ = std::min(std::max(from_ + static_cast<double>(by) * step * fast, min), max);
        from_x_ = x;
        double to = from_;
        parse(number_text(from_, digits), to);
        choose(to);
        if (alive()) show_value();
        return true;
    }
    if (kind == ControlEventKind::up || kind == ControlEventKind::cancel) {
        end_edit();
        return true;
    }
    if (kind == ControlEventKind::click) {
        if (left && !dragged_) start_typing();
        return left;
    }
    const bool enter = e.key == Key::enter || e.key == Key::kp_enter;
    if (kind == ControlEventKind::confirm || (kind == ControlEventKind::key && enter)) {
        start_typing();
        return true;
    }
    if (kind == ControlEventKind::text) {
        const std::string text(e.text);    // (starting may move the focus, and much with it)
        start_typing();
        if (!alive()) return true;
        ControlEvent typed = e;
        typed.text = text;
        return NumberField::on_event(typed);
    }
    if (kind == ControlEventKind::key && e.key != Key::up && e.key != Key::down) return false;
    if (kind == ControlEventKind::key_up) {
        end_edit();
        return false;
    }
    if (kind == ControlEventKind::drag_start) return true;
    return NumberField::on_event(e);
}

void DragNumber::paint(Painter &p) {
    if (typing_) return NumberField::paint(p);
    p.box(control(), bounds());
    TextBox how = look();
    how.x = TextAlign::center;
    how.overflow = TextOverflow::ellipsis;
    p.text(shown_text(), control().content_rect(), how);
}

void DragNumber::describe(Fields &f) {
    describe_number(f);
    f.number("speed", step);
    if (f.single()) f.number("step", step);    // (every number field has it)
    f.text("prefix", prefix);
    f.text("suffix", suffix);
    if (typing_) f.leave_out("cursor");    // (the widget's own)
    if (!f.reading()) return;
    f.single() ? set_value(value()) : show_value();
    mark();
}

// ---- AngleField ----

AngleField::AngleField(Ui &ui, double angle, std::function<void(double)> heard)
    : Is(ui, degrees(angle), -1.0e15, 1.0e15, 1.0, 1), on_angle(std::move(heard)) {
    suffix = "\xC2\xB0";
}
double AngleField::angle() const noexcept { return radians(value()); }
void AngleField::set_angle(double angle) { set_value(degrees(angle)); }
void AngleField::choose(double value) {
    const double before = this->value();
    DragNumber::choose(value);
    if (alive() && this->value() != before) call(on_angle, angle());
}
void AngleField::describe(Fields &f) {
    if (f.single()) DragNumber::describe(f);    // (a file has only the angle)
    const double before = angle();
    double a = before;
    f.number("angle", a);
    if (typing()) f.leave_out("cursor");
    if (!f.reading()) return;
    if (!f.single() || a != before) set_angle(a);
    mark();
}

// ---- VectorField ----

VectorField::VectorField(Ui &ui, const Vector<double> &values, std::function<void(const Vector<double> &)> heard,
                         const VectorOptions &options)
    : Is(ui, FlexOptions{.gap = 4.0f}), on_change(std::move(heard)) {
    fill(values, options);
}

void VectorField::fill(const Vector<double> &values, const VectorOptions &o) {
    clear();
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto &f = add<DragNumber>(values[i], o.min, o.max, o.speed, o.digits);
        if (values.size() <= std::size(axes)) f.prefix = axes[i];
        f->set_grow(1.0f);
        f->set_basis(0.0f);
        f.on_value = [this](double) { call(on_change, this->values()); };
    }
}

Vector<DragNumber *> VectorField::fields() const {
    Vector<DragNumber *> out;
    for (Widget *w : children())
        if (DragNumber *f = w->as<DragNumber>()) out.push_back(f);
    return out;
}
Vector<double> VectorField::values() const {
    Vector<double> out;
    for (const DragNumber *f : fields()) out.push_back(f->value());
    return out;
}
void VectorField::set_values(const Vector<double> &values) {
    const Vector<DragNumber *> all = fields();
    for (std::size_t i = 0; i < std::min(all.size(), values.size()); ++i)
        if (all[i]->value() != values[i]) all[i]->set_value(values[i]);
}

void VectorField::describe(Fields &f) {
    const Vector<DragNumber *> all = fields();
    Vector<double> v = values();
    VectorOptions o;
    if (!all.empty()) o = {all[0]->min, all[0]->max, all[0]->step, all[0]->digits};
    f.numbers("values", v);
    if (f.reading() || !all.empty()) {
        f.number("min", o.min);
        f.number("max", o.max);
        if (f.reading() || o.speed != 0.1) f.number("speed", o.speed);
        if (f.reading() || o.digits != 2) f.whole("digits", o.digits);
    }
    if (f.reading()) fill(v, o);
}

}  // namespace finlet
