// Finlet's windowing library in a browser: one window, the page's <canvas id="canvas"> (made when
// the page has none). The listeners are JavaScript, which calls the finlet_web_ functions below.
#include <emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <optional>
#include <string>
#include <utility>

#include "finlet/text.hpp"
#include "finlet/window.hpp"

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdollar-in-identifier-extension"    // (EM_JS makes identifiers of the code)
EM_JS_DEPS(finlet_web, "$UTF8ToString,$stringToNewUTF8,$FS");

EM_JS(void, finlet_js_start, (const char *title), {
    var canvas = document.getElementById("canvas");
    if (!canvas) {
        canvas = document.createElement("canvas");
        canvas.id = "canvas";
        canvas.style.cssText = "position:fixed;left:0;top:0;width:100%;height:100%;display:block";
        document.body.appendChild(canvas);
    }
    canvas.tabIndex = 0;
    canvas.style.outline = "none";
    canvas.style.touchAction = "none";
    if (title) document.title = UTF8ToString(title);

    // What takes text for the canvas: input methods work on an element that can be edited.
    var field = document.createElement("textarea");
    field.setAttribute("autocomplete", "off");
    field.setAttribute("autocapitalize", "off");
    field.setAttribute("spellcheck", "false");
    field.setAttribute("aria-hidden", "true");
    field.tabIndex = -1;
    field.style.cssText = "position:fixed;width:1px;height:1em;padding:0;border:0;margin:0;opacity:0;" +
        "resize:none;overflow:hidden;z-index:-1;font-size:16px";
    document.body.appendChild(field);

    var f = { canvas: canvas, field: field, on: [], pasted: null, pastedAt: 0, typing: false, scale: 0, width: 0,
              height: 0, glyphs: null };
    globalThis.finletWeb = f;
    var listen = function(on, name, call, options) {
        on.addEventListener(name, call, options);
        f.on.push([on, name, call, options]);
    };
    var mods = function(e) {
        return (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0);
    };
    var text = function(call, s, a, b) {
        var p = stringToNewUTF8(s);
        call(p, a, b);
        _finlet_web_free(p);
    };
    f.text = text;
    // Puts a copy of the user's file among the program's own; gives its path.
    f.keep = function(file) {
        return file.arrayBuffer().then(function(bytes) {
            // (A folder for each, so that one with the name of another does not replace it.)
            var folder = "/browsed" + (f.browsed = (f.browsed || 0) + 1);
            FS.mkdir(folder);
            var path = folder + "/" + (file.name || "picture").replace(new RegExp("[\\\\/\\n]", "g"), "_");
            FS.writeFile(path, new Uint8Array(bytes));
            return path;
        });
    };
    var ours = function() {
        var a = document.activeElement;
        return !a || a === document.body || a === canvas || a === field;
    };
    var kinds = { mouse: 0, touch: 1, pen: 2 };
    var pointer = function(what, e) {
        var box = canvas.getBoundingClientRect();
        var kind = kinds[e.pointerType] || 0;
        _finlet_web_pointer(what, kind === 0 ? 0 : e.pointerId, kind, e.button, e.clientX - box.left, e.clientY - box.top,
                            kind === 0 ? (e.buttons ? 1 : 0) : e.pressure, mods(e), e.timeStamp / 1000);
    };
    listen(canvas, "pointerenter", function(e) { pointer(0, e); });
    listen(canvas, "pointerleave", function(e) { pointer(1, e); });
    listen(canvas, "pointermove", function(e) {
        // (A mouse's second button comes as a move, and every point between two frames in one event.)
        if (e.button >= 0) pointer(e.buttons & [1, 4, 2, 8, 16][e.button] ? 3 : 4, e);
        var all = e.getCoalescedEvents ? e.getCoalescedEvents() : [];
        if (all.length < 2) pointer(2, e);
        else all.forEach(function(p) { pointer(2, p); });
    });
    listen(canvas, "pointerdown", function(e) {
        if (!ours() || document.activeElement === document.body) canvas.focus({ preventScroll: true });
        try { canvas.setPointerCapture(e.pointerId); } catch (x) {}
        pointer(3, e);
        e.preventDefault();
    });
    // (The browser moves the focus after a press, away from the field.)
    listen(canvas, "mousedown", function(e) { e.preventDefault(); });
    listen(canvas, "pointerup", function(e) { pointer(4, e); });
    listen(canvas, "pointercancel", function(e) { pointer(5, e); });
    listen(canvas, "contextmenu", function(e) { e.preventDefault(); });
    listen(canvas, "wheel", function(e) {
        var box = canvas.getBoundingClientRect();
        var by = e.deltaMode === 0 ? 100 : e.deltaMode === 1 ? 3 : 1;
        _finlet_web_wheel(e.deltaX / by, -e.deltaY / by, e.clientX - box.left, e.clientY - box.top, mods(e), e.timeStamp / 1000);
        e.preventDefault();
    }, { passive: false });

    var key = function(down, e) {
        if (!ours() || e.isComposing || e.keyCode === 229) return;    // (an input method has it)
        var point = e.key.length <= 2 && Array.from(e.key).length === 1 ? e.key.toLowerCase().codePointAt(0) : 0;
        if (e.shiftKey && /^Digit/.test(e.code)) point = e.code.charCodeAt(5);
        text(function(s) { _finlet_web_key(down, s, point, mods(e), e.repeat ? 1 : 0, e.timeStamp / 1000); }, e.code);
        var command = e.ctrlKey || e.metaKey;
        // What the browser would do with a key that a program uses. Copying and pasting stay its own.
        if (/^(Tab|Backspace|Delete|Enter|NumpadEnter|Escape|Arrow|Page|Home|End|F1$)/.test(e.code) ||
            (e.code === "Space" && !f.typing) || (command && /^Key[ABDFGHIKLOPSUYZ]$/.test(e.code)) || e.key === "Alt")
            e.preventDefault();
    };
    listen(window, "keydown", function(e) { key(1, e); });
    listen(window, "keyup", function(e) { key(0, e); });

    var composing = false;
    listen(field, "compositionstart", function() { composing = true; });
    listen(field, "compositionupdate", function(e) {
        text(function(s) { _finlet_web_composition(s, Array.from(e.data).length, 0); }, e.data);
    });
    listen(field, "compositionend", function(e) {
        composing = false;
        text(function(s) { _finlet_web_composition(s, 0, 0); }, "");
        if (e.data) text(_finlet_web_text, e.data);
        field.value = "";
    });
    listen(field, "input", function(e) {
        if (composing || e.isComposing) return;
        if (e.inputType !== "insertFromPaste" && field.value && f.typing && e.data) text(_finlet_web_text, e.data);
        field.value = "";
    });
    listen(document, "paste", function(e) {
        if (!ours() || !e.clipboardData) return;
        f.pasted = e.clipboardData.getData("text/plain");
        f.pastedImage = Array.from(e.clipboardData.files).find(function(file) { return file.type.indexOf("image") === 0; }) || null;
        f.pastedAt = performance.now();
        _finlet_web_wake();
        e.preventDefault();
    });

    // Files dragged in from outside; what is dropped is copied among the program's own.
    var files = function(what, e, paths) {
        var box = canvas.getBoundingClientRect();
        text(function(s) { _finlet_web_files(what, s, e.clientX - box.left, e.clientY - box.top, mods(e)); }, paths);
    };
    var has = function(e) { return e.dataTransfer && Array.from(e.dataTransfer.types).includes("Files"); };
    listen(canvas, "dragover", function(e) {
        if (!has(e)) return;
        e.preventDefault();
        e.dataTransfer.dropEffect = "copy";
        files(0, e, "");
    });
    listen(canvas, "dragleave", function(e) { if (has(e)) files(1, e, ""); });
    listen(canvas, "drop", function(e) {
        if (!has(e)) return;
        e.preventDefault();
        var got = Array.from(e.dataTransfer.files).map(function(file) { return f.keep(file).catch(function() { return ""; }); });
        Promise.all(got).then(function(all) {
            if (globalThis.finletWeb !== f) return;
            var paths = all.filter(function(p) { return p; });    // (a folder cannot be read)
            files(paths.length ? 2 : 1, e, paths.join("\n"));
        });
    });

    listen(window, "focus", function() { _finlet_web_event(0); });
    listen(window, "blur", function() { _finlet_web_event(1); });
    listen(document, "visibilitychange", function() { _finlet_web_event(document.hidden ? 2 : 3); });
    listen(canvas, "webglcontextlost", function(e) { e.preventDefault(); });
    listen(canvas, "webglcontextrestored", function() { _finlet_web_event(4); });
});

