#include "home_page.hpp"

#include "app_state.hpp"
#include "ui.hpp"
#include "runtime_log.hpp"

#ifdef __ANDROID__
#include <SDL_system.h>
#include <jni.h>
#endif


namespace app {

namespace {

#ifdef __ANDROID__
void launchP5R() {
    JNIEnv* env = reinterpret_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env) return;
    jclass cls = env->FindClass("org/libsdl/app/PlatformUtils");
    if (!cls) {
        env->ExceptionClear();
        brls::Application::notify("P5R launcher is unavailable");
        return;
    }
    jmethodID method = env->GetStaticMethodID(cls, "launchP5R", "()V");
    if (!method) {
        env->ExceptionClear();
        env->DeleteLocalRef(cls);
        brls::Application::notify("P5R launcher method is unavailable");
        return;
    }
    env->CallStaticVoidMethod(cls, method);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        brls::Application::notify("Could not open P5R launcher");
    }
    env->DeleteLocalRef(cls);
}
#endif

brls::Box* statCard(const std::string& label, const std::string& value, const std::string& detail,
                    brls::Label** valueOut) {
    writeRuntimeLog("INFO", "HOME_PAGE_STATS", "CARD_CREATE_BEGIN");
    auto* card = ui::vbox();
    writeRuntimeLog("INFO", "HOME_PAGE_STATS", "CARD_BOX_CREATED");
    card->setGrow(1);
    card->setMinWidth(0);
    card->setPadding(14, 16, 14, 16);
    card->setBackgroundColor(ui::panelBg());
    card->setLineTop(2);
    card->setLineColor(ui::accent());
    writeRuntimeLog("INFO", "HOME_PAGE_STATS", "CARD_STYLE_READY");

    auto* heading = ui::label(label, 13, ui::muted());
    heading->setWidthPercentage(100);
    card->addView(heading);

    auto* number = ui::label(value, 25, ui::paper());
    number->setWidthPercentage(100);
    number->setMarginTop(5);
    card->addView(number);
    if (valueOut) *valueOut = number;

    auto* caption = ui::label(detail, 13, ui::muted());
    caption->setWidthPercentage(100);
    caption->setMarginTop(2);
    card->addView(caption);
    writeRuntimeLog("INFO", "HOME_PAGE_STATS", "CARD_CREATE_SUCCESS");
    return card;
}

}  // namespace

