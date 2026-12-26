/* The smallest program in C. (README.md shows it.) */
#include <stdio.h>

#include "finlet.h"

static long long label;

/* What the user did with a widget. */
static void told(long long control, long long user, int what, double a, double b, const char *text) {
    (void)control, (void)user, (void)a, (void)b, (void)text;
    if (what == FIN_TOLD_PRESS) fin_widget_set_text(label, "text", "Pressed");
}

int main(void) {
    if (!fin_open("Hello", 400, 200, FIN_RENDERER_AUTO)) {
        fprintf(stderr, "%s\n", fin_error());
        return 1;
    }
    fin_widget_callback(told);

    long long center = fin_control_new(FIN_LAYOUT_CENTER, 0, 0);
    long long box = fin_control_new(FIN_LAYOUT_FLEX, 0, 0);
    long long button = fin_widget_new("Button", 0, 0);
    label = fin_widget_new("Label", 0, 0);
    fin_widget_set_text(label, "text", "Nothing yet");
    fin_widget_set_text(button, "text", "Press");
    fin_set(box, FIN_DIRECTION, 1, 0, 0, 0);    /* a column */
    fin_style_set_number(box, fin_name("gap"), 8);
    fin_control_add(box, label, -1);
    fin_control_add(box, button, -1);
    fin_control_add(center, box, -1);
    fin_set(center, FIN_ANCHOR, 0, 0, 1, 1);    /* all of the window */
    fin_root_add(center, 0);

    while (fin_step(-1)) {}
    fin_end();
    return 0;
}