EM_JS(int, finlet_js_reduced_motion, (void), {
    return window.matchMedia && matchMedia("(prefers-reduced-motion: reduce)").matches ? 1 : 0;
});

EM_JS(void, finlet_js_stop, (void), {
    var f = globalThis.finletWeb;
    if (!f) return;
    f.on.forEach(function(l) { l[0].removeEventListener(l[1], l[2], l[3]); });
    f.field.remove();
    f.canvas.style.cursor = "";
    globalThis.finletWeb = null;
});

/* Gives the canvas as many pixels as it takes on the screen; what it is now goes to `out`:
   its size on the page and the scale. Whether that changed. */
EM_JS(int, finlet_js_size, (float *out), {
    var f = globalThis.finletWeb, c = f.canvas, scale = window.devicePixelRatio || 1;
    var width = c.clientWidth, height = c.clientHeight;
    var changed = f.width !== width || f.height !== height || f.scale !== scale;
    if (changed) {
        f.width = width;
        f.height = height;
        f.scale = scale;
        c.width = Math.max(Math.round(width * scale), 1);
        c.height = Math.max(Math.round(height * scale), 1);
    }
    HEAPF32[out >> 2] = width;
    HEAPF32[(out >> 2) + 1] = height;
    HEAPF32[(out >> 2) + 2] = scale;
    return changed ? 1 : 0;
});

