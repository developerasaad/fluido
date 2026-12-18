// The state of one window: input, theme, layers, widget memory and the
// measurements glass adapts to.

#pragma once

#include <any>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/id.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>

namespace fluido {

struct Paint;  // private draw data, defined in the library

namespace detail {
struct ToastState;
}

/// Where a layer sits in the stack. Later orders draw on top and get input
/// first. Within one order, the layer used or clicked last is on top.
enum class Order {
    /// Behind everything, such as a wallpaper.
    Background,
    /// The app content.
    Content,
    /// Floating bars: toolbars, tab bars and sidebars.
    Bar,
    /// Floating windows.
    Window,
    /// Alerts and sheets, which block everything below.
    Modal,
    /// Menus and other popups.
    Popup,
    /// Toasts.
    Toast,
    /// Tooltips and items being dragged.
    Tooltip,
};

constexpr bool order_before(Order a, Order b) {
    return static_cast<int>(a) < static_cast<int>(b);
}

/// What a widget reacts to.
enum class Sense {
    /// Only hovering. It still blocks the widgets below it.
    Hover,
    /// Clicks, reported when the button is released over the widget.
    Click,
    /// Clicks reported as soon as the button goes down, for controls that
    /// select, such as rows of a sidebar. Like a sidebar on macOS, the
    /// selection does not wait for the release.
    Press,
    /// Clicks and drags.
    Drag,
};

/// The mouse cursor shape. Set `Context::cursor` while drawing a widget.
enum class Cursor {
    /// The arrow.
    Default,
    /// A hand, for things that can be clicked.
    Pointer,
    /// A text cursor.
    Text,
    /// For things that can be dragged.
    Grab,
    /// A horizontal resize arrow.
    ResizeHorizontal,
    /// The widget is disabled.
    NotAllowed,
};

class Ui;

/// What happened to a widget this frame.
struct Response {
    /// The widget's id.
    Id id;
    /// Where the widget is.
    Rect rect;
    /// The pointer is over the widget and nothing else is being dragged.
    bool hovered = false;
    /// The pointer is down and the press started on this widget.
    bool held = false;
    /// The press started on this widget this frame.
    bool pressed = false;
    /// A press that started on this widget ended this frame.
    bool released = false;
    /// The widget was clicked, with the pointer, the keyboard or a screen
    /// reader.
    bool clicked = false;
    /// The press this frame is the second of a double click.
    bool double_clicked = false;
    /// The secondary button was pressed over the widget.
    bool secondary_clicked = false;
    /// The widget has keyboard focus.
    bool focused = false;
    /// The value the widget edits changed this frame.
    bool changed = false;
    /// How far the pointer moved while held.
    Vec2 delta;
    /// Pointer position, if the pointer is in the window.
    std::optional<Vec2> pointer;

    /// A response where nothing happened.
    static Response idle(const Id& id, const Rect& rect, const std::optional<Vec2>& pointer);

    /// Returns `clicked`.
    bool clicked_() const { return clicked; }
    /// Returns `changed`.
    bool changed_() const { return changed; }
    /// Returns `hovered`.
    bool hovered_() const { return hovered; }

    /// Show a tooltip while hovered.
    void on_hover_text(Ui& ui, std::string_view text) const;

};

/// How a glass element should look over what is behind it. Returned by
/// `Context::backdrop` and `Context::prepare_glass`.
struct Backdrop {
    /// 0 for light glass with dark labels, 1 for dark glass with light labels.
    float darkness = 0.0f;
    /// Extra shadow over busy content, from 0 to 1.
    float shadow_boost = 0.0f;

    /// Returns the surface for content drawn on this glass.
    Surface surface() const { return Surface::glass(darkness); }
};

/// A request from the UI to the window host, handled after the frame.
struct HostCommand {
    enum class Kind {
        /// Put text on the clipboard.
        Copy,
        /// Open a web address in the default browser.
        OpenUrl,
        /// Close the window and end `run`.
        Close,
        /// Hide the window. The app keeps running and can show it again.
        Hide,
        /// Show the window and bring it to the front.
        Show,
    };

    Kind kind = Kind::Copy;
    std::string text;  // for Copy and OpenUrl

