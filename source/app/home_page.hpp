#pragma once

#include <borealis.hpp>

#include <functional>
#include <vector>

#include "sidebar.hpp"

namespace app {

class HomePage : public brls::Box {
public:
    HomePage();
    ~HomePage() override;
    void refreshStats();
    brls::View* getDefaultFocus() override;
    void onLayout() override;

    std::function<void(Page)> onNavigate;

private:
    brls::Box* stats_ = nullptr;
    bool stackedStats_ = false;
    brls::Label* modsValue_ = nullptr;
    brls::Label* enabledValue_ = nullptr;
    brls::Label* storageValue_ = nullptr;
    brls::VoidEvent::Subscription librarySub_;
    std::vector<brls::View*> actions_;
};

}  // namespace app