EM_JS(void, finlet_js_cursor, (const char *name), { globalThis.finletWeb.canvas.style.cursor = UTF8ToString(name); });
EM_JS(void, finlet_js_title, (const char *title), { document.title = UTF8ToString(title); });
EM_JS(int, finlet_js_hidden, (void), { return document.hidden ? 1 : 0; });
EM_JS(void, finlet_js_focus, (void), { globalThis.finletWeb.canvas.focus({ preventScroll: true }); });

EM_JS(void, finlet_js_type, (int on, const char *mode, float x, float y, float height), {
    var f = globalThis.finletWeb;
    f.typing = !!on;
    if (!on) {
        f.field.value = "";
        if (document.activeElement === f.field) f.canvas.focus({ preventScroll: true });
        return;
    }
    // (Under the caret: input methods open their window there.)
    var box = f.canvas.getBoundingClientRect();
    f.field.style.left = (box.left + x) + "px";
    f.field.style.top = (box.top + y) + "px";
    f.field.style.height = height + "px";
    f.field.inputMode = UTF8ToString(mode);
    if (document.activeElement !== f.field) f.field.focus({ preventScroll: true });
});

EM_JS(void, finlet_js_copy, (const char *text), {
    var s = UTF8ToString(text), f = globalThis.finletWeb;
    f.copied = s;
    f.copiedImage = null;
    if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(s).catch(function() {});
});
EM_JS(void, finlet_js_paste, (void), {
    var f = globalThis.finletWeb;
    var answer = function(s) { f.text(_finlet_web_clipboard, s); };
    // What came with the keys for pasting; else the browser asks the user. (It has the paste after the key.)
    setTimeout(function() {
        if (f.pasted !== null && performance.now() - f.pastedAt < 1000) {
            var s = f.pasted;
            f.pasted = null;
            answer(s);
        } else if (navigator.clipboard && navigator.clipboard.readText) {
            navigator.clipboard.readText().then(answer, function() { answer(f.copied || ""); });
        } else {
            answer(f.copied || "");
        }
    }, 0);
});
EM_JS(int, finlet_js_copy_image, (const char *png, int size), {
    var f = globalThis.finletWeb;
    f.copied = "";
    f.copiedImage = new Blob([HEAPU8.slice(png, png + size)], { type: "image/png" });
    if (navigator.clipboard && navigator.clipboard.write && globalThis.ClipboardItem)
        navigator.clipboard.write([new ClipboardItem({ "image/png": f.copiedImage })]).catch(function() {});
    return 1;
});
EM_JS(void, finlet_js_paste_image, (void), {
    var f = globalThis.finletWeb;
    // (By a file, which is gone again after the call.)
    var answer = function(image) {
        if (!image) return f.text(_finlet_web_clipboard_image, "");
        f.keep(image).then(function(path) {
            f.text(_finlet_web_clipboard_image, path);
            FS.unlink(path);
            FS.rmdir(path.slice(0, path.lastIndexOf("/")));
        });
    };
    setTimeout(function() {
        if (f.pasted !== null && performance.now() - f.pastedAt < 1000) {
            f.pasted = null;
            answer(f.pastedImage);
        } else if (navigator.clipboard && navigator.clipboard.read) {
            navigator.clipboard.read().then(function(items) {
                var item = items.find(function(i) { return i.types.includes("image/png"); });
                return item ? item.getType("image/png") : null;
            }).then(answer, function() { answer(f.copiedImage); });
        } else {
            answer(f.copiedImage);
        }
    }, 0);
});
EM_JS(void, finlet_js_open, (const char *url), { window.open(UTF8ToString(url), "_blank", "noopener"); });

