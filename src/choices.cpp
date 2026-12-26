#include "finlet/choices.hpp"

#include <algorithm>

#include "finlet/fields.hpp"
#include "finlet/form.hpp"
#include "finlet/lists.hpp"

namespace finlet {

namespace {

/* Its characters in small letters, of the alphabets whose capitals are a fixed way off. */
Vector<char32_t> small_letters(std::string_view s) {
    Vector<char32_t> out;
    for (std::size_t i = 0; i < s.size();) {
        char32_t c = next_code_point(s, i);
        const auto in = [c](char32_t a, char32_t b) { return c >= a && c <= b; };
        if (in(U'A', U'Z') || (in(0xC0, 0xDE) && c != 0xD7) || in(0x391, 0x3A9) || in(0x410, 0x42F) || in(0xFF21, 0xFF3A)) c += 32;
        else if (in(0x400, 0x40F)) c += 80;
        out.push_back(c);
    }
    return out;
}

/* The field over the list: what is typed there chooses among the lines. */
class ComboSearch : public Is<ComboSearch, TextInput> {
public:
    static constexpr const char *type = "ComboSearch";
    ComboSearch(Ui &ui, ComboBox &combo, Layer &layer) : Is(ui), combo_(combo.id()), layer_(layer.id()) {
        placeholder = "\xE2\x80\xA6";
    }

    /* Lists the choices that have the text in them. */
    void search() {
        const ComboBox *combo = part<ComboBox>(combo_);
        ListView *list = part<ListView>(list_);
        if (!combo || !list) return;
        const Vector<char32_t> wanted = small_letters(text());
        found_.clear();
        list->items.clear();
        for (std::size_t i = 0; i < combo->options().size(); ++i) {
            const std::string &option = combo->options()[i];
            const Vector<char32_t> all = small_letters(option);
            if (std::search(all.begin(), all.end(), wanted.begin(), wanted.end()) == all.end()) continue;
            found_.push_back(static_cast<int>(i));
            list->items.push_back(option);
        }
        list->set_selected(found_.empty() ? -1 : 0);
        list->control().scroll_to(vec2(0.0f, 0.0f));
        list->refresh();
    }
    void take(int line) {
        const int choice = line >= 0 && static_cast<std::size_t>(line) < found_.size() ? found_[static_cast<std::size_t>(line)] : -1;
        const std::string typed = text();
        // (Closing destroys this; its memory stays until the event is over.)
        if (Layer *layer = part<Layer>(layer_)) layer->close();
        ComboBox *combo = part<ComboBox>(combo_);
        if (!combo) return;
        if (choice >= 0) combo->choose(choice);
        else if (combo->free && !typed.empty()) combo->type_in(typed);
    }
    void submit() override {
        const ListView *list = part<ListView>(list_);
        take(list ? list->selected() : -1);
    }
    bool on_event(const ControlEvent &e) override {
        const bool moves = e.key == Key::up || e.key == Key::down || e.key == Key::page_up || e.key == Key::page_down;
        ListView *list = part<ListView>(list_);
        if (e.kind == ControlEventKind::key && moves && list) return list->on_event(e);
        return TextInput::on_event(e);
    }
    void use(const ListView &list) { list_ = list.id(); }

protected:
    void changed() override {
        TextInput::changed();
        if (alive()) search();
    }

private:
    template <class W>
    W *part(ControlId id) const noexcept {
        Widget *w = Widget::of(ui().tree().get(id));
        return w ? w->as<W>() : nullptr;
    }
    ControlId combo_, layer_, list_;
    Vector<int> found_;    // the choice that each line is
};

/* The field and the list, on the ground of a menu. */
class ComboMenu : public Is<ComboMenu, VBox> {
public:
    static constexpr const char *type = "ComboMenu";
    explicit ComboMenu(Ui &ui) : Is(ui, FlexOptions{.gap = 4.0f}) {
        set_type("MenuPanel");
        control().set_takes_pointer(true);
    }
};

}  // namespace

ComboBox::ComboBox(Ui &ui, Vector<std::string> options, int selected, std::function<void(int)> changed)
    : Is(ui, std::move(options), selected, std::move(changed)) {}

void ComboBox::type_in(std::string_view text) {
    const std::string typed(text);
    set_selected(-1);
    typed_ = typed;
    call(on_change, -1);
}

void ComboBox::open() {
    const WindowId window = ui().router().window_of(control()).value_or(0);
    const auto r = finlet::as<basic::Rect>(control().window_rect());
    Layer &layer = make<Layer>(ui());
    ComboMenu &box = make<ComboMenu>(ui());
    ComboSearch &search = box.add<ComboSearch>(*this, layer);
    ListView &list = box.add<ListView>();
    const int shown = std::max(1, std::min(rows, static_cast<int>(options().size())));
    list->set_min_size(vec2(0.0f, static_cast<float>(shown) * list.row_height + 8.0f));
    list.on_pick = [&search](int line) { search.take(line); };
    search.use(list);
    search.search();
    if (selected() >= 0) list.set_selected(selected());
    layer.inside_only = true;    // (a window of its own would not get what is typed)
    layer.open(window);
    layer.put(box, rect(r.x, r.y, r.w, r.h + 2.0f));
    ui().router().focus(search.control());
}

void ComboBox::describe(Fields &f) {
    Dropdown::describe(f);
    f.flag("free", free);
    f.whole("rows", rows);
    std::string typed = selected() < 0 ? typed_ : std::string();
    f.text("value", typed);
    if (f.has("value")) typed_ = typed;
}

}  // namespace finlet
