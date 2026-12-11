#include "ui.hpp"

#include "app_state.hpp"

#include <algorithm>
#include <cmath>

#include <string>

namespace app::ui {

void AspectImage::onLayout() {
    brls::Image::onLayout();
    const float imageWidth = getOriginalImageWidth();
    const float imageHeight = getOriginalImageHeight();
    const float viewWidth = getWidth();
    if (imageWidth <= 0.0f || imageHeight <= 0.0f || viewWidth <= 0.0f) return;

    const float naturalHeight = viewWidth * imageHeight / imageWidth;
    if (std::fabs(getHeight() - naturalHeight) > 0.5f)
        setHeight(naturalHeight);
}

BackgroundParticles::BackgroundParticles() {
    setFocusable(false); setHideHighlight(true);
    setPositionType(brls::PositionType::ABSOLUTE);
    setPositionLeft(0); setPositionTop(0);
    setWidthPercentage(100); setHeightPercentage(100);
    animate();
}
BackgroundParticles::~BackgroundParticles() { phase_.stop(); }
brls::View* BackgroundParticles::hitTest(brls::Point) { return nullptr; }
void BackgroundParticles::animate() {
    if (phase_.isRunning()) phase_.stop();
    phase_.reset(0.0f);
    phase_.addStep(1.0f, 18000, brls::EasingFunction::quadraticInOut);
    phase_.setTickCallback([this] { if (hasParent()) getParent()->invalidate(); });
    phase_.setEndCallback([this](bool finished) { if (finished && hasParent()) animate(); });
    phase_.start();
}
void BackgroundParticles::draw(NVGcontext* vg, float x, float y, float width, float height,
                               brls::Style, brls::FrameContext*) {
    if (width <= 0 || height <= 0) return;
    // Larger, softly glowing specks remain visible on phone-sized screens without
    // turning the background into visual noise.
    static constexpr float p[][3] = {
        {0.04f,0.13f,2.4f},{0.12f,0.31f,3.0f},{0.19f,0.08f,2.2f},{0.25f,0.72f,2.7f},
        {0.32f,0.19f,3.6f},{0.39f,0.88f,2.3f},{0.46f,0.42f,3.1f},{0.53f,0.12f,2.2f},
        {0.59f,0.77f,3.5f},{0.66f,0.29f,2.4f},{0.72f,0.91f,2.8f},{0.79f,0.17f,3.3f},
        {0.86f,0.59f,2.3f},{0.93f,0.34f,3.6f},{0.08f,0.86f,2.9f},{0.17f,0.53f,2.3f},
        {0.28f,0.94f,3.1f},{0.36f,0.56f,2.4f},{0.48f,0.96f,2.8f},{0.57f,0.57f,3.6f},
        {0.69f,0.04f,2.2f},{0.76f,0.48f,3.1f},{0.88f,0.83f,2.6f},{0.97f,0.08f,3.2f}
    };
    const float t=phase_.getValue();
    nvgSave(vg);
    for (size_t i=0;i<sizeof(p)/sizeof(p[0]);++i) {
        const float px=std::fmod(p[i][0]+t*0.018f,1.0f);
        const float py=p[i][1]+std::sin(t*6.2831853f+float(i)*1.37f)*0.006f;
        const float tw=0.35f+0.65f*(0.5f+0.5f*std::sin(t*12.56637f+float(i)*2.11f));
        const auto a=static_cast<unsigned char>(58.0f*tw);
        const float sx=x+px*width, sy=y+py*height;
        nvgBeginPath(vg); nvgCircle(vg,sx,sy,p[i][2]);
        nvgFillColor(vg,nvgRGBA(255,255,255,a)); nvgFill(vg);
        if (i%4==0) {
            nvgBeginPath(vg); nvgMoveTo(vg,sx-5,sy); nvgLineTo(vg,sx+5,sy);
            nvgMoveTo(vg,sx,sy-5); nvgLineTo(vg,sx,sy+5);
            nvgStrokeColor(vg,nvgRGBA(255,255,255,static_cast<unsigned char>(a*0.75f)));
            nvgStrokeWidth(vg,1.1f); nvgStroke(vg);
        }
    }
    nvgRestore(vg);
}

MenuAtmosphere::MenuAtmosphere(float phaseOffset) : phaseOffset_(phaseOffset) {
    setFocusable(false);
    setHideHighlight(true);
    setPositionType(brls::PositionType::ABSOLUTE);
    setPositionLeft(0);
    setPositionTop(0);
    setWidthPercentage(100);
    setHeightPercentage(100);
    animate();
}

MenuAtmosphere::~MenuAtmosphere() { phase_.stop(); }

brls::View* MenuAtmosphere::hitTest(brls::Point) { return nullptr; }

void MenuAtmosphere::animate() {
    if (phase_.isRunning()) phase_.stop();
    phase_.reset(0.0f);
    phase_.addStep(1.0f, 16000, brls::EasingFunction::quadraticInOut);
    phase_.setTickCallback([this] { if (hasParent()) getParent()->invalidate(); });
    phase_.setEndCallback([this](bool finished) { if (finished && hasParent()) animate(); });
    phase_.start();
}

void MenuAtmosphere::draw(NVGcontext* vg, float x, float y, float width, float height,
                          brls::Style, brls::FrameContext*) {
    if (width <= 0.0f || height <= 0.0f) return;
    const float phase = std::fmod(phase_.getValue() + phaseOffset_, 1.0f);
    nvgSave(vg);

    // Long paper-cut streaks travel visibly from the top edge to the bottom.
    // Their length scales with the page so the motion remains readable on phones and tablets.
    for (int i = 0; i < 2; ++i) {
        const float progress = std::fmod(phase + i * 0.53f, 1.0f);
        const float py = y + (progress * 1.34f - 0.17f) * height;
        const float px = x + width * (i == 0 ? 0.18f : 0.78f);
        const float streak = std::clamp(height * 0.14f, 72.0f, 190.0f);
        nvgBeginPath(vg);
        nvgMoveTo(vg, px - 16.0f, py);
        nvgLineTo(vg, px + 24.0f, py + streak);
        nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 82));
        nvgStrokeWidth(vg, 2.0f);
        nvgStroke(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, px - 7.0f, py + 7.0f);
        nvgLineTo(vg, px + 15.0f, py + streak * 0.82f);
        nvgStrokeColor(vg, nvgRGBA(230, 0, 18, 112));
        nvgStrokeWidth(vg, 3.0f);
        nvgStroke(vg);
    }

    // A small set of drifting specks and corner cuts adds motion without visual noise.
    static constexpr float specks[][3] = {
        {0.08f,0.22f,2.0f},{0.27f,0.68f,1.5f},{0.43f,0.16f,1.8f},
        {0.61f,0.82f,2.0f},{0.76f,0.35f,1.5f},{0.91f,0.61f,1.8f}
    };
    for (size_t i = 0; i < sizeof(specks) / sizeof(specks[0]); ++i) {
        const float drift = std::fmod(phase * 0.035f + specks[i][1] + phaseOffset_, 1.0f);
        const float pulse = 0.5f + 0.5f * std::sin((phase * 6.2831853f) + float(i) * 1.7f);
        const float sx = x + specks[i][0] * width;
        const float sy = y + drift * height;
        const auto alpha = static_cast<unsigned char>(26.0f + pulse * 34.0f);
        nvgBeginPath(vg);
        nvgCircle(vg, sx, sy, specks[i][2]);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, alpha));
        nvgFill(vg);
    }

    // Small red paper-corner marks breathe very subtly at opposite corners.
    const float breathe = 0.45f + 0.55f * std::sin(phase * 6.2831853f);
    const auto markAlpha = static_cast<unsigned char>(18.0f + breathe * 24.0f);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + 18.0f, y + height - 30.0f);
    nvgLineTo(vg, x + 38.0f, y + height - 30.0f);
    nvgLineTo(vg, x + 18.0f, y + height - 10.0f);
    nvgClosePath(vg);
    nvgFillColor(vg, nvgRGBA(230, 0, 18, markAlpha));
    nvgFill(vg);
    nvgRestore(vg);
}

