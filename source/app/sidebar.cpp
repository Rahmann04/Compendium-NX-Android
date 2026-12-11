#include "sidebar.hpp"

#include "app_state.hpp"
#include "ui.hpp"

namespace app {
namespace {
class BrandNavTab final : public brls::Box {
public:
    BrandNavTab() : brls::Box(brls::Axis::ROW) {
        setAlignItems(brls::AlignItems::CENTER);
    }
    void setSelected(bool value) { selected_ = value; }
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override {
        nvgSave(vg);
        if (selected_) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 7, y + 3);
            nvgLineTo(vg, x + width, y + 3);
            nvgLineTo(vg, x + width - 10, y + height - 3);
            nvgLineTo(vg, x, y + height - 3);
            nvgClosePath(vg);
            nvgFillColor(vg, ui::accent());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + width - 17, y + 3);
            nvgLineTo(vg, x + width, y + 3);
            nvgLineTo(vg, x + width - 10, y + height - 3);
            nvgLineTo(vg, x + width - 27, y + height - 3);
            nvgClosePath(vg);
            nvgFillColor(vg, ui::accentDim());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 4, y + height - 5);
            nvgLineTo(vg, x + width - 12, y + height - 5);
            nvgStrokeColor(vg, ui::paper());
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
        } else {
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 7, y + height - 4);
            nvgLineTo(vg, x + width - 8, y + height - 4);
            nvgStrokeColor(vg, ui::line());
            nvgStrokeWidth(vg, 1);
            nvgStroke(vg);
        }
        nvgRestore(vg);
        brls::Box::draw(vg, x, y, width, height, style, ctx);
    }
private:
    bool selected_ = false;
};
}  // namespace

brls::Box* Sidebar::makeRow(const char* glyph, const std::string& text,
                            brls::Label** iconOut, brls::Label** textOut) {
    const bool compact = brls::Application::contentWidth / 5.0f < 190.0f ||
                         brls::Application::contentHeight < 600.0f;
    auto* row = new BrandNavTab();
    row->setFocusable(true);
    row->setHeight(52);
    row->setMinWidth(0);
    // A fixed percentage basis prevents longer labels (especially MY MODS)
    // from taking space away from the other navigation items.
    row->setWidthPercentage(20.0f);
    row->setGrow(0);
    row->setShrink(1);
    row->setPadding(0, compact ? 3 : 8, 0, compact ? 3 : 8);
    row->setMarginLeft(0);
    row->setMarginRight(0);
    row->setCornerRadius(0);
    row->setHighlightCornerRadius(0);
    row->setBackgroundColor(nvgRGBA(0, 0, 0, 0));
    auto* icon = ui::brandUi(glyph, compact ? 17 : 21, ui::muted());
    icon->setWidth(compact ? 19 : 25);
    auto* label = ui::brandLabel(text, compact ? 12 : 17, ui::text());
    label->setMinWidth(0);
    label->setMarginLeft(compact ? 2 : 7);
    label->setShrink(1);
    row->addView(icon);
    row->addView(label);
    *iconOut = icon;
    *textOut = label;
    return row;
}

Sidebar::Sidebar() : brls::Box(brls::Axis::ROW) {
    setWidthPercentage(100);
    setHeight(76);
    const bool compact = brls::Application::contentWidth / 5.0f < 190.0f ||
                         brls::Application::contentHeight < 600.0f;
    setPadding(8, compact ? 6 : 18, 8, compact ? 6 : 18);
    setBackgroundColor(nvgRGBA(0, 0, 0, 0));
    const std::pair<Page, std::pair<const char*, const char*>> defs[] = {
        {Page::Home, {ui::icon::home, "HOME"}},
        {Page::Browse, {ui::icon::browse, "BROWSE"}},
        {Page::Search, {ui::icon::search, "SEARCH"}},
        {Page::MyMods, {ui::icon::myMods, "MY MODS"}},
        {Page::Settings, {ui::icon::settings, "SETTINGS"}},
    };
    for (const auto& [page, def] : defs) {
        Item item{page, nullptr, nullptr, nullptr, nullptr};
        item.row = makeRow(def.first, def.second, &item.icon, &item.text);
        item.badge = ui::brandUi("", 12, ui::paper());
        item.badge->setMarginLeft(3);
        item.row->addView(item.badge);
        ui::tappable(item.row, ui::Tap::Act);
        item.row->getFocusEvent()->subscribe([this, page](brls::View*) {
            if (page != active_ && onNavigate) onNavigate(page);
        });
        item.row->registerClickAction([this, page](brls::View*) {
            if (onOpen) onOpen(page);
            return true;
        });
        addView(item.row);
        items_.push_back(item);
    }
    refresh();
    setActive(Page::Home);
}

