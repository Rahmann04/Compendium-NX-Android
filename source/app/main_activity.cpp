#include "main_activity.hpp"

#include <algorithm>
#include <string>

#include "app_state.hpp"
#include "add_mods_page.hpp"
#include "browse_page.hpp"
#include "my_mods_page.hpp"
#include "home_page.hpp"
#include "platform.hpp"
#include "settings_page.hpp"
#include "sysmodules.hpp"
#include "ui.hpp"
#include "runtime_log.hpp"

namespace app {

MainActivity::~MainActivity() {
    brls::Application::getGlobalFocusChangeEvent()->unsubscribe(focusSub_);
    AppState::get().gameChanged()->unsubscribe(gameSub_);
    AppState::get().libraryChanged()->unsubscribe(libSub_);
}

brls::View* MainActivity::createContentView() {
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "CREATE_CONTENT_VIEW_BEGIN");
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "ROOT_CONTAINER_CREATE_BEGIN");
    auto* root = ui::hbox();
    root->setAlignItems(brls::AlignItems::STRETCH);
    root->setBackgroundColor(ui::bg());
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "ROOT_CONTAINER_CREATE_SUCCESS");

    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "SIDEBAR_CONSTRUCTOR_BEGIN");
    sidebar_ = new Sidebar();
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "SIDEBAR_CONSTRUCTOR_SUCCESS");
    sidebar_->onNavigate = [this](Page p) { showPage(p); };
    sidebar_->onOpen = [this](Page p) {
        if (p != page_) showPage(p);
        auto& views = content_->getChildren();
        if (!views.empty() && ui::tryFocus(views.front())) return;
        // Browse and Search load their list: they pick focus up from the sink once it's there.
        if (p == Page::Browse || p == Page::Search) sink_->park();
    };
    sidebar_->onSwitchGame = [this] { switchGame(); };
    root->addView(sidebar_);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "SIDEBAR_ATTACHED");

    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "CONTENT_CONTAINER_CREATE_BEGIN");
    content_ = ui::hbox();
    content_->setGrow(1);
    content_->setAlignItems(brls::AlignItems::STRETCH);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "CONTENT_CONTAINER_CREATE_SUCCESS");
    root->addView(content_);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "CONTENT_CONTAINER_ATTACHED");
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "FOCUS_SINK_CREATE_BEGIN");
    sink_ = new ui::FocusSink();
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "FOCUS_SINK_CREATE_SUCCESS");
    root->addView(sink_);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "FOCUS_SINK_ATTACHED");
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "TRANSITION_CREATE_BEGIN");
    transition_ = new ui::PaperTransition();
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "TRANSITION_CREATE_SUCCESS");
    root->addView(transition_);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "TRANSITION_ATTACHED");

    // B inside a page goes back to the sidebar (screens with their own B handle it first);
    // B on the sidebar keeps Borealis' "exit the app?" prompt.
    content_->registerAction("Back", brls::BUTTON_B, [this](brls::View*) {
        brls::Application::giveFocus(sidebar_->itemFor(page_));
        return true;
    });

    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "APPLET_FRAME_CREATE_BEGIN");
    auto* frame = new brls::AppletFrame(root);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "APPLET_FRAME_CONSTRUCTOR_SUCCESS");
    frame->setHeaderVisibility(brls::Visibility::GONE);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "APPLET_FRAME_CREATE_SUCCESS");

    // Collapse the sidebar to icons whenever focus leaves it.
    focusSub_ = brls::Application::getGlobalFocusChangeEvent()->subscribe([this](brls::View* v) {
        if (sidebar_ && v) sidebar_->setExpanded(ui::focusInside(sidebar_));
    });
    gameSub_ = AppState::get().gameChanged()->subscribe([this] {
        sidebar_->refresh();
        showPage(page_);
        brls::Application::notify(std::string("Switched to ") + std::string(mm::gameInfo(AppState::get().game()).displayName));
    });
    libSub_ = AppState::get().libraryChanged()->subscribe([this] { sidebar_->refresh(); });
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "EVENT_SUBSCRIPTIONS_READY");

    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "INITIAL_HOME_PAGE_BEGIN");
    showPage(Page::Home);
    writeRuntimeLog("INFO", "MAIN_ACTIVITY_VIEW", "CREATE_CONTENT_VIEW_SUCCESS");
    return frame;
}