PaperTransition::PaperTransition() {
    setFocusable(false);
    setHideHighlight(true);
    setPositionType(brls::PositionType::ABSOLUTE);
    setPositionLeft(0);
    setPositionTop(0);
    setWidthPercentage(100);
    setHeightPercentage(100);
    setVisibility(brls::Visibility::GONE);
}

PaperTransition::~PaperTransition() {
    progress_.stop();
}

void PaperTransition::play() {
    if (progress_.isRunning()) progress_.stop();
    progress_.reset(0.0f);
    progress_.addStep(1.0f, 520, brls::EasingFunction::quadraticInOut);
    progress_.setTickCallback([this] {
        if (hasParent()) getParent()->invalidate();
    });
    progress_.setEndCallback([this](bool finished) {
        if (finished) setVisibility(brls::Visibility::GONE);
    });
    setVisibility(brls::Visibility::VISIBLE);
    progress_.start();
}

brls::View* PaperTransition::hitTest(brls::Point) {
    // The overlay is decorative; touches must continue to reach the page underneath it.
    return nullptr;
}

void PaperTransition::draw(NVGcontext* vg, float x, float y, float width, float height,
                           brls::Style, brls::FrameContext*) {
    const float progress = std::clamp(progress_.getValue(), 0.0f, 1.0f);
    if (progress >= 1.0f || width <= 0.0f || height <= 0.0f) return;

    const float topEdge = width * (1.08f - 1.42f * progress);
    const float bottomEdge = topEdge - width * 0.09f;

    nvgSave(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x, y);
    nvgLineTo(vg, x + topEdge, y);
    for (int i = 1; i <= 12; ++i) {
        const float t = static_cast<float>(i) / 12.0f;
        const float edge = topEdge + (bottomEdge - topEdge) * t + ((i % 2) ? 3.0f : -3.0f);
        nvgLineTo(vg, x + edge, y + height * t);
    }
    nvgLineTo(vg, x, y + height);
    nvgClosePath(vg);
    nvgFillColor(vg, accent());
    nvgFill(vg);

    // Deep burgundy shadow and white cutline sharpen the diagonal transition.
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + topEdge, y);
    nvgLineTo(vg, x + bottomEdge, y + height);
    nvgStrokeColor(vg, sidebarBg());
    nvgStrokeWidth(vg, 13.0f);
    nvgStroke(vg);

    nvgBeginPath(vg);
    nvgMoveTo(vg, x + topEdge - 3.0f, y);
    nvgLineTo(vg, x + bottomEdge - 3.0f, y + height);
    nvgStrokeColor(vg, paper());
    nvgStrokeWidth(vg, 3.0f);
    nvgStroke(vg);
    nvgRestore(vg);
}