    static HostCommand copy(std::string text) {
        return HostCommand{Kind::Copy, std::move(text)};
    }
    static HostCommand open_url(std::string url) {
        return HostCommand{Kind::OpenUrl, std::move(url)};
    }
    static HostCommand close() { return HostCommand{Kind::Close, {}}; }
    static HostCommand hide() { return HostCommand{Kind::Hide, {}}; }
    static HostCommand show() { return HostCommand{Kind::Show, {}}; }
};

/// Wakes the window from another thread, for example when a download
/// finishes. Get one from `Context::waker`. Copying is cheap.
class Waker {
  public:
    Waker() = default;
    explicit Waker(std::shared_ptr<std::function<void()>> wake)
        : wake_(std::move(wake)) {}

    /// Asks the window for a new frame. Safe to call from any thread.
    void wake() const {
        if (wake_) (*wake_)();
    }

    explicit operator bool() const { return wake_ != nullptr; }

  private:
    std::shared_ptr<std::function<void()>> wake_;
};

/// (Internal) an image upload queued for the renderer.
struct ImageUpload {
    ImageId id;
    std::uint32_t w;
    std::uint32_t h;
    std::vector<std::uint8_t> rgba;
};

/// GPU time per frame above which `Quality::Auto` steps down.
inline constexpr float AUTO_BUDGET_MS = 14.0f;

/// How far the renderer may simplify glass to keep up with the display.
/// Set it with `Context::quality`. The step in effect is in
/// `FrameStats::quality`.
enum class Quality {
    /// Full quality, a step lower while large frames take longer than
    /// `Quality::AUTO_BUDGET_MS` on the GPU, and back up once there is room
    /// again. The default for windows. It needs a GPU that can time frames;
    /// elsewhere it stays at full quality.
    Auto,
    /// Always full quality. `Headless` starts with it, so renders are the
    /// same on every machine.
    Full,
    /// Glass casts no shadow, so it covers only its own body. This saves
    /// the most: glass costs by the pixels it covers.
    Reduced,
    /// The least work: no shadow, no rainbow edges, no light spilled onto
    /// edges, and blur read with plain filtering.
    Low,
};

/// What the renderer did in the last frame.
struct FrameStats {
    /// Render passes. Glass needs a pass to read what is below it.
    std::uint32_t passes = 0;
    /// Pixels copied for glass to read, in total.
    std::uint64_t captured_px = 0;
    /// Shapes, glyphs and images drawn.
    std::uint32_t shapes = 0;
    /// Glass elements drawn.
    std::uint32_t glasses = 0;
    /// GPU time in milliseconds, smoothed. `std::nullopt` where the GPU
    /// cannot measure time, such as some virtual machines.
    std::optional<float> gpu_ms;
    /// GPU time of the last measured frame, not smoothed.
    std::optional<float> gpu_ms_last;
    /// Pixels drawn again. Only the part of the window that changed is drawn.
    std::uint64_t redrawn_px = 0;
    /// The quality step the frame was drawn with: Full, Reduced or Low.
    Quality quality = Quality::Full;
};

/// The state of one window. Every widget reads and writes it.
///
/// `App::update` gets it each frame. Most code reaches it through
/// `Ui::ctx`.
class Context {
  public:
    /// Input of the current frame.
    Input input;
    /// Appearance and accessibility settings.
    Theme theme;
    /// Text layout and fonts.
    TextEngine text;
    /// Seconds since the app started.
    double time = 0.0;
    /// Seconds since the last frame, at most 1/24 so an idle gap does not
    /// turn into one big animation step.
    float dt = 0.0f;
    /// Number of the current frame.
    std::uint64_t frame = 0;
    /// The window, in points. Its top left corner is `(0, 0)`.
    Rect screen;
    /// Physical pixels per point, from the display scale.
    float pixels_per_point = 1.0f;
    /// Color behind everything.
    Color clear_color = Color::gray(0.85f);
    /// How far glass may be simplified to keep up with the display. Windows
    /// start with `Quality::Auto`, which steps down only on a GPU that
    /// cannot keep up.
    Quality quality = Quality::Auto;
    /// Mouse cursor for this frame. Widgets set it while hovered.
    Cursor cursor = Cursor::Default;
    /// Requests to the window host, handled after the frame.
    std::vector<HostCommand> host_commands;
    /// Caret of the focused text field, where an input method shows its
    /// candidates. The field sets it every frame it has focus.
    std::optional<Rect> ime_area;

    Context();
    ~Context();
    Context(Context&&) noexcept;
    Context& operator=(Context&&) noexcept;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    // ----- frame -----

