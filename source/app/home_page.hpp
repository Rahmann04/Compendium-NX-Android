#pragma once

#include <borealis.hpp>

#include <functional>
#include <vector>

#include "sidebar.hpp"

namespace app {

class HomePage : public brls::Box {
public:
    HomePage();
    brls::View* getDefaultFocus() override;
    void onLayout() override;

    std::function<void(Page)> onNavigate;

private:
    brls::Box* stats_ = nullptr;
    bool stackedStats_ = false;
    std::vector<brls::View*> actions_;
};

}  // namespace app