namespace {
int g_brandTitleFont = -1;
int g_brandLabelFont = -1;
int g_brandUiFont = -1;
int g_brandBodyFont = -1;

int loadBrandFont(const char* name, const char* file) {
    const std::string path = std::string("./resources/fonts/") + file;
    if (!brls::Application::loadFontFromFile(name, path)) return -1;
    const int font = brls::Application::getFont(name);
    auto* vg = brls::Application::getNVGContext();
    for (const auto& fallback : {brls::FONT_REGULAR, brls::FONT_SWITCH_ICONS,
                                 brls::FONT_MATERIAL_ICONS, brls::FONT_KOREAN_REGULAR,
                                 brls::FONT_CHINESE_SIMPLIFIED}) {
        const int fallbackFont = brls::Application::getFont(fallback);
        if (fallbackFont >= 0 && fallbackFont != font)
            nvgAddFallbackFontId(vg, font, fallbackFont);
    }
    return font;
}

int loadDefaultBodyFont() {
    const std::string path = "./resources/fonts/Oswald-Regular.ttf";
    if (!brls::Application::loadFontFromFile(brls::FONT_REGULAR, path))
        return brls::Application::getDefaultFont();

    const int font = brls::Application::getFont(brls::FONT_REGULAR);
    auto* vg = brls::Application::getNVGContext();
    for (const auto& fallback : {brls::FONT_SWITCH_ICONS, brls::FONT_MATERIAL_ICONS,
                                 brls::FONT_KOREAN_REGULAR, brls::FONT_CHINESE_SIMPLIFIED}) {
        const int fallbackFont = brls::Application::getFont(fallback);
        if (fallbackFont >= 0 && fallbackFont != font)
            nvgAddFallbackFontId(vg, font, fallbackFont);
    }
    return font;
}

class BrandLabel final : public brls::Label {
public:
    BrandLabel(int font, float size, NVGcolor color) {
        this->font = font >= 0 ? font : brls::Application::getDefaultFont();
        setFontSize(size);
        setTextColor(color);
        setSingleLine(true);
    }
};
}  // namespace

