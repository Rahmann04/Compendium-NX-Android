#include "sidebar.hpp"

#include "app_state.hpp"
#include "ui.hpp"

namespace app {

brls::Box* Sidebar::makeRow(const char* glyph, const std::string& text,
                            brls::Label** iconOut, brls::Label** textOut) {
    const bool compact = brls::Application::contentWidth < 520.0f;
    auto* row = ui::hbox();
    row->setFocusable(true);
    row->setHeight(48);
    row->setMinWidth(0);
    row->setGrow(1);
    row->setShrink(1);
    row->setPadding(0, compact ? 3 : 10, 0, compact ? 3 : 10);
    row->setMarginLeft(2);
    row->setMarginRight(2);
    row->setCornerRadius(0);
    row->setHighlightCornerRadius(0);
    row->setLineBottom(3);
    row->setLineColor(ui::line());

    auto* icon = ui::label(glyph, compact ? 17 : 21, ui::muted());
    icon->setWidth(compact ? 19 : 25);
    auto* label = ui::label(text, compact ? 10 : 14, ui::text());
    label->setMarginLeft(compact ? 3 : 7);
    label->setShrink(1);
    row->addView(icon);
    row->addView(label);
    *iconOut = icon;
    *textOut = label;
    return row;
}

Sidebar::Sidebar() : brls::Box(brls::Axis::ROW) {
    setWidthPercentage(100);
    setHeight(70);
    setPadding(8, 6, 8, 6);
    setBackgroundColor(ui::sidebarBg());
    setLineBottom(2);
    setLineColor(ui::accent());

    // Direct row children avoid a nested scroll view: Borealis ScrollingFrame
    // is vertical-only. Each entry can shrink, but none can wrap to another row.
    const std::pair<Page, std::pair<const char*, const char*>> defs[] = {
        {Page::Home, {ui::icon::home, "HOME"}},
        {Page::Browse, {ui::icon::browse, "BROWSE"}},
        {Page::Search, {ui::icon::search, "SEARCH"}},
        {Page::AddMods, {ui::icon::add, "ADD"}},
        {Page::MyMods, {ui::icon::myMods, "MY MODS"}},
        {Page::Settings, {ui::icon::settings, "SETTINGS"}},
    };

    for (const auto& [page, def] : defs) {
        Item item{page, nullptr, nullptr, nullptr, nullptr};
        item.row = makeRow(def.first, def.second, &item.icon, &item.text);
        item.badge = ui::label("", 10, ui::paper());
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

brls::View* Sidebar::itemFor(Page page) {
    for (auto& item : items_)
        if (item.page == page) return item.row;
    return items_.empty() ? this : items_.front().row;
}

void Sidebar::setActive(Page page) {
    active_ = page;
    for (auto& item : items_) {
        const bool selected = item.page == page;
        item.row->setBackgroundColor(selected ? ui::accent() : nvgRGBA(0, 0, 0, 0));
        item.row->setLineBottom(selected ? 3 : 1);
        item.row->setLineColor(selected ? ui::paper() : ui::line());
        item.icon->setTextColor(selected ? ui::paper() : ui::muted());
        item.text->setTextColor(selected ? ui::paper() : ui::text());
    }
}

void Sidebar::refresh() {
    const auto mods = AppState::get().mods(AppState::get().game());
    for (auto& item : items_)
        if (item.page == Page::MyMods)
            item.badge->setText(mods.empty() ? "" : std::to_string(mods.size()));
}

}  // namespace app