EM_JS(void, finlet_js_browse, (const char *accept, int several), {
    var f = globalThis.finletWeb, input = document.createElement("input");
    input.type = "file";
    input.accept = UTF8ToString(accept);
    input.multiple = several !== 0;
    input.addEventListener("change", function() {
        if (!input.files.length) return;
        Promise.all(Array.from(input.files).map(f.keep)).then(function(paths) {
            f.text(_finlet_web_browsed, paths.join(String.fromCharCode(10)));
        });
    });
    input.click();
});
EM_JS(int, finlet_js_download, (const char *path), {
    var s = UTF8ToString(path), bytes;
    try { bytes = FS.readFile(s); } catch (e) { return 0; }
    var a = document.createElement("a"), url = URL.createObjectURL(new Blob([bytes]));
    a.href = url;
    a.download = s.slice(s.lastIndexOf("/") + 1);
    a.click();
    setTimeout(function() { URL.revokeObjectURL(url); }, 60000);
    return 1;
});

/* A character by the page's own fonts: its box, or its coverage. */
EM_JS(int, finlet_js_glyph, (int c, float em, float *advance, int *box, unsigned char *coverage), {
    var f = globalThis.finletWeb;
    if (!f) return 0;
    if (!f.glyphs) f.glyphs = document.createElement("canvas").getContext("2d", { willReadFrequently: true });
    var g = f.glyphs, s = String.fromCodePoint(c), font = em + "px system-ui, sans-serif";
    var set = function() {
        g.font = font;
        g.textBaseline = "alphabetic";
        g.fillStyle = "#fff";
    };
    set();
    if (!coverage) {
        var m = g.measureText(s);
        HEAPF32[advance >> 2] = m.width;
        var left = Math.floor(-m.actualBoundingBoxLeft) - 1, top = Math.floor(-m.actualBoundingBoxAscent) - 1;
        var right = Math.ceil(m.actualBoundingBoxRight) + 1, bottom = Math.ceil(m.actualBoundingBoxDescent) + 1;
        var none = m.actualBoundingBoxRight + m.actualBoundingBoxLeft <= 0 || s.trim() === "";
        HEAP32[box >> 2] = left;
        HEAP32[(box >> 2) + 1] = top;
        HEAP32[(box >> 2) + 2] = none ? 0 : right - left;
        HEAP32[(box >> 2) + 3] = none ? 0 : bottom - top;
        return 1;
    }
    var x = HEAP32[box >> 2], y = HEAP32[(box >> 2) + 1], w = HEAP32[(box >> 2) + 2], h = HEAP32[(box >> 2) + 3];
    if (g.canvas.width < w || g.canvas.height < h) {
        g.canvas.width = Math.max(w, g.canvas.width);
        g.canvas.height = Math.max(h, g.canvas.height);
        set();
    }
    g.clearRect(0, 0, w, h);
    g.fillText(s, -x, -y);
    var pixels = g.getImageData(0, 0, w, h).data;
    for (var i = 0; i < w * h; ++i) HEAPU8[coverage + i] = pixels[4 * i + 3];
    return 1;
});
#pragma clang diagnostic pop
// clang-format on

