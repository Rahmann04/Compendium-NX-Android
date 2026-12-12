#include "add_mods_page.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>

#include "app_state.hpp"
#include "archive.hpp"
#include "install_flow.hpp"
#include "qrcodegen/qrcodegen.hpp"
#include "runtime_log.hpp"

#ifdef __ANDROID__
#include <SDL_system.h>
#include <jni.h>
#endif

namespace app {

namespace {
#ifdef __ANDROID__
AddModsPage* activeAddModsPage = nullptr;

void openAndroidStoragePicker() {
    JNIEnv* env = reinterpret_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env) {
        brls::Application::notify("Android storage picker is unavailable");
        return;
    }
    jclass cls = env->FindClass("org/libsdl/app/PlatformUtils");
    if (!cls) {
        env->ExceptionClear();
        brls::Application::notify("Cannot open Android storage picker");
        return;
    }
    jmethodID method = env->GetStaticMethodID(cls, "openStoragePicker", "()V");
    if (!method) {
        env->ExceptionClear();
        env->DeleteLocalRef(cls);
        brls::Application::notify("Storage picker method is unavailable");
        return;
    }
    env->CallStaticVoidMethod(cls, method);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        brls::Application::notify("Could not open Android file picker");
    }
    env->DeleteLocalRef(cls);
}
#endif

// What the inbox takes.
std::string inboxKinds() { return ".zip, .7z, .rar or .cpk files"; }
}  // namespace

namespace {

// Draws a QR code for a short text (the link page's address).
class QrView : public brls::Box {
public:
    explicit QrView(const std::string& text) : qr_(qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM)) {
        setDimensions(176, 176);
        setShrink(0);
    }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style, brls::FrameContext* ctx) override {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, width, height, 8);
        nvgFillColor(vg, nvgRGB(255, 255, 255));
        nvgFill(vg);
        int n = qr_.getSize();
        float quiet = 10, cell = (std::min(width, height) - 2 * quiet) / n;
        nvgBeginPath(vg);
        for (int r = 0; r < n; ++r)
            for (int c = 0; c < n; ++c)
                if (qr_.getModule(c, r)) nvgRect(vg, x + quiet + c * cell, y + quiet + r * cell, cell + 0.5f, cell + 0.5f);
        nvgFillColor(vg, nvgRGB(0, 0, 0));
        nvgFill(vg);
    }

private:
    qrcodegen::QrCode qr_;
};

std::vector<mm::fs::path> inboxFiles() {
    std::vector<mm::fs::path> out;
    std::error_code ec;
    for (mm::fs::directory_iterator it(AppState::get().inboxDir(), ec), end; it != end; it.increment(ec)) {
        auto name = it->path().filename().string();
        if (!it->is_regular_file(ec) || name.rfind("._", 0) == 0) continue;
        if (mm::isSupportedArchiveName(name) || mm::endsWithI(name, ".cpk")) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string modified(const mm::fs::path& p) {
    std::error_code ec;
    auto t = mm::fs::last_write_time(p, ec);
    if (ec) return "";
    auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(t - decltype(t)::clock::now() + std::chrono::system_clock::now());
    std::time_t tt = std::chrono::system_clock::to_time_t(sys);
    char buf[32];
    std::strftime(buf, sizeof buf, "%b %d", std::localtime(&tt));
    return buf;
}

}  // namespace

AddModsPage::AddModsPage() : brls::Box(brls::Axis::ROW) {
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "CONSTRUCTOR_BEGIN");
#ifdef __ANDROID__
    activeAddModsPage = this;
#endif
    left_ = ui::vbox();
    auto* left = left_;
    left->setWidthPercentage(43);
    left->setMinWidth(300);
    left->setMaxWidth(540);
    left->setShrink(0);
    left->setPadding(20, 14, 0, 16);
    left->setLineRight(1);
    left->setLineColor(ui::line());
    auto* title = ui::label("Add mods", 23, ui::paper());
    title->setWidthPercentage(100);
    title->setLineBottom(2);
    title->setLineColor(ui::accent());
    title->setMargins(0, 6, 10, 6);
    left->addView(title);
    list_ = ui::vbox();
    list_->setPaddingRight(28);  // keeps rows clear of the scroll bar
    auto* scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    scroll->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);
    scroll->setContentView(list_);
    left->addView(scroll);
    pane_ = ui::vbox();
    pane_->setGrow(1);
    pane_->setPadding(24, 30, 20, 30);
    pane_->setBackgroundColor(ui::panelBg());
    pane_->setLineLeft(2);
    pane_->setLineColor(ui::accent());
    sink_ = new ui::FocusSink();
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "INSTALL_FLOW_CREATE_BEGIN");
    flow_ = std::make_unique<InstallFlow>(pane_, sink_);
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "INSTALL_FLOW_CREATE_SUCCESS");
    flow_->onExit = [this] {
        if (server_.running())
            showLinkScreen();
        else
            rebuild();
    };

    // Attach only after the panes, focus sink and install flow are fully initialized.
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "ROOT_ATTACH_BEGIN");
    addView(left_);
    addView(pane_);
    addView(sink_);
    addView(new ui::MenuAtmosphere(0.19f));
    setGrow(1);
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "ROOT_ATTACH_SUCCESS");
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "INITIAL_REBUILD_BEGIN");
    rebuild();
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "INITIAL_REBUILD_SUCCESS");
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "CONSTRUCTOR_SUCCESS");
}