HomePage::HomePage() : brls::Box(brls::Axis::COLUMN) {
    writeRuntimeLog("INFO", "HOME_PAGE", "CONSTRUCTOR_BEGIN");
    writeRuntimeLog("INFO", "HOME_PAGE", "ROOT_GROW_BEGIN");
    setGrow(1);
    writeRuntimeLog("INFO", "HOME_PAGE", "ROOT_GROW_SUCCESS");

    writeRuntimeLog("INFO", "HOME_PAGE", "CONTENT_BOX_CREATE_BEGIN");
    auto* content = ui::vbox();
    writeRuntimeLog("INFO", "HOME_PAGE", "CONTENT_BOX_CREATE_SUCCESS");
    content->setPadding(26, 30, 26, 30);
    writeRuntimeLog("INFO", "HOME_PAGE", "CONTENT_PADDING_SUCCESS");

    writeRuntimeLog("INFO", "HOME_PAGE", "SCROLL_FRAME_CREATE_BEGIN");
    auto* scroll = new brls::ScrollingFrame();
    writeRuntimeLog("INFO", "HOME_PAGE", "SCROLL_FRAME_CREATE_SUCCESS");
    scroll->setGrow(1);
    scroll->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);
    writeRuntimeLog("INFO", "HOME_PAGE", "SCROLL_FRAME_CONFIG_SUCCESS");

    auto* eyebrow = ui::label("COMPENDIUM  /  PHANTOM MOD ARCHIVE", 13, ui::accent());
    eyebrow->setWidthPercentage(100);
    content->addView(eyebrow);
    writeRuntimeLog("INFO", "HOME_PAGE", "EYEBROW_CREATED");

    auto* title = ui::label("YOUR MOD LIBRARY", 34, ui::paper());
    title->setWidthPercentage(100);
    title->setMarginTop(5);
    title->setLineBottom(4);
    title->setLineColor(ui::accent());
    title->setMargins(5, 0, 18, 0);
    content->addView(title);
    writeRuntimeLog("INFO", "HOME_PAGE", "HEADER_CREATED");

    writeRuntimeLog("INFO", "HOME_PAGE", "APP_STATE_READ_BEGIN");
    auto& state = AppState::get();
    const auto game = state.game();
    writeRuntimeLog("INFO", "HOME_PAGE", "GAME_ID_READ");
    const auto& info = mm::gameInfo(game);
    writeRuntimeLog("INFO", "HOME_PAGE", "GAME_INFO_READ");
    const auto version = state.gameVersion(game);
    writeRuntimeLog("INFO", "HOME_PAGE", "GAME_VERSION_READ");
    const auto mods = state.mods(game);
    writeRuntimeLog("INFO", "HOME_PAGE", "MOD_LIST_READ");
    size_t enabled = 0;
    for (const auto* mod : mods)
        if (mod && mod->enabled) ++enabled;
    writeRuntimeLog("INFO", "HOME_PAGE", "APP_STATE_METADATA_READ");

    writeRuntimeLog("INFO", "HOME_PAGE", "HERO_CARD_CREATE_BEGIN");
    auto* hero = ui::vbox();
    hero->setPadding(24, 24, 24, 24);
    hero->setBackgroundColor(ui::panelBg());
    hero->setLineLeft(7);
    hero->setLineTop(2);
    hero->setLineColor(ui::accent());
    hero->setMarginBottom(18);

    writeRuntimeLog("INFO", "HOME_PAGE", "HERO_CARD_STYLE_READY");
    auto* gameLabel = ui::label("NOW PLAYING  /  CURRENT GAME", 12, ui::accent());
    hero->addView(gameLabel);
    auto* gameName = ui::label(std::string(info.displayName), 29, ui::paper());
    gameName->setWidthPercentage(100);
    gameName->setMarginTop(5);
    hero->addView(gameName);
    auto* gameVersion = ui::label(version.empty() ? "Game version not detected" : "Game version " + version,
                                  14, ui::muted());
    gameVersion->setWidthPercentage(100);
    gameVersion->setMarginTop(4);
    hero->addView(gameVersion);
    content->addView(hero);
    writeRuntimeLog("INFO", "HOME_PAGE", "HERO_CARD_CREATED");

    writeRuntimeLog("INFO", "HOME_PAGE", "STATS_CONTAINER_CREATE_BEGIN");
    stats_ = ui::hbox();
    stats_->setAlignItems(brls::AlignItems::STRETCH);
    stats_->setMarginBottom(22);
    stats_->addView(statCard("INSTALLED MODS", std::to_string(mods.size()), "In this game", &modsValue_));
    stats_->addView(statCard("ENABLED", std::to_string(enabled), "Currently active", &enabledValue_));
    stats_->addView(statCard("FREE STORAGE", formatSize(state.freeSpace()), "Available space", &storageValue_));
    writeRuntimeLog("INFO", "HOME_PAGE", "STATS_CARDS_ASSEMBLED");
    content->addView(stats_);
    writeRuntimeLog("INFO", "HOME_PAGE", "STATS_CARDS_CREATED");

    writeRuntimeLog("INFO", "HOME_PAGE", "QUICK_ACCESS_SECTION_BEGIN");
    auto* section = ui::label("QUICK ACCESS  //  OPERATIONS", 14, ui::accent());
    section->setWidthPercentage(100);
    section->setLineBottom(1);
    section->setLineColor(ui::line());
    section->setMargins(0, 0, 10, 8);
    content->addView(section);
    writeRuntimeLog("INFO", "HOME_PAGE", "QUICK_ACCESS_HEADER_CREATED");

    writeRuntimeLog("INFO", "HOME_PAGE", "QUICK_ACCESS_ACTION_FACTORY_READY");
    auto addAction = [this, content](const char* glyph, const std::string& name,
                                     const std::string& description, std::function<void()> action) {
        writeRuntimeLog("INFO", "HOME_PAGE", "QUICK_ACCESS_ROW_CREATE_BEGIN");
        auto* row = ui::hbox();
        row->setFocusable(true);
        row->setHeight(68);
        row->setPadding(10, 16, 10, 16);
        row->setMarginBottom(8);
        row->setBackgroundColor(ui::rowBg());
        row->setLineLeft(3);
        row->setLineColor(ui::line());
        row->setCornerRadius(0);
        row->setLineTop(1);
        row->setLineColor(ui::line());
        auto* icon = ui::label(glyph, 27, ui::accent());
        icon->setWidth(38);
        auto* text = ui::vbox();
        text->setGrow(1);
        text->setShrink(1);
        auto* heading = ui::label(name, 17, ui::paper());
        heading->setWidthPercentage(100);
        auto* sub = ui::label(description, 13, ui::muted());
        sub->setWidthPercentage(100);
        text->addView(heading);
        text->addView(sub);
        row->addView(icon);
        row->addView(text);
        ui::tappable(row, ui::Tap::Act);
        row->registerClickAction([action](brls::View*) {
            // Defer actions until the click callback has returned. Navigation replaces
            // this view tree, while the Android launcher may cross into Java via JNI.
            brls::delay(1, [action] {
                if (action) action();
            });
            return true;
        });
        row->updateActionHint(brls::BUTTON_A, "Open");
        content->addView(row);
        actions_.push_back(row);
        writeRuntimeLog("INFO", "HOME_PAGE", "QUICK_ACCESS_ROW_CREATE_SUCCESS");
    };