namespace finlet {

namespace {

/* KeyboardEvent.code. */
struct KeyName {
    const char *code;
    Key key;
};
constexpr KeyName key_names[] = {
    {"Enter", Key::enter}, {"Escape", Key::escape}, {"Backspace", Key::backspace}, {"Tab", Key::tab},
    {"Space", Key::space}, {"Minus", Key::minus}, {"Equal", Key::equals}, {"BracketLeft", Key::left_bracket},
    {"BracketRight", Key::right_bracket}, {"Backslash", Key::backslash}, {"Semicolon", Key::semicolon},
    {"Quote", Key::apostrophe}, {"Backquote", Key::grave}, {"Comma", Key::comma}, {"Period", Key::period},
    {"Slash", Key::slash}, {"CapsLock", Key::caps_lock}, {"PrintScreen", Key::print_screen},
    {"ScrollLock", Key::scroll_lock}, {"Pause", Key::pause}, {"Insert", Key::insert}, {"Home", Key::home},
    {"PageUp", Key::page_up}, {"Delete", Key::delete_}, {"End", Key::end}, {"PageDown", Key::page_down},
    {"ArrowRight", Key::right}, {"ArrowLeft", Key::left}, {"ArrowDown", Key::down}, {"ArrowUp", Key::up},
    {"NumLock", Key::num_lock}, {"NumpadDivide", Key::kp_divide}, {"NumpadMultiply", Key::kp_multiply},
    {"NumpadSubtract", Key::kp_minus}, {"NumpadAdd", Key::kp_plus}, {"NumpadEnter", Key::kp_enter},
    {"Numpad0", Key::kp_0}, {"NumpadDecimal", Key::kp_period}, {"ContextMenu", Key::application},
    {"IntlRo", Key::international1}, {"KanaMode", Key::international2}, {"IntlYen", Key::international3},
    {"Convert", Key::international4}, {"NonConvert", Key::international5}, {"Lang1", Key::lang1},
    {"Lang2", Key::lang2}, {"ControlLeft", Key::left_ctrl}, {"ShiftLeft", Key::left_shift},
    {"AltLeft", Key::left_alt}, {"MetaLeft", Key::left_super}, {"ControlRight", Key::right_ctrl},
    {"ShiftRight", Key::right_shift}, {"AltRight", Key::right_alt}, {"MetaRight", Key::right_super},
};

Key after(Key first, int by) { return static_cast<Key>(static_cast<int>(first) + by); }

Key key_of(std::string_view code) {
    if (code.size() == 4 && code.starts_with("Key") && code[3] >= 'A' && code[3] <= 'Z') return after(Key::a, code[3] - 'A');
    if (code.size() == 6 && code.starts_with("Digit")) return after(Key::digit0, code[5] - '0');
    if (code.size() == 7 && code.starts_with("Numpad") && code[6] >= '1' && code[6] <= '9') return after(Key::kp_1, code[6] - '1');
    if (code.size() >= 2 && code.size() <= 3 && code[0] == 'F' && code[1] >= '1' && code[1] <= '9') {
        const int n = code.size() == 2 ? code[1] - '0' : (code[1] - '0') * 10 + code[2] - '0';
        if (n >= 1 && n <= 24) return after(Key::f1, n - 1);
    }
    for (const KeyName &n : key_names)
        if (code == n.code) return n.key;
    return Key::unknown;
}

double seconds() { return emscripten_get_now() / 1000.0; }

class Web final : public WindowSystem {
public:
    ~Web() override {
        if (open_) finlet_js_stop();
        now_ = nullptr;
    }