AddModsPage::~AddModsPage() {
    *alive_ = false;
#ifdef __ANDROID__
    if (activeAddModsPage == this) activeAddModsPage = nullptr;
#endif
    server_.stop();
}

brls::View* AddModsPage::getDefaultFocus() { return list_->getDefaultFocus(); }

void AddModsPage::onLayout() {
    // Yoga may request layout before the constructor has assembled the page tree.
    if (!left_ || !pane_) return;

    const bool stacked = getWidth() < 860.0f;
    if (stacked == stackedLayout_) return;

    stackedLayout_ = stacked;
    setAxis(stacked ? brls::Axis::COLUMN : brls::Axis::ROW);
    if (stacked) {
        left_->setWidth(brls::View::AUTO);
        left_->setMinWidth(brls::View::AUTO);
        left_->setMaxWidth(brls::View::AUTO);
        left_->setHeightPercentage(44);
        left_->setMinHeight(150);
        left_->setMaxHeightPercentage(52);
        left_->setShrink(0);
        pane_->setWidth(brls::View::AUTO);
        pane_->setHeight(brls::View::AUTO);
        pane_->setMinHeight(180);
        pane_->setGrow(1);
        pane_->setPadding(16, 20, 16, 20);
    } else {
        left_->setHeight(brls::View::AUTO);
        left_->setMinHeight(brls::View::AUTO);
        left_->setMaxHeight(brls::View::AUTO);
        left_->setWidthPercentage(43);
        left_->setMinWidth(300);
        left_->setMaxWidth(540);
        left_->setShrink(0);
        pane_->setWidth(brls::View::AUTO);
        pane_->setHeight(brls::View::AUTO);
        pane_->setMinHeight(brls::View::AUTO);
        pane_->setGrow(1);
        pane_->setPadding(24, 30, 20, 30);
    }
}


void AddModsPage::clearPane() {
    ui::parkFocusIfInside(pane_, sink_);
    pane_->clearViews();
    linkStatus_ = nullptr;
    ++linkGen_;  // stops refreshLinkStatus() for the old screen
}

bool AddModsPage::paneFree() {
    if (server_.running() && !flow_->active()) closeLinkScreen();
    if (!flow_->active()) return true;
    if (flow_->busy()) return false;
    flow_->onExit = nullptr;  // abandoning a flow that's waiting for a choice
    flow_ = std::make_unique<InstallFlow>(pane_, sink_);
    flow_->onExit = [this] {
        if (server_.running())
            showLinkScreen();
        else
            rebuild();
    };
    return true;
}

void AddModsPage::rebuild() {
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "REBUILD_BEGIN");
    bool hadFocus = ui::focusInside(this) || ui::focusParked();
    ui::parkFocusIfInside(this, sink_);
    list_->clearViews();
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "LIST_CLEARED");
    clearPane();
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "PANE_CLEARED");

    auto section = [this](const std::string& text) {
        auto* l = ui::label(text, 15, ui::accent());
        l->setLineBottom(1);
        l->setLineColor(ui::accent());
        l->setMargins(10, 0, 10, 6);
        list_->addView(l);
    };
    section("From SD card · switch/Compendium/inbox");
    brls::View* first = nullptr;