void loadBrandFonts() {
    // Oswald is bundled under SIL OFL 1.1. Use static weights because NanoVG's
    // font stash does not expose variable-font axis selection.
    g_brandTitleFont = loadBrandFont("compendium-oswald-bold", "Oswald-Bold.ttf");
    g_brandLabelFont = loadBrandFont("compendium-oswald-semibold", "Oswald-SemiBold.ttf");
    g_brandUiFont = loadBrandFont("compendium-oswald-medium", "Oswald-Medium.ttf");
    // Replace Borealis' regular face as well, so built-in controls and dialogs use
    // Oswald instead of silently falling back to the original system typeface.
    g_brandBodyFont = loadDefaultBodyFont();
}

brls::Label* brandTitle(const std::string& value, float size, NVGcolor color) {
    auto* label = new BrandLabel(g_brandTitleFont, size, color);
    label->setText(value);
    return label;
}

brls::Label* brandLabel(const std::string& value, float size, NVGcolor color) {
    auto* label = new BrandLabel(g_brandLabelFont, size, color);
    label->setText(value);
    return label;
}

brls::Label* brandUi(const std::string& value, float size, NVGcolor color) {
    auto* label = new BrandLabel(g_brandUiFont, size, color);
    label->setText(value);
    return label;
}


AngledRow::AngledRow() : brls::Box(brls::Axis::ROW) {
    setFocusable(true);
    setBackgroundColor(rowBg());
    setCornerRadius(3);
    setHighlightCornerRadius(4);
    setLineLeft(3);
    setLineColor(line());
    setPadding(10, 14, 10, 14);
    setMarginBottom(8);
}

void AngledRow::draw(NVGcontext* vg, float x, float y, float width, float height,
                     brls::Style style, brls::FrameContext* ctx) {
    brls::Box::draw(vg, x, y, width, height, style, ctx);
    if (width <= 0.0f || height <= 0.0f) return;
    const float lean = std::min(41.1f, height * 0.0605f);
    nvgSave(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + width - lean, y);
    nvgLineTo(vg, x + width, y);
    nvgLineTo(vg, x + width, y + height);
    nvgClosePath(vg);
    nvgFillColor(vg, bg());
    nvgFill(vg);
    nvgRestore(vg);
}

PaperSeam::PaperSeam() : brls::Box(brls::Axis::COLUMN) {
    setFocusable(false);
    setHideHighlight(true);
    setBackgroundColor(nvgRGBA(0, 0, 0, 0));
    setWidth(36);
    setShrink(0);
    animate();
}

PaperSeam::~PaperSeam() { phase_.stop(); }

void PaperSeam::animate() {
    if (phase_.isRunning()) phase_.stop();
    phase_.reset(0.0f);
    phase_.addStep(1.0f, 7200, brls::EasingFunction::linear);
    phase_.setTickCallback([this] { if (hasParent()) getParent()->invalidate(); });
    phase_.setEndCallback([this](bool finished) { if (finished && hasParent()) animate(); });
    phase_.start();
}