    bool open(const WindowDesc &desc) override {
        if (open_) return false;
        finlet_js_start(desc.title.empty() ? nullptr : desc.title.c_str());
        open_ = true;
        now_ = this;
        measure();
        events_.clear();
        return true;
    }

    bool poll(Event &out) override {
        if (events_.empty()) return false;
        out = std::move(events_.front());
        events_.pop_front();
        return true;
    }
    bool wait(double by) override {
        return std::exchange(woken_, false) || !events_.empty() || (by >= 0.0 && by < 0.001);
    }
    double now() const override { return seconds(); }
    void set_frame(Frame, void *) override {}

    bool run(Step step, void *user) override {
        step_ = step;
        user_ = user;
        // The browser calls from here on. This never returns, and leaves the stack as it is.
        emscripten_set_main_loop_arg([](void *self) { static_cast<Web *>(self)->tick(); }, this, 0, true);
        return true;
    }

    basic::Vec2 window_size(WindowId) const override { return size_; }
    float window_scale(WindowId) const override { return scale_; }
    Pixels framebuffer_size(WindowId) const override {
        int w = 0, h = 0;
        emscripten_get_canvas_element_size("#canvas", &w, &h);
        return {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)};
    }
    bool reduced_motion() const override { return finlet_js_reduced_motion() != 0; }
    bool window_shown(WindowId) const override { return !finlet_js_hidden() && size_.x > 0.0f && size_.y > 0.0f; }
    NativeWindow native(WindowId) const override {
        NativeWindow n;
        n.kind = NativeWindow::Kind::canvas;
        return n;
    }
    Vector<std::string> ask_files(const FileDialog &) override { return {}; }
    bool browse(std::string_view accept, bool several) override {
        browsed_.reset();
        finlet_js_browse(std::string(accept).c_str(), several);
        return true;
    }
    std::optional<std::string> browsed() override { return std::exchange(browsed_, std::nullopt); }
    bool download(const std::string &path) override { return finlet_js_download(path.c_str()) != 0; }
    void have_browsed(const char *path) {
        browsed_ = path;
        woken_ = true;
    }

    PlatformCapabilities capabilities() const override { return {}; }
    void request_clipboard_text(WindowId) override { finlet_js_paste(); }
    void set_clipboard_text(std::string_view text) override { finlet_js_copy(std::string(text).c_str()); }
    bool request_clipboard_image(WindowId) override {
        finlet_js_paste_image();
        return true;
    }
    bool set_clipboard_image(const ClipboardImage &image) override {
        return finlet_js_copy_image(image.png.data(), static_cast<int>(image.png.size())) != 0;
    }
    void set_cursor(WindowId, Cursor cursor) override {
        static constexpr const char *names[] = {"default", "text", "pointer", "crosshair", "move", "not-allowed", "wait",
                                                "progress", "ew-resize", "ns-resize", "nwse-resize", "nesw-resize", "none"};
        finlet_js_cursor(names[static_cast<int>(cursor)]);
    }
    void start_text_input(WindowId, TextInputKind kind, basic::Rect caret) override {
        const char *mode = kind == TextInputKind::number  ? "decimal"
                           : kind == TextInputKind::email ? "email"
                           : kind == TextInputKind::url   ? "url"
                                                          : "text";
        finlet_js_type(1, mode, caret.x, caret.y, caret.h);
    }
    void stop_text_input(WindowId) override { finlet_js_type(0, "", 0, 0, 0); }
    basic::Rect work_area(WindowId) override { return {0.0f, 0.0f, size_.x, size_.y}; }
    WindowId create_window(const WindowDesc &) override { return 0; }
    void destroy_window(WindowId) override {}
    void set_window_rect(WindowId, basic::Rect) override {}
    void set_window_title(WindowId, std::string_view title) override { finlet_js_title(std::string(title).c_str()); }
    void focus_window(WindowId) override { finlet_js_focus(); }
    bool open_url(std::string_view url) override {
        if (!is_link(url)) return false;
        finlet_js_open(std::string(url).c_str());
        return true;
    }
    void wake() override { woken_ = true; }