#ifdef __ANDROID__
    auto* importRow = ui::focusRow();
    ui::tappable(importRow, ui::Tap::Act);
    importRow->addView(ui::label(ui::icon::file, 24, ui::accent()));
    auto* importText = ui::vbox();
    importText->setGrow(1);
    importText->setShrink(1);
    importText->setMarginLeft(12);
    importText->addView(ui::label("Import from storage", 17, ui::text()));
    auto* importSub = ui::label("Choose a .zip, .7z, .rar or .cpk file", 14, ui::muted());
    importSub->setMarginTop(3);
    importText->addView(importSub);
    importRow->addView(importText);
    importRow->registerClickAction([this](brls::View*) {
        if (!paneFree()) return true;
        openAndroidStoragePicker();
        return true;
    });
    importRow->updateActionHint(brls::BUTTON_A, "Choose file");
    list_->addView(importRow);
    first = importRow;

    // Files copied here or selected through the Android picker are listed in inbox.
    auto files = inboxFiles();
    const auto& installed = AppState::get().snapshot().installedKeys;
    for (const auto& path : files) {
        auto* row = ui::focusRow();
        ui::tappable(row);
        row->addView(ui::label(ui::icon::file, 24, ui::accent()));
        auto* text = ui::vbox();
        text->setGrow(1);
        text->setShrink(1);
        text->setMarginLeft(12);
        text->addView(ui::label(path.filename().string(), 17, ui::text()));
        std::error_code ec;
        auto size = mm::fs::file_size(path, ec);
        auto* sub = ui::label(formatSize(size) + " · " + modified(path), 14, ui::muted());
        sub->setMarginTop(3);
        text->addView(sub);
        row->addView(text);
        if (installed.count("file:" + path.filename().string()))
            row->addView(ui::label(ui::icon::check, 22, ui::ok()));

        auto p = path;
        row->getFocusEvent()->subscribe([this, p](brls::View*) {
            if (paneFree()) showInboxFile(p);
        });
        row->registerClickAction([this, p](brls::View*) {
            installInboxFile(p);
            return true;
        });
        row->updateActionHint(brls::BUTTON_A, "Install");
        row->registerAction("Delete file", brls::BUTTON_X, [this, p](brls::View*) {
            deleteInboxFile(p);
            return true;
        });

        auto* deleteButton = ui::focusRow();
        deleteButton->setJustifyContent(brls::JustifyContent::CENTER);
        deleteButton->setWidth(42);
        deleteButton->setHeight(36);
        deleteButton->setCornerRadius(6);
        deleteButton->setMarginLeft(6);
        deleteButton->setBackgroundColor(ui::accentDim());
        deleteButton->setLineBottom(2);
        deleteButton->setLineColor(ui::accent());
        deleteButton->setMinWidth(42);
        deleteButton->setMaxWidth(42);
        deleteButton->setShrink(0);
        auto* deleteIcon = ui::label(ui::icon::remove, 21, ui::paper());
        deleteIcon->setWidthPercentage(100);
        deleteIcon->setHorizontalAlign(brls::HorizontalAlign::CENTER);
        deleteButton->addView(deleteIcon);
        ui::tappable(deleteButton, ui::Tap::Act);
        deleteButton->registerClickAction([this, p](brls::View*) {
            deleteInboxFile(p);
            return true;
        });
        deleteButton->updateActionHint(brls::BUTTON_A, "Delete file");
        row->addView(deleteButton);

        list_->addView(row);
        if (p.string() == focusedPath_) first = row;
    }
    if (files.empty()) {
        auto* none = ui::label("No files in switch/Compendium/inbox yet. Use Import from storage or copy .zip, .7z, .rar or .cpk files into that folder.", 15, ui::muted(), false);
        none->setMargins(0, 6, 6, 6);
        list_->addView(none);
    }

    clearPane();
    pane_->addView(ui::label("Import from Storage", 26, ui::paper()));
    auto* importDescription = ui::label("Choose a mod archive from your device storage, or select a file already in switch/Compendium/inbox. Supported formats: .zip, .7z, .rar and .cpk.", 17, ui::muted(), false);
    importDescription->setMarginTop(14);
    pane_->addView(importDescription);
    importRow->registerAction("Back", brls::BUTTON_B, [importRow](brls::View*) {
        brls::Application::giveFocus(importRow);
        return true;
    });
    if (hadFocus) brls::Application::giveFocus(first ? first : importRow);
    return;