    /// Starts a frame of `size` points at `pixels_per_point`, `time`
    /// seconds after the start, with the input `events`. The window host
    /// and `Headless` call it for you.
    void begin_frame(const Vec2& size, float ppp, double time, const std::vector<Event>& events);

    /// Ends the frame and builds the draw list. The window host and
    /// `Headless` call it for you.
    void end_frame();

    /// Asks for another frame as soon as possible. Call it every frame
    /// while something animates. An idle window draws nothing.
    void request_repaint();
    /// Returns `true` if another frame was asked for.
    bool wants_repaint() const;
    /// Asks for a frame once `delay` has passed, such as the next blink of
    /// a caret or the next reading of a meter. The window sleeps until
    /// then. The earliest request of a frame wins.
    void request_repaint_after(std::chrono::duration<double> delay);
    /// Returns when a frame was asked for with `request_repaint_after`, in
    /// seconds since the start like `time`.
    std::optional<double> repaint_deadline() const;
    /// Returns a `Waker` that asks for a frame from another thread, or an
    /// empty one without a window, as in `Headless`.
    Waker waker() const;
    /// (Internal) installs the wake callback of the host.
    void set_waker(Waker waker);
    /// Keeps the state of widgets that are not drawn for at least `keep`.
    /// State is dropped only when both this time and 1200 frames have
    /// passed since it was last used. The default is five minutes.
    void set_retention(std::chrono::duration<double> keep);
    /// Tells the host that sizes used for layout this frame were guesses.
    /// The frame runs again before it is shown.
    void request_relayout();

    /// Runs `f` without showing anything it draws. Layout, text shaping,
    /// animations and widget state work as usual, but nothing is painted,
    /// nothing reacts to the pointer, and nothing takes focus or appears to
    /// screen readers. Use it to prepare a page before it is shown, so its
    /// first frame is as fast as the ones after it.
    template <typename F>
    auto hidden(F&& f) {
        const auto saved = enter_hidden();
        if constexpr (std::is_void_v<std::invoke_result_t<F, Context&>>) {
            f(*this);
            leave_hidden(saved);
        } else {
            auto out = f(*this);
            leave_hidden(saved);
            return out;
        }
    }
    /// (Internal) hidden state save/restore.
    std::tuple<bool, bool, std::optional<double>> enter_hidden();
    void leave_hidden(const std::tuple<bool, bool, std::optional<double>>& saved);
    /// Returns `true` inside `hidden`.
    bool is_hidden() const;
    /// Returns `true` if the frame should run again before it is shown.
    bool wants_relayout() const;

    /// Sets the tilt of the device in radians. It turns the highlights on
    /// glass.
    void set_tilt(const Vec2& tilt);
    /// Adds to the movement that briefly turns the highlights while
    /// scrolling.
    void add_scroll_energy(float v);

    // ----- memory -----

    /// Returns a copy of the state stored for `id`, or the default if there
    /// is none.
    template <typename T>
        requires std::is_copy_constructible_v<T> && std::is_default_constructible_v<T>
    T get(const Id& id) {
        return try_get<T>(id).value_or(T{});
    }

    /// Returns a copy of the state stored for `id`, if there is any.
    template <typename T>
        requires std::is_copy_constructible_v<T>
    std::optional<T> try_get(const Id& id) {
        const auto it = states_.find(state_key(id, typeid(T)));
        if (it == states_.end()) {
            return std::nullopt;
        }
        it->second.used_frame = frame;
        it->second.used_time = time;
        if (const T* value = std::any_cast<T>(&it->second.value)) {
            return *value;
        }
        return std::nullopt;
    }

    /// Moves the state out, leaving nothing stored. Cheaper than `get` for
    /// large state. Put it back with `set`.
    template <typename T>
        requires std::is_default_constructible_v<T> && std::is_move_constructible_v<T>
    T take(const Id& id) {
        const auto it = states_.find(state_key(id, typeid(T)));
        if (it == states_.end()) {
            return T{};
        }
        T out = std::move(std::any_cast<T&>(it->second.value));
        states_.erase(it);
        return out;
    }