    Event &push(EventType type, double time) {
        Event e;
        e.type = type;
        e.time = time;
        events_.push_back(std::move(e));
        return events_.back();
    }

    static Web *now_;    // the one that is open

private:
    void measure() {
        float s[3] = {};
        if (!finlet_js_size(s)) return;
        const bool scaled = s[2] != scale_;
        size_ = {s[0], s[1]};
        scale_ = s[2];
        if (scaled) push(EventType::window_scale, seconds()).scale = scale_;
        push(EventType::window_resize, seconds()).size = size_;
    }
    void tick() {
        measure();
        if (!step_(user_)) emscripten_cancel_main_loop();
    }

    bool open_ = false;
    std::deque<Event> events_;
    basic::Vec2 size_;
    float scale_ = 0.0f;
    bool woken_ = false;
    std::optional<std::string> browsed_;
    Step step_ = nullptr;
    void *user_ = nullptr;
};
Web *Web::now_ = nullptr;

std::uint16_t mods_of(int bits) {
    static const bool mac = EM_ASM_INT({ return /Mac|iPhone|iPad/.test(navigator.platform) ? 1 : 0; }) != 0;
    auto mods = static_cast<std::uint16_t>(bits);
    if (bits & (mac ? mod_super : mod_ctrl)) mods |= mod_primary;
    return mods;
}

/* The page's fonts, by a canvas of its own. */
class CanvasGlyphs final : public GlyphSource {
public:
    bool measure(char32_t c, float em, Box &box) override {
        int b[4] = {};
        if (!finlet_js_glyph(static_cast<int>(c), em, &box.advance, b, nullptr)) return false;
        box.x = b[0];
        box.y = b[1];
        box.width = b[2];
        box.height = b[3];
        return true;
    }
    bool draw(char32_t c, float em, const Box &box, std::uint8_t *coverage) override {
        int b[4] = {box.x, box.y, box.width, box.height};
        return finlet_js_glyph(static_cast<int>(c), em, nullptr, b, coverage) != 0;
    }
};

bool context_restored = false;

}  // namespace

std::unique_ptr<WindowSystem> make_window_system() {
    // (None in a worker or in node: no page.)
    if (!EM_ASM_INT({ return typeof document === "undefined" ? 0 : 1; }) || Web::now_) return nullptr;
    return std::make_unique<Web>();
}
Vector<SystemFont> system_ui_fonts() { return {}; }
std::optional<SystemFont> system_styled_font(bool, bool) { return std::nullopt; }
std::optional<SystemFont> system_monospace_font() { return std::nullopt; }
GlyphSource *system_glyphs() {
    static CanvasGlyphs glyphs;
    return &glyphs;
}
/* For the renderer: whether the browser gave the graphics back since the last call. */
bool web_context_restored() { return std::exchange(context_restored, false); }

}  // namespace finlet

// ---- what the listeners call ----

using namespace finlet;