#else
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "INBOX_SCAN_BEGIN");
    auto files = inboxFiles();
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "INBOX_SCAN_SUCCESS");
    const auto& installed = AppState::get().snapshot().installedKeys;
    for (const auto& path : files) {
        auto* row = ui::focusRow();
        ui::tappable(row);
        row->addView(ui::label(ui::icon::file, 24, ui::accent()));
        auto* text = ui::vbox();
        text->setGrow(1);
        text->setShrink(1);
        text->setMarginLeft(12);
        text->addView(ui::label(path.filename().string(), 17, ui::text()));
        std::error_code ec;
        auto size = mm::fs::file_size(path, ec);
        auto* sub = ui::label(formatSize(size) + " · " + modified(path), 14, ui::muted());
        sub->setMarginTop(3);
        text->addView(sub);
        row->addView(text);
        if (installed.count("file:" + path.filename().string())) row->addView(ui::label(ui::icon::check, 22, ui::ok()));
        auto p = path;
        row->getFocusEvent()->subscribe([this, p](brls::View*) {
            if (paneFree()) showInboxFile(p);
        });
        row->registerClickAction([this, p](brls::View*) {
            installInboxFile(p);
            return true;
        });
        row->updateActionHint(brls::BUTTON_A, "Install");
        row->registerAction("Delete file", brls::BUTTON_X, [this, p](brls::View*) {
            deleteInboxFile(p);
            return true;
        });
        list_->addView(row);
        if (!first || p.string() == focusedPath_) first = row;
    }
    if (files.empty()) {
        auto* none = ui::label("No files yet. Use Import from storage or copy " + inboxKinds() + " into switch/Compendium/inbox on the SD card.", 15, ui::muted(), false);
        none->setMargins(0, 6, 6, 6);
        list_->addView(none);
    }

    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "SNAPSHOT_READ_BEGIN");
    const auto& snap = AppState::get().snapshot();
    writeRuntimeLog("INFO", "ADD_MODS_PAGE", "SNAPSHOT_READ_SUCCESS");
    auto game = AppState::get().game();
    auto unmanaged = snap.unmanaged.count(game) ? snap.unmanaged.at(game) : std::string();
    if (!unmanaged.empty()) {
        section("Already on the SD card");
        auto* row = ui::focusRow();
        ui::tappable(row);
        row->addView(ui::label(ui::icon::folder, 24, ui::accent()));
        auto* text = ui::vbox();
        text->setGrow(1);
        text->setShrink(1);
        text->setMarginLeft(12);
        text->addView(ui::label(mm::fs::path(unmanaged).filename().string() + " copied by hand", 17, ui::text()));
        auto* sub = ui::label("Keep it as a mod you can turn on and off", 14, ui::muted());
        sub->setMarginTop(3);
        text->addView(sub);
        row->addView(text);
        row->getFocusEvent()->subscribe([this, unmanaged](brls::View*) {
            if (!paneFree()) return;
            clearPane();
            pane_->addView(ui::label("Mods copied by hand", 24, ui::text()));
            auto* body = ui::label("There's a " + mm::fs::path(unmanaged).filename().string() + " on the SD card that this app "
                                   "didn't build (at " + unmanaged + "): mods installed by hand or with another tool.\n\n"
                                   "Press A to keep it as a mod in My mods, at the bottom of the list: it's built into the "
                                   "game's files together with your other mods, and you can turn it off. If you don't, it's "
                                   "set aside while your mods are on, and put back when they're all off.",
                                   16, nvgRGB(0xc8, 0xc8, 0xc8), false);
            body->setMarginTop(12);
            pane_->addView(body);
        });
        row->registerClickAction([this](brls::View*) {
            if (!paneFree()) return true;
            flow_->showWorking("Keeping your mods…");
            flow_->setBusy(true);
            auto alive = alive_;
            AppState::get().runFileJob(
                [](mm::Library& lib) { lib.importUnmanagedOutput(AppState::get().game(), "Mods copied by hand"); },
                [this, alive](const std::string& error) {
                    if (!*alive) return;
                    flow_->setBusy(false);
                    if (!error.empty())
                        flow_->showMessage("Couldn't keep them", error, true);
                    else
                        flow_->showMessage("Kept", "They're in My mods now, as \"Mods copied by hand\".", false);
                });
            return true;
        });
        row->updateActionHint(brls::BUTTON_A, "Keep as a mod");
        list_->addView(row);
        if (!first) first = row;
    }

    if (!snap.smmMods.empty()) {
        section("From SimpleModManager · mods/");
        for (const auto& found : snap.smmMods) {
            auto* row = ui::focusRow();
            ui::tappable(row);
            row->addView(ui::label(ui::icon::folder, 24, ui::accent()));
            auto* text = ui::vbox();
            text->setGrow(1);
            text->setShrink(1);
            text->setMarginLeft(12);
            text->addView(ui::label(found.name, 17, ui::text()));
            auto* sub = ui::label("mods/" + found.gameFolder + "/" + found.name, 14, ui::muted());
            sub->setMarginTop(3);
            text->addView(sub);
            row->addView(text);
            bool done = snap.installedKeys.count("smm:" + found.dir.string()) > 0;
            if (done) row->addView(ui::label(ui::icon::check, 22, ui::ok()));
            auto dir = found.dir;
            auto name = found.name;
            row->getFocusEvent()->subscribe([this, name](brls::View*) {
                if (!paneFree()) return;
                clearPane();
                pane_->addView(ui::label(name, 24, ui::text()));
                auto* body = ui::label("A mod set up for SimpleModManager. Press A to install it here: its PATCH1.CPK and "
                                       "other files are merged with your other mods, so they can all be on at once. "
                                       "SimpleModManager's copy is left as it is; turn the mod off there so the two "
                                       "managers don't both write the game's files.",
                                       16, nvgRGB(0xc8, 0xc8, 0xc8), false);
                body->setMarginTop(12);
                pane_->addView(body);
            });
            row->registerClickAction([this, dir, name](brls::View*) {
                if (!paneFree()) return true;
                mm::gb::ModDetails d;
                d.summary.sourceKey = "smm:" + dir.string();
                d.summary.name = name;
                d.summary.author = "SimpleModManager";
                mm::gb::ModFile f;
                f.filename = name;
                f.downloadUrl = "file://" + dir.string();
                f.id = mm::stableId(dir.string());
                f.description = "From SimpleModManager";
                d.files.push_back(f);
                flow_->install(d, f);
                return true;
            });
            row->updateActionHint(brls::BUTTON_A, "Install");
            list_->addView(row);
            if (!first) first = row;
        }
    }

    section("From GameBanana");
    auto* numberRow = ui::focusRow();
    ui::tappable(numberRow, ui::Tap::Act);
    auto* hash = ui::label("#", 24, ui::accent());
    hash->setWidth(24);
    hash->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    numberRow->addView(hash);
    auto* numberText = ui::vbox();
    numberText->setGrow(1);
    numberText->setShrink(1);
    numberText->setMarginLeft(12);
    numberText->addView(ui::label("Enter a mod number", 17, ui::text()));
    auto* numberSub = ui::label("The number at the end of its link", 14, ui::muted());
    numberSub->setMarginTop(3);
    numberText->addView(numberSub);
    numberRow->addView(numberText);
    numberRow->getFocusEvent()->subscribe([this](brls::View*) {
        if (paneFree()) showNumberIntro();
    });
    numberRow->registerClickAction([this](brls::View*) {
        askModNumber();
        return true;
    });
    numberRow->updateActionHint(brls::BUTTON_A, "Enter number");
    list_->addView(numberRow);

    section("From your phone");
    auto* row = ui::focusRow();
    ui::tappable(row, ui::Tap::Act);
    row->addView(ui::label("", 24, ui::accent()));  // smartphone
    auto* text = ui::vbox();
    text->setGrow(1);
    text->setShrink(1);
    text->setMarginLeft(12);
    text->addView(ui::label("Send a link to this Switch", 17, ui::text()));
    auto* sub = ui::label("Paste a download link on your phone", 14, ui::muted());
    sub->setMarginTop(3);
    text->addView(sub);
    row->addView(text);
    row->getFocusEvent()->subscribe([this](brls::View*) {
        if (paneFree()) showLinkIntro();
    });
    row->registerClickAction([this](brls::View*) {
        openLinkScreen();
        return true;
    });
    row->updateActionHint(brls::BUTTON_A, "Start");
    list_->addView(row);
    linkRow_ = row;
    if (!first) first = row;

    if (hadFocus) brls::Application::giveFocus(first);
    if (!files.empty())
        showInboxFile(focusedPath_.empty() ? files.front() : mm::fs::path(focusedPath_));
    else
        showLinkIntro();