void PaperSeam::draw(NVGcontext* vg, float x, float y, float width, float height,
                     brls::Style style, brls::FrameContext* ctx) {
    if (width <= 0.0f || height <= 0.0f) return;
    nvgSave(vg);
    nvgBeginPath(vg);
    if (height >= width) {
        // Use a stronger diagonal so the torn-paper split is clearly visible.
        // The Browse viewport paints a matching edge anchored to its own frame.
        constexpr int segments = 24;
        const float lean = std::min(41.1f, height * 0.0605f);
        nvgMoveTo(vg, x + 2, y);
        for (int i = 1; i <= segments; ++i) {
            const float t = static_cast<float>(i) / segments;
            const float py = y + height * t;
            const float jitter = (i % 3) == 0 ? 2.5f : static_cast<float>(i % 2);
            nvgLineTo(vg, x + 2 + lean * t + jitter, py);
        }
        for (int i = segments; i >= 0; --i) {
            const float t = static_cast<float>(i) / segments;
            const float py = y + height * t;
            const float jitter = (i % 3) == 0 ? 2.5f : static_cast<float>(i % 2);
            nvgLineTo(vg, x + 19 + lean * t - jitter, py);
        }
    } else {
        nvgMoveTo(vg, x, y + 3);
        for (int i = 1; i <= 20; ++i) {
            const float px = x + width * static_cast<float>(i) / 20.0f;
            nvgLineTo(vg, px, y + 2 + ((i % 3) == 0 ? 2 : (i % 2)));
        }
        for (int i = 20; i >= 0; --i) {
            const float px = x + width * static_cast<float>(i) / 20.0f;
            nvgLineTo(vg, px, y + height - 2 - ((i % 3) == 0 ? 2 : (i % 2)));
        }
    }
    nvgClosePath(vg);
    nvgFillColor(vg, paper());
    nvgFill(vg);

    if (height >= width) {
        // A red-and-white paper-fiber glint travels down the divider in a continuous loop.
        const float travel = std::fmod(phase_.getValue(), 1.0f);
        const float glintY = y + travel * (height + 52.0f) - 26.0f;
        if (glintY > y - 18.0f && glintY < y + height + 18.0f) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 5.0f, glintY);
            nvgLineTo(vg, x + width - 5.0f, glintY + 7.0f);
            nvgStrokeColor(vg, nvgRGBA(230, 0, 18, 190));
            nvgStrokeWidth(vg, 2.2f);
            nvgStroke(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 8.0f, glintY - 3.0f);
            nvgLineTo(vg, x + width - 8.0f, glintY + 4.0f);
            nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 190));
            nvgStrokeWidth(vg, 1.0f);
            nvgStroke(vg);
        }
        for (float py = y + 34; py < y + height - 18; py += 118) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 3, py);
            nvgLineTo(vg, x + width - 3, py + 5);
            nvgStrokeColor(vg, accentDim());
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
        }
    } else {
        for (float px = x + 70; px < x + width - 30; px += 190) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, px, y + 3);
            nvgLineTo(vg, px + 7, y + height - 3);
            nvgStrokeColor(vg, accentDim());
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
        }
    }
    nvgBeginPath(vg);
    nvgMoveTo(vg, height >= width ? x + width - 2 : x, height >= width ? y : y + height - 2);
    nvgLineTo(vg, height >= width ? x + width - 2 : x + width, height >= width ? y + height : y + height - 2);
    nvgStrokeColor(vg, nvgRGBA(0, 0, 0, 90));
    nvgStrokeWidth(vg, 0.8f);
    nvgStroke(vg);
    nvgRestore(vg);
    brls::Box::draw(vg, x, y, width, height, style, ctx);
}