    /// Stores state for `id`. State that is not used for a while is
    /// dropped, see `set_retention`.
    template <typename T>
        requires std::is_copy_constructible_v<T>
    void set(const Id& id, T value) {
        const auto key = state_key(id, typeid(T));
        const auto [it, inserted] = states_.try_emplace(key);
        if (!inserted) {
            // Overwrite in place when the type matches, so state kept from
            // frame to frame costs no allocation.
            if (T* existing = std::any_cast<T>(&it->second.value)) {
                *existing = value;
            } else {
                it->second.value = std::any(std::move(value));
            }
        } else {
            it->second.value = std::any(std::move(value));
        }
        it->second.used_frame = frame;
        it->second.used_time = time;
    }

    /// Moves a value stored under `id` towards `target` on a spring and
    /// returns it. Keeps asking for frames until it arrives.
    float animate(const Id& id, float target, const Tuning& tuning);
    /// Like `animate`, towards 1 when `on` and 0 when off.
    float animate_bool(const Id& id, bool on, const Tuning& tuning);
    /// Like `animate`, for a point. Returns the spring, so you can read its
    /// velocity too.
    Spring2d animate_vec2(const Id& id, const Vec2& target, const Tuning& tuning);

    /// Returns `tuning` as it should be used: unchanged, or short and
    /// without overshoot when `Theme::reduce_motion` is on.
    Tuning tuning(const Tuning& t) const;

    // ----- layers -----

    /// Returns the index of the layer `id`, created on first use. Layers
    /// draw in `Order`, and within an order the one used or clicked last is
    /// on top.
    std::size_t layer(const Id& id, Order order);

    /// Returns a painter for `layer` that clips to `clip`.
    Painter painter(std::size_t layer, const Rect& clip);

    /// Returns a painter for the whole window, behind all widgets.
    Painter background();

    // ----- input -----

    /// Registers `rect` on `layer` for input and returns what happened to
    /// it. Parts outside `clip` do not react. Only the topmost widget under
    /// the pointer is hovered.
    Response interact(const Id& id, const Rect& rect, const Rect& clip, std::size_t layer, Sense sense);

    /// Lets `id` take keyboard focus with Tab. Call it every frame the
    /// widget is visible.
    void focusable(const Id& id);
    /// Gives keyboard focus to `id`, or takes it away with an empty
    /// optional.
    void set_focus(std::optional<Id> id);
    /// Returns `true` if `id` has focus from the keyboard, which is when
    /// the focus ring shows.
    bool shows_focus(const Id& id) const;
    void move_focus(int dir);

    /// Registers a scroll area and returns the wheel movement it receives,
    /// on both axes. `rect` is taken as given, without a clip. Inside a
    /// clipped region use `Ui::scroll_wheel`, which cuts it to the clip.
    Vec2 scroll_area(const Id& id, const Rect& rect, std::size_t layer);
    /// Registers a scroll area that scrolls on the given axes and returns
    /// the wheel movement it receives. Movement on the other axis goes to
    /// the scroll area around it, so a horizontal row inside a page leaves
    /// vertical scrolling to the page.
    Vec2 scroll_area_axes(const Id& id, const Rect& rect, std::size_t layer, bool x, bool y);

    /// Returns `true` while `id` is being pressed or dragged.
    bool is_active(const Id& id) const;
    /// Makes `id` the target of the current press or drag.
    void grab(const Id& id);
    /// Returns `true` while any widget is being pressed or dragged.
    bool any_active() const;

    // ----- glass -----

    /// Returns how the glass element `id` should look over what is behind
    /// it. With `adaptive` set, small elements switch between light and
    /// dark with the backdrop. Large surfaces keep the theme appearance.
    Backdrop backdrop(const Id& id, bool adaptive);
    /// (Internal) feed measurements from the renderer. Returns true when a
    /// redraw would look different.
    bool apply_stats(const std::vector<std::tuple<std::uint64_t, float, float>>& stats);
    /// Adapts `glass` to what is behind it and has the backdrop measured
    /// for the next frame. Call it before painting glass you build
    /// yourself.
    Backdrop prepare_glass(const Id& id, Glass& glass, bool adaptive);

    // ----- accessibility -----

    /// Turns collecting the accessibility tree on or off. The window host
    /// turns it on when a screen reader asks for the tree.
    void set_accessibility(bool on);
    /// Returns `true` while the accessibility tree is collected.
    bool accessibility() const;

    /// Describes an element for screen readers. Returns `nullptr` while
    /// none is listening, so building labels costs nothing then.
    /// `Ui::access` fills in the layer for you.
    Node* access_node(const Id& id, Role role, const Rect& rect, std::size_t layer);