#endif
}

void AddModsPage::showInboxFile(const mm::fs::path& path) {
    focusedPath_ = path.string();
    clearPane();
    std::error_code ec;
    if (!mm::fs::exists(path, ec)) return;
    pane_->addView(ui::label(path.filename().string(), 24, ui::text()));
    auto* meta = ui::label(formatSize(mm::fs::file_size(path, ec)) + " · copied to the SD card " + modified(path), 16, ui::muted());
    meta->setMargins(4, 0, 16, 0);
    pane_->addView(meta);
    const auto& game = mm::gameInfo(AppState::get().game()).displayName;
    pane_->addView(ui::label("Press A to unpack it and see what's inside. It installs for " + std::string(game) +
                                 "; you'll pick options and see any clashes next, like any other install. Aemulus packages, "
                                 "PATCH1.CPK files, Atmosphère folders and PC (Reloaded-II) mods all work.",
                             16, nvgRGB(0xc8, 0xc8, 0xc8), false));
    auto* more = ui::label("To add more, copy " + inboxKinds() + " into switch/Compendium/inbox on the SD card, from a PC or over USB/FTP "
                           "(for example with DBI or sys-ftpd). The file stays here after installing; X deletes it.",
                           15, ui::muted(), false);
    more->setMarginTop(14);
    pane_->addView(more);
}