void applyTheme() {
    auto& theme = brls::Theme::getDarkTheme();
    theme.addColor("brls/clear", bg());
    theme.addColor("brls/background", bg());
    theme.addColor("brls/text", text());
    theme.addColor("brls/text_disabled", muted());
    theme.addColor("brls/click_pulse", nvgRGBA(0xe6, 0x00, 0x12, 64));
    theme.addColor("brls/accent", accent());
    theme.addColor("brls/highlight/background", rowBg());
    theme.addColor("brls/highlight/color1", accent());
    theme.addColor("brls/highlight/color2", nvgRGB(0xff, 0x4a, 0x55));
    theme.addColor("brls/applet_frame/separator", line());
    theme.addColor("brls/sidebar/background", sidebarBg());
    theme.addColor("brls/sidebar/active_item", accent());
    theme.addColor("brls/sidebar/separator", line());
    theme.addColor("brls/header/border", line());
    theme.addColor("brls/header/rectangle", paper());
    theme.addColor("brls/header/subtitle", muted());
    theme.addColor("brls/button/primary_enabled_background", accent());
    theme.addColor("brls/button/primary_disabled_background", rowBg());
    theme.addColor("brls/button/primary_enabled_text", paper());
    theme.addColor("brls/button/primary_disabled_text", muted());
    theme.addColor("brls/button/default_enabled_background", rowBg());
    theme.addColor("brls/button/default_disabled_background", panelBg());
    theme.addColor("brls/button/default_enabled_text", text());
    theme.addColor("brls/button/default_disabled_text", muted());
    theme.addColor("brls/button/highlight_enabled_text", paper());
    theme.addColor("brls/button/highlight_disabled_text", muted());
    theme.addColor("brls/button/enabled_border_color", accent());
    theme.addColor("brls/button/disabled_border_color", line());
    theme.addColor("brls/list/listItem_value_color", accent());
    theme.addColor("brls/slider/pointer_color", paper());
    theme.addColor("brls/slider/pointer_border_color", accent());
    theme.addColor("brls/slider/line_filled", accent());
    theme.addColor("brls/slider/line_empty", line());
    theme.addColor("brls/spinner/bar_color", nvgRGBA(0xff, 0xff, 0xff, 80));
}

FocusSink::FocusSink() {
    setFocusable(true);
    setHideHighlight(true);
    setHideClickAnimation(true);
    setDimensions(0, 0);
}

void FocusSink::onFocusLost() {
    brls::Box::onFocusLost();
    parked_ = false;
}

void FocusSink::park() {
    parked_ = true;
    brls::Application::giveFocus(this);
}

bool focusInside(brls::View* container) {
    for (auto* v = brls::Application::getCurrentFocus(); v; v = v->getParent())
        if (v == container) return true;
    return false;
}

bool focusParked() { return dynamic_cast<FocusSink*>(brls::Application::getCurrentFocus()) != nullptr; }

void parkFocusIfInside(brls::View* container, FocusSink* sink) {
    if (sink && focusInside(container)) sink->park();
}

bool tryFocus(brls::View* target) {
    if (!target || !target->getDefaultFocus()) return false;
    brls::Application::giveFocus(target);
    return true;
}

ProgressBar::ProgressBar(float width) : brls::Box(brls::Axis::ROW), width_(width) {
    setWidth(width);
    setMaxWidthPercentage(100);
    setHeight(10);
    setCornerRadius(5);
    setBackgroundColor(line());
    fill_ = new brls::Box();
    fill_->setCornerRadius(5);
    fill_->setBackgroundColor(accent());
    fill_->setWidth(0);
    fill_->setShrink(1);
    addView(fill_);
}

void ProgressBar::setProgress(float fraction) {
    // Pixel widths, not percentages: the fill must never be wider than the track.
    if (!(fraction >= 0.0f)) fraction = 0.0f;  // also catches NaN
    float track = getWidth() > 0 ? std::min(getWidth(), width_) : width_;
    fill_->setWidth(std::clamp(fraction, 0.0f, 1.0f) * track);
}

brls::Label* label(const std::string& text, float size, NVGcolor color, bool singleLine) {
    auto* l = new BrandLabel(g_brandBodyFont, size, color);
    l->setTextColor(color);
    l->setSingleLine(singleLine);
    if (!singleLine) l->setIsWrapping(true);
    l->setText(text);
    return l;
}

brls::Box* hbox() {
    auto* b = new brls::Box(brls::Axis::ROW);
    b->setAlignItems(brls::AlignItems::CENTER);
    return b;
}

brls::Box* vbox() {
    auto* b = new brls::Box(brls::Axis::COLUMN);
    return b;
}