void Sidebar::draw(NVGcontext* vg, float x, float y, float width, float height,
                  brls::Style style, brls::FrameContext* ctx) {
    nvgSave(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + 20, y + 7);
    nvgLineTo(vg, x + width - 4, y + 7);
    nvgLineTo(vg, x + width - 22, y + height - 5);
    nvgLineTo(vg, x + 2, y + height - 5);
    nvgClosePath(vg);
    nvgFillColor(vg, ui::accent());
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + 16, y + 3);
    nvgLineTo(vg, x + width - 8, y + 3);
    nvgLineTo(vg, x + width - 25, y + height - 9);
    nvgLineTo(vg, x, y + height - 9);
    nvgClosePath(vg);
    nvgFillColor(vg, ui::sidebarBg());
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + 20, y + 4);
    nvgLineTo(vg, x + width - 10, y + 4);
    nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 190));
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
    nvgBeginPath(vg);
    for (float py = y + 15; py < y + height - 15; py += 8)
        for (float px = x + width - 39; px < x + width - 15; px += 8)
            nvgCircle(vg, px, py, 1);
    nvgFillColor(vg, nvgRGBA(255, 255, 255, 105));
    nvgFill(vg);
    nvgRestore(vg);
    brls::Box::draw(vg, x, y, width, height, style, ctx);
}

brls::View* Sidebar::itemFor(Page page) {
    for (auto& item : items_)
        if (item.page == page) return item.row;
    return items_.empty() ? this : items_.front().row;
}

void Sidebar::setActive(Page page) {
    active_ = page;
    for (auto& item : items_) {
        const bool selected = item.page == page;
        static_cast<BrandNavTab*>(item.row)->setSelected(selected);
        item.row->setBackgroundColor(nvgRGBA(0, 0, 0, 0));
        item.icon->setTextColor(selected ? ui::paper() : ui::muted());
        item.text->setTextColor(selected ? ui::paper() : ui::text());
    }
}

void Sidebar::applyResponsiveLayout() {
    const bool compact = brls::Application::contentWidth / 5.0f < 190.0f ||
                         brls::Application::contentHeight < 600.0f;
    setPadding(8, compact ? 6 : 18, 8, compact ? 6 : 18);

    for (auto& item : items_) {
        item.row->setWidthPercentage(20.0f);
        item.row->setGrow(0);
        item.row->setShrink(1);
        item.row->setPadding(0, compact ? 3 : 8, 0, compact ? 3 : 8);
        item.row->setMarginLeft(0);
        item.row->setMarginRight(0);
        item.icon->setWidth(compact ? 19 : 25);
        item.text->setFontSize(compact ? 12 : 17);
        item.text->setMarginLeft(compact ? 2 : 7);
    }
}

void Sidebar::onWindowSizeChanged() {
    brls::Box::onWindowSizeChanged();
    applyResponsiveLayout();
}

void Sidebar::refresh() {
    const auto mods = AppState::get().mods(AppState::get().game());
    for (auto& item : items_)
        if (item.page == Page::MyMods)
            item.badge->setText(mods.empty() ? "" : std::to_string(mods.size()));
}
}  // namespace app
