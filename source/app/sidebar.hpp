#pragma once

#include <borealis.hpp>

#include <functional>
#include <vector>

namespace app {

enum class Page { Home, Browse, Search, AddMods, MyMods, Settings };

// Horizontal top navigation. Entries always remain in a single row.
class Sidebar : public brls::Box {
public:
    Sidebar();

    std::function<void(Page)> onNavigate;
    std::function<void(Page)> onOpen;
    std::function<void()> onSwitchGame;

    void setActive(Page page);
    void refresh();
    brls::View* itemFor(Page page);
    void onWindowSizeChanged() override;
    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override;

private:
    struct Item {
        Page page;
        brls::Box* row;
        brls::Label* icon;
        brls::Label* text;
        brls::Label* badge;
    };

    brls::Box* makeRow(const char* icon, const std::string& text,
                       brls::Label** iconOut, brls::Label** textOut);
    void applyResponsiveLayout();

    Page active_ = Page::Home;
    std::vector<Item> items_;
};

}  // namespace app
