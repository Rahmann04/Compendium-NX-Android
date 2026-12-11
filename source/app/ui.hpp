#pragma once
// Shared look: colors, sizes and small view-building helpers.

#include <borealis.hpp>

#include <string>

namespace app::ui {

// P5R palette: signal red is the primary brand color, black carries the surfaces,
// and clean white is reserved for high-contrast text and accents.
inline NVGcolor bg() { return nvgRGB(0x11, 0x11, 0x11); }
inline NVGcolor sidebarBg() { return nvgRGB(0x08, 0x08, 0x08); }
inline NVGcolor panelBg() { return nvgRGB(0x17, 0x17, 0x17); }
inline NVGcolor rowBg() { return nvgRGB(0x20, 0x20, 0x20); }
inline NVGcolor line() { return nvgRGB(0x3a, 0x3a, 0x3a); }
inline NVGcolor text() { return nvgRGB(0xff, 0xff, 0xff); }
inline NVGcolor muted() { return nvgRGB(0xb8, 0xb8, 0xb8); }
inline NVGcolor accent() { return nvgRGB(0xe6, 0x00, 0x12); }
inline NVGcolor accentDim() { return nvgRGB(0x4a, 0x00, 0x08); }
inline NVGcolor paper() { return nvgRGB(0xff, 0xff, 0xff); }
inline NVGcolor paperInk() { return nvgRGB(0x11, 0x11, 0x11); }
inline NVGcolor ok() { return nvgRGB(0x69, 0xc7, 0xa5); }
inline NVGcolor warn() { return nvgRGB(0xf2, 0xc0, 0x70); }
inline NVGcolor warnBg() { return nvgRGB(0x3b, 0x2e, 0x1e); }
inline NVGcolor thumbBg() { return nvgRGB(0x2b, 0x2d, 0x34); }

// Apply the same palette to Borealis' built-in cells, dialogs, buttons and controls.
void applyTheme();

// Barlow Condensed is used for branded headings and UI labels; body descriptions stay regular.
void loadBrandFonts();
brls::Label* brandTitle(const std::string& text, float size, NVGcolor color);
brls::Label* brandLabel(const std::string& text, float size, NVGcolor color);
brls::Label* brandUi(const std::string& text, float size, NVGcolor color);

// Image view whose height follows the decoded image ratio at the available width.
class AspectImage final : public brls::Image {
public:
    void onLayout() override;
};

// Mod cards use the same diagonal angle as the torn-paper divider.
class AngledRow final : public brls::Box {
public:
    AngledRow();
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;
};

// Torn-paper panel whose edge follows the angled divider.
class PaperPanel final : public brls::Box {
public:
    PaperPanel();
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;
};

// Torn-paper divider between the list and detail panes.
class PaperSeam final : public brls::Box {
public:
    PaperSeam();
    ~PaperSeam() override;
    brls::View* hitTest(brls::Point point) override;
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;
private:
    brls::Animatable phase_{0.0f};
    void animate();
};