    /// Labels the node `id` described this frame, for widgets without text
    /// of their own, such as sliders.
    void access_label(const Id& id, std::string label);
    /// Labels every node described since `from` (an index into
    /// `access_nodes`) that has no label yet. Settings rows use it to name
    /// the switch or slider at their end.
    void access_label_since(std::size_t from, std::string_view label);
    /// Returns the nodes described so far this frame.
    const std::vector<Node>& access_nodes() const;
    /// Builds the whole tree of the last finished frame, the input of the
    /// native adapters. `title` is the label of the root node.
    AccessTree access_update(std::string_view title) const;
    /// Returns `true` if a screen reader asked for `action` on `id` this
    /// frame.
    bool access_requested(const Id& id, const Action& action) const;
    /// Returns the text a screen reader wants to put into the field `id`.
    std::optional<std::string> take_access_text(const Id& id);
    /// Returns the value a screen reader wants to give the slider or
    /// stepper `id`.
    std::optional<double> take_access_number(const Id& id);
    void access_request(const Id& id, const Action& action);

    // ----- morphing between views -----

    /// Moves an element from the view that showed it before to the view
    /// that shows it now, such as a cover that grows from a grid into a
    /// detail page.
    ///
    /// Call it every frame the element is drawn, with the same `key` from
    /// every view, the `view` that draws it, and where that view puts it.
    /// Draw the element at the returned rectangle. While the view stays the
    /// same, the result is `rect`. When the view changes, it travels from
    /// the old place to `rect` on a spring. An element that was not drawn
    /// for 20 seconds starts over where it is.
    Rect morph(const Id& key, const Id& view, const Rect& rect);
    /// Returns `true` while the element `key` travels between views.
    bool is_morphing(const Id& key) const;

    // ----- drag and drop -----

    /// Picks up `payload`. `Ui::drag_source` calls it for you.
    void start_drag(const Id& source, std::any payload, const Vec2& grab, const Vec2& size);
    /// Returns the id of the widget being dragged.
    std::optional<Id> dragged_id() const;
    /// Returns the payload being dragged, if it has type `P`.
    template <typename P>
        requires std::is_copy_constructible_v<P>
    std::optional<P> dragged() const {
        if (!drag_ || drag_->payload.type() != typeid(P)) {
            return std::nullopt;
        }
        return std::any_cast<P>(drag_->payload);
    }
    /// Returns where the dragged item is drawn: at the pointer, keeping the
    /// offset where it was grabbed.
    std::optional<Rect> drag_rect() const;
    /// Returns `true` while a payload of type `P` is dragged over `rect`.
    template <typename P>
    bool drag_over(const Rect& rect) const {
        if (hidden_ != 0 || !drag_ || drag_->payload.type() != typeid(P)) {
            return false;
        }
        return input.pointer && rect.contains(*input.pointer);
    }
    /// Returns the payload when it is released over `rect`. Only the first
    /// caller gets it.
    template <typename P>
        requires std::is_move_constructible_v<P>
    std::optional<P> take_drop(const Rect& rect) {
        if (!input.released || !drag_over<P>(rect)) {
            return std::nullopt;
        }
        std::any payload = std::move(drag_->payload);
        drag_.reset();
        request_repaint();
        return std::any_cast<P>(std::move(payload));
    }

    // ----- misc -----

    /// Adds an image of `width` by `height` pixels in RGBA order, 8 bits
    /// per channel, and returns its id. Draw it with `Ui::image` or
    /// `Painter::image`.
    ImageId add_image(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t> rgba);
    /// Frees an image added with `add_image`. Drawing it afterwards shows
    /// nothing.
    void remove_image(ImageId id);

    /// Hides the window. The app keeps running; `show_window` brings it
    /// back.
    void hide_window();
    /// Shows the window and brings it to the front.
    void show_window();

    /// Puts `text` on the clipboard.
    void copy_text(std::string text);

    /// Returns the size of `text` in one line at `size` points.
    Vec2 measure(std::string_view text, float size, Weight weight);

    /// Shows a short message at the top of the window for a few seconds.
    void toast(std::optional<Icon> icon, std::string text);

    /// Returns `true` if the popup `id` is open.
    bool popup_open(const Id& id) const;
    /// Opens or closes the popup `id`.
    void set_popup(const Id& id, bool open);
    /// Opens the popup `id` if it is closed, and closes it if it is open.
    void toggle_popup(const Id& id);

