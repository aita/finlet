/*
 * ComboBox: a Dropdown whose list has a field to search it. See popups.hpp.
 */
#ifndef FINLET_CHOICES_HPP
#define FINLET_CHOICES_HPP

#include <functional>
#include <string>
#include <string_view>

#include "finlet/popups.hpp"

namespace finlet {

/* With `free` the user may enter a text that is not in the list: then `selected` is -1, `value`
   that text, and `on_change` gets -1. */
class ComboBox : public Is<ComboBox, Dropdown> {
public:
    static constexpr const char *type = "ComboBox";
    explicit ComboBox(Ui &ui, Vector<std::string> options = {}, int selected = -1, std::function<void(int)> on_change = {});

    bool free = false;
    int rows = 10;    // how many of the list show at once, at most

    /* Takes a text of the user's own. */
    void type_in(std::string_view text);
    void open() override;
    void describe(Fields &f) override;
};

}  // namespace finlet

#endif