void AddModsPage::installInboxFile(const mm::fs::path& path) {
    if (!paneFree()) return;
    std::error_code ec;
    if (!mm::fs::exists(path, ec)) {
        rebuild();
        return;
    }
    mm::gb::ModDetails d;
    auto name = path.filename().string();
    d.summary.sourceKey = "file:" + name;
    d.summary.name = path.stem().string();
    d.summary.author = "SD card";
    mm::gb::ModFile f;
    f.filename = name;
    f.downloadUrl = "file://" + path.string();
    f.size = static_cast<int64_t>(mm::fs::file_size(path, ec));
    f.id = mm::stableId(path.string() + ":" + std::to_string(f.size));
    f.description = "Copied to the SD card";
    d.files.push_back(f);
    flow_->install(d, f);
}

void AddModsPage::deleteInboxFile(const mm::fs::path& path) {
    auto* dialog = new brls::Dialog("Delete " + path.filename().string() + " from the SD card? Mods already installed from it stay installed.");
    dialog->addButton("Cancel", [] {});
    dialog->addButton("Delete", [this, path] {
        mm::removeTree(path);
        focusedPath_.clear();
        auto alive = alive_;
        brls::sync([this, alive] {  // after the dialog has handed focus back
            if (*alive) rebuild();
        });
    });
    dialog->open();
}

void AddModsPage::showLinkIntro() {
    clearPane();
    pane_->addView(ui::label("Send a link from your phone", 24, ui::text()));
    auto* body = ui::label(
        "Download pages are easier to find and paste on a phone than to type on the Switch. Press A to start: the Switch shows "
        "an address and a QR code to open on your phone (on the same Wi-Fi). Paste a link there and tap Send.\n\n"
        "Works with GameBanana mod pages (Switch or PC), GitHub projects and direct links to .zip, .7z, .rar or .cpk files. "
        "Nothing is installed until you confirm on the Switch.",
        16, nvgRGB(0xc8, 0xc8, 0xc8), false);
    body->setMarginTop(12);
    pane_->addView(body);
}