 // Lightweight looping decoration shared by every page. It never receives focus or touch.
class MenuAtmosphere final : public brls::View {
public:
    explicit MenuAtmosphere(float phaseOffset = 0.0f);
    ~MenuAtmosphere() override;
    brls::View* hitTest(brls::Point point) override;
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;
private:
    brls::Animatable phase_{0.0f};
    float phaseOffset_ = 0.0f;
    void animate();
};

// Short paper-sheet wipe used only as a visual page transition. It never owns focus.
class BackgroundParticles : public brls::View {
public:
    BackgroundParticles();
    ~BackgroundParticles() override;
    brls::View* hitTest(brls::Point point) override;
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;
private:
    brls::Animatable phase_{0.0f};
    void animate();
};

class PaperTransition : public brls::View {
public:
    PaperTransition();
    ~PaperTransition() override;
    void play();
    brls::View* hitTest(brls::Point point) override;
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;

private:
    brls::Animatable progress_{1.0f};
};

// Material Icons code points (rendered through Borealis' icon fallback font).
namespace icon {
inline constexpr const char* home = "\uE88A";      // home
inline constexpr const char* browse = "\uE80B";    // public
inline constexpr const char* search = "\uE8B6";    // search
inline constexpr const char* myMods = "\uE896";    // list
inline constexpr const char* settings = "\uE8B8";  // settings
inline constexpr const char* game = "\uE338";      // sports_esports
inline constexpr const char* check = "\uE86C";     // check_circle
inline constexpr const char* warning = "\uE8B2";   // report_problem (E002 is a button glyph in the Switch font)
inline constexpr const char* pc = "\uE30A";        // computer
inline constexpr const char* heart = "\uE87D";     // favorite
inline constexpr const char* file = "\uE24D";      // insert_drive_file
inline constexpr const char* boxOn = "\uE834";     // check_box
inline constexpr const char* boxOff = "\uE835";    // check_box_outline_blank
inline constexpr const char* radioOn = "\uE837";   // radio_button_checked
inline constexpr const char* radioOff = "\uE836";  // radio_button_unchecked
inline constexpr const char* image = "\uE3F4";     // image
inline constexpr const char* folder = "\uE2C7";    // folder
inline constexpr const char* add = "\uE2C4";       // file_download
inline constexpr const char* remove = "\uE872";  // delete
inline constexpr const char* info = "\uE88E";      // info
inline constexpr const char* arrowUp = "\uE316";   // keyboard_arrow_up
inline constexpr const char* arrowDown = "\uE313"; // keyboard_arrow_down
}  // namespace icon

// Borealis keeps pointing at the focused view after it's deleted, and crashes drawing its
// highlight on the next frame. Before clearing anything that may contain focus, park focus
// on a FocusSink that outlives the cleared views; move it back once the new views exist.
// A sink only accepts focus while parked, so navigation never lands on it.
class FocusSink : public brls::Box {
public:
    FocusSink();
    brls::View* getDefaultFocus() override { return parked_ ? this : nullptr; }
    void onFocusLost() override;
    void park();

private:
    bool parked_ = false;
};

bool focusInside(brls::View* container);
bool focusParked();  // focus is on some FocusSink, waiting for content
// Park focus on `sink` if it is currently inside `container`.
void parkFocusIfInside(brls::View* container, FocusSink* sink);
// Give focus to `target` if it can take it; returns false otherwise.
bool tryFocus(brls::View* target);

// Thin horizontal bar showing 0..1 progress.
class ProgressBar : public brls::Box {
public:
    explicit ProgressBar(float width);
    void setProgress(float fraction);

private:
    float width_;
    brls::Box* fill_;
};

// A full-pane "please wait" view that holds focus and swallows every button (B and + say
// `pleaseWait`) until it is removed, so nothing else can start while files are changing.
struct BusyBox {
    brls::Box* box;
    brls::Label* status;
    ProgressBar* bar;     // hidden until the first update
    brls::Label* count;   // "3 / 10 files"
    void update(size_t done, size_t total);
};
BusyBox busyBox(const std::string& status, const std::string& hint, const std::string& pleaseWait);

brls::Label* label(const std::string& text, float size, NVGcolor color, bool singleLine = true);
brls::Box* hbox();
brls::Box* vbox();
// Spacer that eats the remaining room in a flex row/column.
brls::View* grow();
// A focusable row with the app's highlight style.
brls::Box* focusRow();

// Touch support: Borealis views only react to taps if they carry a tap recognizer.
// SelectThenAct mirrors the HOME menu; SelectOnly selects without triggering the row action;
// Act runs its action on the first tap. Taps are ignored during install or file jobs.
enum class Tap { SelectThenAct, SelectOnly, Act };
void tappable(brls::View* view, Tap mode = Tap::SelectThenAct);

}  // namespace app::ui