extern "C" {

EMSCRIPTEN_KEEPALIVE void finlet_web_free(void *p) { std::free(p); }
EMSCRIPTEN_KEEPALIVE void finlet_web_pointer(int what, int id, int kind, int button, float x, float y, float pressure, int mods,
                                             double time) {
    if (!Web::now_) return;
    static constexpr EventType types[] = {EventType::pointer_enter, EventType::pointer_leave, EventType::pointer_move,
                                          EventType::pointer_down, EventType::pointer_up, EventType::pointer_cancel};
    static constexpr PointerButton buttons[] = {PointerButton::left, PointerButton::middle, PointerButton::right,
                                                PointerButton::x1, PointerButton::x2};
    Event &e = Web::now_->push(types[what], time);
    e.pointer = static_cast<std::uint64_t>(id);
    e.kind = static_cast<PointerKind>(kind);
    if (button >= 0 && button < 5 && (what == 3 || what == 4)) e.button = buttons[button];
    e.pos = {x, y};
    e.pressure = pressure;
    e.mods = mods_of(mods);
}
EMSCRIPTEN_KEEPALIVE void finlet_web_wheel(float x, float y, float at_x, float at_y, int mods, double time) {
    if (!Web::now_) return;
    Event &e = Web::now_->push(EventType::wheel, time);
    e.delta = {x, y};
    e.pos = {at_x, at_y};
    e.mods = mods_of(mods);
    e.precise = x != std::round(x) || y != std::round(y);
}
EMSCRIPTEN_KEEPALIVE void finlet_web_key(int down, const char *code, int point, int mods, int repeat, double time) {
    if (!Web::now_) return;
    Event &e = Web::now_->push(down ? EventType::key_down : EventType::key_up, time);
    e.key = key_of(code);
    e.codepoint = static_cast<char32_t>(point);
    e.mods = mods_of(mods);
    e.repeat = repeat != 0;
}
EMSCRIPTEN_KEEPALIVE void finlet_web_text(const char *text) {
    if (Web::now_) Web::now_->push(EventType::text, seconds()).text = text;
}
EMSCRIPTEN_KEEPALIVE void finlet_web_composition(const char *text, int cursor, int selected) {
    if (!Web::now_) return;
    Event &e = Web::now_->push(EventType::composition, seconds());
    e.text = text;
    e.cursor = cursor;
    e.selection_length = selected;
}
EMSCRIPTEN_KEEPALIVE void finlet_web_clipboard(const char *text) {
    if (Web::now_) Web::now_->push(EventType::clipboard_text, seconds()).text = text;
}
EMSCRIPTEN_KEEPALIVE void finlet_web_clipboard_image(const char *path) {
    if (!Web::now_) return;
    std::string &file = Web::now_->push(EventType::clipboard_image, seconds()).text;
    std::FILE *f = *path ? std::fopen(path, "rb") : nullptr;
    if (!f) return;
    char some[4096];
    for (std::size_t n; (n = std::fread(some, 1, sizeof some, f)) > 0;) file.append(some, n);
    std::fclose(f);
}
EMSCRIPTEN_KEEPALIVE void finlet_web_browsed(const char *path) {
    if (Web::now_) Web::now_->have_browsed(path);
}
EMSCRIPTEN_KEEPALIVE void finlet_web_files(int what, const char *paths, float x, float y, int mods) {
    if (!Web::now_) return;
    static constexpr EventType types[] = {EventType::files_over, EventType::files_leave, EventType::files_drop};
    Event &e = Web::now_->push(types[what], seconds());
    e.pos = {x, y};
    e.mods = mods_of(mods);
    e.text = paths;
}
EMSCRIPTEN_KEEPALIVE void finlet_web_wake(void) {
    if (Web::now_) Web::now_->wake();
}
EMSCRIPTEN_KEEPALIVE void finlet_web_event(int what) {
    if (!Web::now_) return;
    if (what == 4) {
        context_restored = true;
        Web::now_->wake();
        return;
    }
    static constexpr EventType types[] = {EventType::window_focus, EventType::window_blur, EventType::window_minimize,
                                          EventType::window_restore};
    Web::now_->push(types[what], seconds());
}
}