void MainActivity::onContentAvailable() {
    // Actions can only be registered once the content view is set.
    for (auto button : {brls::BUTTON_LT, brls::BUTTON_RT})
        registerAction("Switch game", button, [this](brls::View*) {
            switchGame();
            return true;
        }, true);
    brls::delay(1200, [this] { checkModLoaderCrashes(); });
    brls::delay(1800, [this] { checkGameFiles(); });
}

// Opened from the game (holding R): say whether its own files could be read.
void MainActivity::checkGameFiles() {
    auto& st = AppState::get();
    if (!platform::runningAsGame(st.game())) return;
    if (!st.backgroundTask().empty() || brls::Application::getActivitiesStack().size() > 1 || st.installBusy()) {
        brls::delay(500, [this] { checkGameFiles(); });
        return;
    }
    auto status = st.originalsStatus();
    if (status.rfind("Kept", 0) == 0)
        brls::Application::notify("Read the game's own files: mods will keep its PATCH1 files");
    else if (status != "Not read yet") {
        auto* dialog = new brls::Dialog("The app was opened from Persona 5 Royal, but couldn't read the game's own files: " + status +
                                        "\n\n" + AppState::gameFilesSteps());
        dialog->addButton("OK", [] {});
        dialog->open();
    }
}

// If Atmosphère's mod loader crashed since the last check (the game wouldn't start with
// mods on), explain the usual cause: the app itself never sees that crash happen.
void MainActivity::checkModLoaderCrashes() {
    if (brls::Application::getActivitiesStack().size() > 1 || AppState::get().installBusy()) {
        brls::delay(500, [this] { checkModLoaderCrashes(); });
        return;
    }
    auto reports = mm::modLoaderCrashReports(platform::sdRoot());
    auto& seen = AppState::get().settings().seenCrashReports;
    bool firstCheck = !seen.has_value();
    bool fresh = false;
    if (!firstCheck)
        for (const auto& r : reports) fresh |= std::find(seen->begin(), seen->end(), r) == seen->end();
    if (firstCheck || fresh || reports.size() != seen->size()) {
        seen = reports;
        AppState::get().saveSettings();
    }
    if (!fresh) return;  // the first check only records what's there already
    auto* dialog = new brls::Dialog(
        "Atmosphère crashed while loading mods (Program ID 010041544D530000), so a game couldn't start.\n\n"
        "This is usually not caused by the mod. Background add-ons (sysmodules) can use up the memory "
        "Atmosphère needs to load mods. Try turning them off in Settings, restart the Switch and launch "
        "the game again.");
    dialog->addButton("Later", [] {});
    dialog->addButton("Open Settings", [this] {
        if (AppState::get().installBusy()) return;
        showPage(Page::Settings);
        // The dialog hands focus back to where it was once it has closed; move it after that.
        brls::sync([this] { ui::tryFocus(content_); });
    });
    dialog->open();
}

void MainActivity::switchGame() {
    if (AppState::get().installBusy()) {
        brls::Application::notify("Wait for the current change to finish");
        return;
    }
    if (mm::kGames.size() > 1) {
        auto& st = AppState::get();
        size_t i = 0;
        while (i < mm::kGames.size() && mm::kGames[i].game != st.game()) ++i;
        st.setGame(mm::kGames[(i + 1) % mm::kGames.size()].game);
        return;
    }
    std::string planned;
    for (const auto& g : mm::kPlannedGames) planned += (planned.empty() ? "" : ", ") + std::string(g.displayName);
    brls::Application::notify("Only Persona 5 Royal for now. Coming later: " + planned);
}