    /// Returns `true` if the pointer was pressed this frame outside `rect`.
    bool pressed_outside(const Rect& rect) const;

    /// Returns the pointer position, or `fallback` while the pointer is
    /// outside the window.
    Vec2 pointer_or(const Vec2& fallback) const;

    // ----- internal state used across the library -----

    Paint& paint() { return *paint_owned_; }
    std::vector<ImageUpload>& uploads() { return uploads_; }
    std::vector<ImageId>& removed_images() { return removed_images_; }
    std::optional<Id> active() const { return active_; }
    void set_active(const std::optional<Id>& id) { active_ = id; }
    std::optional<Id> focus() const { return focus_; }
    std::optional<Id> hovered() const { return hovered_; }
    std::uint32_t hidden_depth() const { return hidden_; }
    const std::vector<std::size_t>& drawn_layers() const { return drawn_; }
    std::vector<detail::ToastState> take_toasts();
    void put_toasts(std::vector<detail::ToastState> toasts);
    /// The focus target a keyboard or screen-reader navigation revealed.
    std::optional<std::pair<Id, std::uint8_t>> reveal;
    /// Where the revealed widget was drawn this frame.
    std::optional<Rect> reveal_rect;

  private:
    struct StateSlot {
        std::any value;
        std::uint64_t used_frame = 0;
        double used_time = 0.0;
    };
    struct StateKey {
        std::uint64_t id;
        std::type_index type;
        bool operator==(const StateKey& o) const { return id == o.id && type == o.type; }
    };
    struct StateKeyHash {
        std::size_t operator()(const StateKey& k) const {
            return std::hash<std::uint64_t>{}(k.id) * 31 + k.type.hash_code();
        }
    };
    static StateKey state_key(const Id& id, std::type_index type) {
        return StateKey{id.value, std::move(type)};
    }

    struct Hit {
        Id id;
        Rect rect;
        std::size_t layer;
        Sense sense;
        /// Axes a scroll area takes wheel input for: bit 0 x, bit 1 y.
        std::uint8_t scroll;
    };

    struct Layer {
        Id id;
        Order order;
        std::uint64_t z;
        std::uint64_t used;
    };

    /// What is behind a glass element, smoothed.
    struct Adapt {
        float mean = 0.0f;
        float dev = 0.0f;
        bool known = false;
        bool is_dark = false;
        Spring dark;
        Spring boost;
        std::uint64_t used = 0;
        double used_time = 0.0;

        bool frame_young(std::uint64_t f) const { return used + 4 >= f; }
    };

    /// An element shown by one view after another. See `morph`.
    struct Morph {
        Id view;
        SpringRect shape;
        /// Where the view put the element in the last frame.
        Rect target;
        bool moving = false;
        std::uint64_t seen = 0;
    };

    struct Drag {
        Id source;
        std::any payload;
        /// Pointer position inside the item when it was picked up.
        Vec2 grab;
        Vec2 size;
    };

    std::unique_ptr<Paint> paint_owned_;
    std::unordered_map<StateKey, StateSlot, StateKeyHash> states_;
    double retention_ = 300.0;
    std::uint32_t hidden_ = 0;
    std::optional<double> repaint_at_;
    Waker waker_;
    std::vector<Layer> layers_;
    std::uint64_t z_top_ = 0;
    std::vector<Hit> hits_;
    std::vector<Hit> prev_hits_;
    std::optional<Id> hovered_;
    std::optional<Id> scroll_target_[2];
    std::optional<Id> active_;
    std::optional<Id> focus_;
    bool focus_by_key_ = false;
    std::vector<Id> focus_list_;
    bool focus_seen_ = false;
    std::unordered_map<std::uint64_t, Adapt> adapt_;
    bool repaint_ = false;
    bool relayout_ = false;
    Spring light_;
    Vec2 tilt_;
    float scroll_energy_ = 0.0f;
    std::vector<detail::ToastState> toasts_;
    std::unordered_map<std::uint64_t, bool> open_popups_;
    struct Access {
        bool on = false;
        std::vector<Node> nodes;
        std::vector<std::pair<Id, Action>> requests;
    };
    Access access_;
    std::vector<std::size_t> drawn_;
    std::optional<Drag> drag_;
    std::unordered_map<std::uint64_t, Morph> morphs_;
    std::uint32_t next_image_ = 1;
    std::vector<ImageUpload> uploads_;
    std::vector<ImageId> removed_images_;
};

}  // namespace fluido