void AddModsPage::showNumberIntro() {
    clearPane();
    pane_->addView(ui::label("Enter a mod number", 24, ui::text()));
    auto* body = ui::label(
        "Every GameBanana mod page ends in a number, for example gamebanana.com/mods/724536.\n\n"
        "Type that number to open the mod here and pick a file to install.",
        16, nvgRGB(0xc8, 0xc8, 0xc8), false);
    body->setMarginTop(12);
    pane_->addView(body);
}

void AddModsPage::askModNumber() {
    if (!paneFree()) return;
    auto alive = alive_;
    brls::Application::getImeManager()->openForNumber(
        [this, alive](long number) {
            if (!*alive || number <= 0) return;
            openLink("https://gamebanana.com/mods/" + std::to_string(number));
        },
        "GameBanana mod number", "The number at the end of the mod's link", 9);
}

void AddModsPage::openLinkScreen() {
    if (!paneFree()) return;
    auto alive = alive_;
    receivedLink_.clear();
    bool ok = server_.start(
        [this, alive](const std::string& url) {
            brls::sync([this, alive, url] {
                if (!*alive || !server_.running()) return;
                receivedLink_ = url;
                if (!flow_->active()) showLinkScreen();
            });
        },
        [this, alive] {
            brls::sync([this, alive] {
                if (*alive) refreshLinkStatus();
            });
        });
    if (!ok) {
        flow_->showMessage("Couldn't start", server_.error(), true);
        return;
    }
    showLinkScreen();
}

void AddModsPage::showLinkScreen() {
    clearPane();
    auto* box = ui::vbox();
    box->setGrow(1);
    box->setFocusable(true);
    box->setHideHighlight(true);
    ui::tappable(box, ui::Tap::Act);  // a tap opens a received link
    auto* top = ui::hbox();
    top->setAlignItems(brls::AlignItems::FLEX_START);
    top->addView(new QrView("http://" + server_.address() + "/"));
    auto* steps = ui::vbox();
    steps->setMarginLeft(24);
    steps->setGrow(1);
    steps->setShrink(1);
    steps->addView(ui::label("Send a link from your phone", 24, ui::text()));
    auto* s1 = ui::label("1. Connect your phone to the same Wi-Fi.\n2. Scan the code, or open this address:", 16, nvgRGB(0xc8, 0xc8, 0xc8), false);
    s1->setMarginTop(10);
    steps->addView(s1);
    auto* addr = ui::label(server_.address(), 22, ui::accent());  // fits a long address with its code
    addr->setMargins(6, 0, 6, 0);
    steps->addView(addr);
    steps->addView(ui::label("3. Paste a mod link and tap Send.", 16, nvgRGB(0xc8, 0xc8, 0xc8), false));
    top->addView(steps);
    box->addView(top);

    auto* note = ui::label("The address works only while this screen is open. Press B to stop.", 14, ui::muted(), false);
    note->setMarginTop(16);
    box->addView(note);

    auto* card = ui::vbox();
    card->setMarginTop(18);
    card->setPadding(12, 14, 12, 14);
    card->setBackgroundColor(ui::accentDim());
    card->setLineLeft(4);
    card->setLineColor(ui::accent());
    if (receivedLink_.empty()) {
        linkStatus_ = ui::label("", 17, ui::muted(), false);
        card->addView(linkStatus_);
    } else {
        card->addView(ui::label("Link received", 18, ui::text()));
        auto* url = ui::label(receivedLink_, 14, ui::muted(), false);
        url->setMargins(4, 0, 4, 0);
        card->addView(url);
        card->addView(ui::label("Press A to look at it", 15, ui::accent()));
    }
    box->addView(card);

    box->registerAction("Open link", brls::BUTTON_A, [this](brls::View*) {
        if (receivedLink_.empty()) return true;
        openLink(receivedLink_);
        return true;
    });
    box->registerAction("Stop", brls::BUTTON_B, [this](brls::View*) {
        closeLinkScreen();
        ui::tryFocus(linkRow_);
        return true;
    });
    pane_->addView(box);
    brls::Application::giveFocus(box);
    refreshLinkStatus();
    scheduleLinkStatus(linkGen_);
}