#ifdef __ANDROID__
    addAction(ui::icon::game, "Play P5R", "Launch Persona 5 Royal", [] { launchP5R(); });
#endif
    addAction(ui::icon::browse, "Browse mods", "Explore the GameBanana mod library", [this] {
        if (onNavigate) onNavigate(Page::Browse);
    });
    addAction(ui::icon::add, "Add mods", "Import an archive or install from a link", [this] {
        if (onNavigate) onNavigate(Page::AddMods);
    });
    addAction(ui::icon::myMods, "My mods", "Manage enabled mods and load order", [this] {
        if (onNavigate) onNavigate(Page::MyMods);
    });
    writeRuntimeLog("INFO", "HOME_PAGE", "QUICK_ACCESS_CREATED");

    writeRuntimeLog("INFO", "HOME_PAGE", "LIBRARY_SUBSCRIPTION_BEGIN");
    librarySub_ = state.libraryChanged()->subscribe([this] { refreshStats(); });
    writeRuntimeLog("INFO", "HOME_PAGE", "LIBRARY_SUBSCRIPTION_READY");
    refreshStats();
    writeRuntimeLog("INFO", "HOME_PAGE", "CONTENT_BUILD_COMPLETE");

    // Keep the page detached while its child tree is being assembled. Attaching the
    // scroll view earlier lets Borealis invalidate/layout a partially-built page.
    writeRuntimeLog("INFO", "HOME_PAGE", "SCROLL_CONTENT_ATTACH_BEGIN");
    scroll->setContentView(content);
    writeRuntimeLog("INFO", "HOME_PAGE", "SCROLL_CONTENT_ATTACH_SUCCESS");
    writeRuntimeLog("INFO", "HOME_PAGE", "ROOT_SCROLL_ATTACH_BEGIN");
    addView(scroll);
    writeRuntimeLog("INFO", "HOME_PAGE", "ROOT_SCROLL_ATTACH_SUCCESS");
    writeRuntimeLog("INFO", "HOME_PAGE", "CONSTRUCTOR_SUCCESS");
}

HomePage::~HomePage() {
    AppState::get().libraryChanged()->unsubscribe(librarySub_);
}

void HomePage::refreshStats() {
    writeRuntimeLog("INFO", "HOME_PAGE_STATS", "REFRESH_BEGIN");
    auto& state = AppState::get();
    const auto mods = state.mods(state.game());
    size_t enabled = 0;
    for (const auto* mod : mods)
        if (mod && mod->enabled) ++enabled;
    if (modsValue_) modsValue_->setText(std::to_string(mods.size()));
    if (enabledValue_) enabledValue_->setText(std::to_string(enabled));
    if (storageValue_) storageValue_->setText(formatSize(state.freeSpace()));
    writeRuntimeLog("INFO", "HOME_PAGE_STATS", "REFRESH_SUCCESS");
}

brls::View* HomePage::getDefaultFocus() {
    return actions_.empty() ? this : actions_.front();
}

void HomePage::onLayout() {
    // Borealis may lay out a newly attached page before all constructor-owned
    // sections have been created. Defer responsive stats layout until stats_ exists.
    if (!stats_) return;

    const bool stacked = getWidth() < 760.0f;
    if (stacked == stackedStats_) return;
    stackedStats_ = stacked;
    stats_->setAxis(stacked ? brls::Axis::COLUMN : brls::Axis::ROW);
    for (auto* child : stats_->getChildren()) {
        child->setWidth(brls::View::AUTO);
        child->setHeight(brls::View::AUTO);
        child->setMinWidth(brls::View::AUTO);
        child->setMaxWidth(brls::View::AUTO);
        child->setMarginLeft(stacked ? 0 : 6);
        child->setMarginBottom(stacked ? 8 : 0);
    }
}

}  // namespace app