brls::View* grow() {
    auto* v = new brls::Box();
    v->setGrow(1.0f);
    return v;
}

void tappable(brls::View* view, Tap mode) {
    auto wasFocused = std::make_shared<bool>(false);
    auto tracking = std::make_shared<bool>(false);
    view->addGestureRecognizer(new brls::TapGestureRecognizer([view, mode, wasFocused, tracking](brls::TapGestureStatus status, brls::Sound* sound) {
        if (AppState::get().installBusy()) {
            *tracking = false;
            return;
        }
        switch (status.state) {
            case brls::GestureState::UNSURE:
            case brls::GestureState::START:  // touch down (START while the list is still scrolling)
                if (!*tracking) {
                    *tracking = true;
                    *wasFocused = brls::Application::getCurrentFocus() == view;
                }
                break;
            case brls::GestureState::END: {
                *tracking = false;
                bool act = mode == Tap::Act || (mode == Tap::SelectThenAct && *wasFocused);
                brls::Application::giveFocus(view);
                if (!act) {
                    *sound = brls::SOUND_FOCUS_CHANGE;
                    break;
                }
                // Like pressing A: the nearest view up the chain that handles A (some pages
                // register it on the list rather than on each row).
                for (auto* v = view; v; v = v->getParent()) {
                    for (auto& action : v->getActions()) {
                        if (action->getType() != brls::ACTION_GAMEPAD || action->getButton() != brls::BUTTON_A || !action->isAvailable()) continue;
                        view->playClickAnimation();
                        if (action->getActionListener()(v)) *sound = action->getSound();
                        return;
                    }
                }
                break;
            }
            default:
                *tracking = false;
                break;
        }
    }));
}

void BusyBox::update(size_t done, size_t total) {
    if (!total) return;
    bar->setVisibility(brls::Visibility::VISIBLE);
    bar->setProgress(static_cast<float>(done) / total);
    count->setText(std::to_string(done) + " / " + std::to_string(total) + " files");
}

BusyBox busyBox(const std::string& statusText, const std::string& hintText, const std::string& pleaseWait) {
    BusyBox b{};
    b.box = vbox();
    b.box->setGrow(1);
    b.box->setJustifyContent(brls::JustifyContent::CENTER);
    b.box->setAlignItems(brls::AlignItems::CENTER);
    b.box->addView(new brls::ProgressSpinner());
    b.status = label(statusText, 20, text());
    b.status->setMarginTop(16);
    b.box->addView(b.status);
    b.bar = new ProgressBar(360);
    b.bar->setMarginTop(14);
    b.bar->setVisibility(brls::Visibility::INVISIBLE);
    b.box->addView(b.bar);
    b.count = label("", 15, muted());
    b.count->setWidth(360);
    b.count->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    b.count->setMarginTop(10);
    b.box->addView(b.count);
    auto* hint = label(hintText, 15, muted());
    hint->setMarginTop(12);
    b.box->addView(hint);
    b.box->setFocusable(true);
    b.box->setHideHighlight(true);
    for (auto button : {brls::BUTTON_NAV_LEFT, brls::BUTTON_NAV_RIGHT, brls::BUTTON_NAV_UP, brls::BUTTON_NAV_DOWN, brls::BUTTON_A,
                        brls::BUTTON_X, brls::BUTTON_Y})
        b.box->registerAction("", button, [](brls::View*) { return true; }, true);
    for (auto button : {brls::BUTTON_B, brls::BUTTON_START})
        b.box->registerAction("", button, [pleaseWait](brls::View*) {
            brls::Application::notify(pleaseWait);
            return true;
        }, true);
    return b;
}

brls::Box* focusRow() {
    auto* b = hbox();
    b->setFocusable(true);
    b->setBackgroundColor(rowBg());
    b->setCornerRadius(3);
    b->setHighlightCornerRadius(4);
    b->setLineLeft(3);
    b->setLineColor(line());
    b->setPadding(10, 14, 10, 14);
    b->setMarginBottom(8);
    return b;
}

}  // namespace app::ui