// Keep the status line current while this screen is shown (network errors don't announce themselves).
void AddModsPage::scheduleLinkStatus(int gen) {
    auto alive = alive_;
    brls::delay(1000, [this, alive, gen] {
        if (!*alive || gen != linkGen_ || !server_.running()) return;
        refreshLinkStatus();
        scheduleLinkStatus(gen);
    });
}

void AddModsPage::refreshLinkStatus() {
    if (!linkStatus_) return;
    auto error = server_.status();
    if (!error.empty())
        linkStatus_->setText(std::string(ui::icon::warning) + "  " + error);
    else if (server_.visits() > 0)
        linkStatus_->setText("Your phone opened the page. Paste a link there and tap Send.");
    else
        linkStatus_->setText("Waiting for your phone to open the page…\nNothing yet? Make sure both are on the same Wi-Fi (not a guest network).");
}

void AddModsPage::closeLinkScreen() {
    server_.stop();
    receivedLink_.clear();
    showLinkIntro();
}

void AddModsPage::openLink(const std::string& url) {
    flow_->showLoading("Looking at the link…");
    auto alive = alive_;
    auto game = AppState::get().game();
    InstallFlow* flow = flow_.get();
    AppState::get().runNetwork([this, alive, url, game, flow] {
        try {
            auto d = AppState::get().resolveLink(url, game);
            brls::sync([this, alive, d, flow] {
                if (!*alive || flow_.get() != flow || !flow_->active()) return;
                AppState::get().cacheDetails(d);
                flow_->showFilePicker(d);
            });
        } catch (const std::exception& e) {
            std::string err = e.what();
            brls::sync([this, alive, err, flow] {
                if (*alive && flow_.get() == flow && flow_->active()) flow_->showMessage("Can't use that link", err, true);
            });
        }
    });
}


#ifdef __ANDROID__
void AddModsPage::onAndroidStorageFileSelected(const std::string& source) {
    auto* page = activeAddModsPage;
    if (!page) return;
    auto alive = page->alive_;
    brls::sync([page, alive, source] {
        if (!*alive) return;
        mm::fs::path src(source);
        std::string name = src.filename().string();
        // DemoActivity prefixes cached picker files with "<timestamp>_". Restore the
        // document-provider display name before deriving the installed mod name.
        if (src.parent_path().filename() == "compendium-imports") {
            auto separator = name.find('_');
            if (separator != std::string::npos && separator > 0 &&
                std::all_of(name.begin(), name.begin() + separator,
                            [](unsigned char c) { return std::isdigit(c); })) {
                name.erase(0, separator + 1);
            }
        }
        if (!(mm::isSupportedArchiveName(name) || mm::endsWithI(name, ".cpk"))) {
            brls::Application::notify("Unsupported file. Choose ZIP, 7Z, RAR or CPK.");
            return;
        }

        std::error_code ec;
        if (!mm::fs::is_regular_file(src, ec) || ec) {
            brls::Application::notify("The selected archive is no longer available.");
            return;
        }

        mm::gb::ModDetails details;
        details.summary.sourceKey = "file:" + name;
        details.summary.name = mm::fs::path(name).stem().string();
        details.summary.author = "Device storage";
        mm::gb::ModFile file;
        file.filename = name;
        file.downloadUrl = "file://" + src.string();
        file.size = static_cast<int64_t>(mm::fs::file_size(src, ec));
        if (ec) {
            brls::Application::notify("Could not read the selected archive: " + ec.message());
            return;
        }
        file.id = mm::stableId(name + ":" + std::to_string(file.size));
        file.description = "Imported from device storage";
        details.files.push_back(file);
        page->flow_->install(details, file);
    });
}
#endif

}  // namespace app

#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL
Java_com_borealis_demo_DemoActivity_nativeOnStorageFileSelected(
    JNIEnv* env, jobject, jstring path) {
    if (!path) return;
    const char* chars = env->GetStringUTFChars(path, nullptr);
    if (!chars) return;
    app::AddModsPage::onAndroidStorageFileSelected(chars);
    env->ReleaseStringUTFChars(path, chars);
}
#endif