void MainActivity::showPage(Page page) {
    writeRuntimeLog("INFO", "PAGE_SWITCH", ("PAGE_SWITCH_BEGIN id=" + std::to_string(static_cast<int>(page))).c_str());
    page_ = page;
    writeRuntimeLog("INFO", "PAGE_SWITCH", "SIDEBAR_SET_ACTIVE_BEGIN");
    sidebar_->setActive(page);
    writeRuntimeLog("INFO", "PAGE_SWITCH", "SIDEBAR_SET_ACTIVE_SUCCESS");
    writeRuntimeLog("INFO", "PAGE_SWITCH", "FOCUS_STATE_CHECK_BEGIN");
    bool focusWasInPage = ui::focusInside(content_);
    writeRuntimeLog("INFO", "PAGE_SWITCH", "FOCUS_STATE_CHECK_SUCCESS");
    ui::parkFocusIfInside(content_, sink_);
    writeRuntimeLog("INFO", "PAGE_SWITCH", "FOCUS_PARKED");
    content_->clearViews();
    writeRuntimeLog("INFO", "PAGE_SWITCH", "CONTENT_CLEARED");
    brls::View* view = nullptr;
    switch (page) {
        case Page::Home: {
            writeRuntimeLog("INFO", "PAGE_HOME", "HOME_PAGE_CONSTRUCTOR_BEGIN");
            auto* home = new HomePage();
            writeRuntimeLog("INFO", "PAGE_HOME", "HOME_PAGE_CONSTRUCTOR_SUCCESS");
            home->onNavigate = [this](Page target) { showPage(target); };
            view = home;
            break;
        }
        case Page::Browse: {
            writeRuntimeLog("INFO", "PAGE_CREATE", "BROWSE_CONSTRUCTOR_CALL");
            auto* browse = new BrowsePage(false);
            writeRuntimeLog("INFO", "PAGE_CREATE", "BROWSE_CONSTRUCTOR_RETURNED");
            browse->onSearch = [this] {
                showPage(Page::Search);
                sidebar_->setActive(Page::Search);
                if (auto* search = dynamic_cast<BrowsePage*>(content_->getChildren().front())) {
                    ui::tryFocus(search);
                    search->openSearchKeyboard();
                }
            };
            view = browse;
            break;
        }
        case Page::Search:
            writeRuntimeLog("INFO", "PAGE_CREATE", "SEARCH_CONSTRUCTOR_CALL");
            view = new BrowsePage(true);
            writeRuntimeLog("INFO", "PAGE_CREATE", "SEARCH_CONSTRUCTOR_RETURNED");
            break;
        case Page::AddMods:
            writeRuntimeLog("INFO", "PAGE_CREATE", "ADD_MODS_CONSTRUCTOR_CALL");
            view = new AddModsPage();
            writeRuntimeLog("INFO", "PAGE_CREATE", "ADD_MODS_CONSTRUCTOR_RETURNED");
            break;
        case Page::MyMods:
            writeRuntimeLog("INFO", "PAGE_CREATE", "MY_MODS_CONSTRUCTOR_CALL");
            view = new MyModsPage();
            writeRuntimeLog("INFO", "PAGE_CREATE", "MY_MODS_CONSTRUCTOR_RETURNED");
            break;
        case Page::Settings: view = new SettingsPage(); break;
    }
    writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_CONSTRUCTOR_SUCCESS");
    writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_VIEW_ADD_BEGIN");
    content_->addView(view);
    writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_VIEW_ADD_SUCCESS");
    // Pages that are still loading pick focus up from the sink themselves.
    if (focusWasInPage) {
        writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_FOCUS_RESTORE_BEGIN");
        ui::tryFocus(view);
        writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_FOCUS_RESTORE_SUCCESS");
    }
    if (hasShownPage_ && transition_) {
        writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_TRANSITION_BEGIN");
        transition_->play();
        writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_TRANSITION_SUCCESS");
    }
    hasShownPage_ = true;
    writeRuntimeLog("INFO", "PAGE_SWITCH", "PAGE_SWITCH_SUCCESS");
}

}  // namespace app
