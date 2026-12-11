#include "browse_page.hpp"

#include <algorithm>

#include "app_state.hpp"
#include "compat.hpp"
#include "install_flow.hpp"
#include "ui.hpp"
#include "runtime_log.hpp"

namespace app {

using mm::gb::ModDetails;
using mm::gb::ModFile;

// Adds a lightweight scroll-position check without changing controller focus handling.
class BrowseScrollFrame : public brls::ScrollingFrame {
public:
    std::function<void()> onScroll;
    std::function<brls::View*()> focusTarget;

    brls::View* getDefaultFocus() override {
        // CENTERED scrolling otherwise asks the content for its first focusable row.
        // Prefer the current descendant, or the remembered selection if focus temporarily
        // rests on the scrolling frame at the old end of the list during pagination.
        auto* current = brls::Application::getCurrentFocus();
        for (auto* view = current; view; view = view->getParent())
            if (view == contentView) return current;

        if (focusTarget) {
            if (auto* target = focusTarget()) return target;
        }
        return brls::ScrollingFrame::getDefaultFocus();
    }

    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override {
        brls::ScrollingFrame::draw(vg, x, y, width, height, style, ctx);

        // The visible right edge is anchored to the viewport, not the scrolling
        // content, so its angle remains fixed while rows move underneath it.
        if (width > 0.0f && height > 0.0f) {
            const float lean = std::min(41.1f, height * 0.0605f);
            const float topEdge = x + width - 31.0f;
            const float bottomEdge = topEdge + lean;
            nvgSave(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, topEdge, y);
            nvgLineTo(vg, x + width, y);
            nvgLineTo(vg, x + width, y + height);
            nvgLineTo(vg, bottomEdge, y + height);
            nvgClosePath(vg);
            nvgFillColor(vg, ui::bg());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, topEdge, y);
            nvgLineTo(vg, bottomEdge, y + height);
            nvgStrokeColor(vg, ui::paper());
            nvgStrokeWidth(vg, 2.0f);
            nvgStroke(vg);
            nvgRestore(vg);
        }
        if (onScroll) onScroll();
    }
};

// ------------------------------------------------------------------ list row

class ModRow : public brls::Box {
public:
    ModRow() {
        setAxis(brls::Axis::ROW);
        setAlignItems(brls::AlignItems::CENTER);
        setFocusable(true);
        setPadding(9, 12, 9, 12);
        setHeight(68);
        setMinHeight(68);
        setShrink(0);  // preserve fixed row height as the detached list grows
        setCornerRadius(2);
        setHighlightCornerRadius(4);
        setBackgroundColor(ui::sidebarBg());
        setLineLeft(4);
        setLineColor(ui::accent());
        setLineBottom(1);
        ui::tappable(this, ui::Tap::SelectOnly);

        thumb = new brls::Image();
        thumb->setDimensions(48, 48);
        thumb->setCornerRadius(24);
        thumb->setBackgroundColor(ui::thumbBg());
        thumb->setScalingType(brls::ImageScalingType::FILL);
        addView(thumb);

        // Fixed width: labels measured while the pane was re-laying out kept stale ellipses.
        auto* text = ui::vbox();
        text->setGrow(1);
        text->setShrink(1);
        text->setMinWidth(0);
        text->setMarginLeft(12);
        textBox = text;
        name = ui::brandUi("", 19, ui::text());
        meta = ui::brandUi("", 14, ui::muted());
        meta->setMarginTop(4);
        text->addView(name);
        text->addView(meta);
        addView(text);

        status = ui::label("", 22, ui::ok());
        status->setWidth(28);
        status->setMarginLeft(8);
        addView(status);
    }

    void draw(NVGcontext* vg, float x, float y, float width, float height,
              brls::Style style, brls::FrameContext* ctx) override {
        brls::Box::draw(vg, x, y, width, height, style, ctx);
        if (width <= 0.0f || height <= 0.0f) return;
        const float lean = std::min(41.1f, height * 0.0605f);
        nvgSave(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + width - lean, y);
        nvgLineTo(vg, x + width, y);
        nvgLineTo(vg, x + width, y + height);
        nvgClosePath(vg);
        nvgFillColor(vg, ui::bg());
        nvgFill(vg);
        nvgRestore(vg);
    }

    void onFocusGained() override {
        brls::Box::onFocusGained();
        if (onFocus) onFocus(row);
    }

    void onLayout() override {
        // Yoga can invoke layout while the row constructor is still creating its children.
        // Do not access child views until both layout-dependent members are ready.
        if (!thumb || !textBox) return;

        // Child sizing is handled by the row's flex layout. Avoid changing child
        // dimensions from inside onLayout(), which can trigger repeated layout passes.
    }

    brls::Image* thumb = nullptr;
    brls::Label* name = nullptr;
    brls::Label* meta = nullptr;
    brls::Label* status = nullptr;
    brls::Box* textBox = nullptr;
    int row = -1;
    int64_t modId = 0;
    std::string sourceKey;
    bool imageLoaded = false;
    std::function<void(int)> onFocus;
};

namespace {

const char* sortTitle(mm::gb::Sort s) {
    switch (s) {
        case mm::gb::Sort::MostDownloaded: return "Most downloaded";
        case mm::gb::Sort::MostLiked: return "Most liked";
        case mm::gb::Sort::Newest: return "Newest";
        case mm::gb::Sort::LatestUpdated: return "Recently updated";
    }
    return "";
}

mm::gb::Sort nextSort(mm::gb::Sort s) {
    switch (s) {
        case mm::gb::Sort::MostDownloaded: return mm::gb::Sort::MostLiked;
        case mm::gb::Sort::MostLiked: return mm::gb::Sort::Newest;
        case mm::gb::Sort::Newest: return mm::gb::Sort::LatestUpdated;
        case mm::gb::Sort::LatestUpdated: return mm::gb::Sort::MostDownloaded;
    }
    return mm::gb::Sort::MostDownloaded;
}

}  // namespace

// ------------------------------------------------------------------ page

BrowsePage::BrowsePage(bool searchMode) : brls::Box(brls::Axis::ROW), searchMode_(searchMode) {
    writeRuntimeLog("INFO", "BROWSE_PAGE", searchMode_ ? "CONSTRUCTOR_BEGIN search=true" : "CONSTRUCTOR_BEGIN search=false");
    // Left: list
    left_ = ui::vbox();
    auto* left = left_;
    left->setWidthPercentage(43);
    left->setMinWidth(300);
    left->setMaxWidth(540);
    left->setShrink(0);
    left->setPadding(20, 6, 0, 10);
    left->setLineRight(0);
    left->setBackgroundColor(ui::bg());

    // Source switch (Browse only): Switch mods / PC mods, changed with L and R.
    if (!searchMode_) {
        tabs_ = ui::hbox();
        tabs_->setMargins(0, 18, 12, 12);
        tabs_->setBackgroundColor(ui::rowBg());
        tabs_->setCornerRadius(4);
        tabs_->setPadding(3, 3, 3, 3);
        const char* names[2] = {"Switch mods", "PC mods (adapted)"};
        for (int i = 0; i < 2; ++i) {
            auto* pill = ui::hbox();
            pill->setGrow(1);
            pill->setHeight(28);
            pill->setCornerRadius(3);
            pill->setJustifyContent(brls::JustifyContent::CENTER);
            tabLabels_[i] = ui::label(names[i], 15, ui::muted());
            pill->addView(tabLabels_[i]);
            pill->addGestureRecognizer(new brls::TapGestureRecognizer(pill, [this, i] {
                if (!AppState::get().installBusy()) setSource(i == 0 ? Source::Switch : Source::Pc);
            }));
            tabs_->addView(pill);
        }
        left->addView(tabs_);
    }

    auto* header = ui::hbox();
    header->setMargins(0, 18, 10, 12);
    header->setLineBottom(2);
    header->setLineColor(ui::accent());
    // The title takes the free space itself; a separate spacer left it measured too narrow.
    // Fixed widths: a label whose text changes after layout keeps its first measurement.
    title_ = ui::brandTitle("", 26, ui::paper());
    title_->setWidthPercentage(72);
    count_ = ui::brandUi("", 15, ui::muted());
    count_->setWidthPercentage(28);
    count_->setHorizontalAlign(brls::HorizontalAlign::RIGHT);
    header->addView(title_);
    header->addView(count_);
    left->addView(header);

    if (searchMode_) {
        // Above the results, so a new search is one press up (X does it from anywhere).
        newSearch_ = ui::focusRow();
        ui::tappable(newSearch_, ui::Tap::Act);
        newSearch_->setMargins(0, 34, 6, 6);
        newSearch_->addView(ui::label(ui::icon::search, 22, ui::accent()));
        auto* l = ui::label("New search", 17, ui::text());
        l->setMarginLeft(12);
        newSearch_->addView(l);
        newSearch_->registerClickAction([this](brls::View*) {
            openSearchKeyboard();
            return true;
        });
        newSearch_->setVisibility(brls::Visibility::GONE);
        left->addView(newSearch_);
    }

    listEmpty_ = ui::vbox();
    listEmpty_->setVisibility(brls::Visibility::GONE);
    listEmpty_->setPadding(0, 18, 0, 6);
    left->addView(listEmpty_);

    // A plain scrolling list: rows are appended as pages arrive, so loading more never
    // moves the user's position (Borealis' RecyclerFrame can only reload everything).
    list_ = ui::vbox();
    list_->setPadding(6, 42, 6, 6);  // clear gutter for the angled paper divider
    auto* browseScroll = new BrowseScrollFrame();
    scroll_ = browseScroll;
    browseScroll->onScroll = [this] { onListScrolled(); };
    browseScroll->focusTarget = [this] { return rowFocus(); };
    scroll_->setGrow(1);
    scroll_->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);  // keep the highlighted mod mid-screen
    scroll_->setContentView(list_);
    left->addView(scroll_);
    // Right: preview / install pane
    pane_ = new ui::PaperPanel();
    pane_->setGrow(1);
    pane_->setPadding(24, 30, 20, 30);
    pane_->setBackgroundColor(nvgRGBA(0, 0, 0, 0));
    pane_->setLineLeft(0);
    paperSpine_ = new ui::PaperSeam();
    auto* paperSpine = paperSpine_;
    sink_ = new ui::FocusSink();
    setGrow(1);
    writeRuntimeLog("INFO", "BROWSE_PAGE", "INSTALL_FLOW_CREATE_BEGIN");
    flow_ = makeFlow();
    writeRuntimeLog("INFO", "BROWSE_PAGE", "INSTALL_FLOW_CREATE_SUCCESS");

    // Page-wide actions (they show in the footer while anything inside has focus).
    if (!searchMode_) {
        registerAction("Source", brls::BUTTON_LB, [this](brls::View*) {
            if (flow_->active()) return false;
            setSource(Source::Switch);
            return true;
        });
        registerAction("Source", brls::BUTTON_RB, [this](brls::View*) {
            if (flow_->active()) return false;
            setSource(Source::Pc);
            return true;
        }, true);
        updateTabs();
    }
    if (!searchMode_)
        registerAction("Sort", brls::BUTTON_Y, [this](brls::View*) {
            if (searchMode_ || flow_->active()) return false;
            sort_ = nextSort(sort_);
            reload();
            return true;
        });
    registerAction("Search", brls::BUTTON_X, [this](brls::View*) {
        if (flow_->active()) return false;
        if (!searchMode_ && onSearch)
            brls::sync(onSearch);  // next frame: it replaces this page (results belong on Search)
        else
            openSearchKeyboard();
        return true;
    });

    writeRuntimeLog("INFO", "BROWSE_PAGE", "LIBRARY_SUBSCRIBE_BEGIN");
    libSub_ = AppState::get().libraryChanged()->subscribe([this] { refreshCells(); });
    writeRuntimeLog("INFO", "BROWSE_PAGE", "LIBRARY_SUBSCRIBE_SUCCESS");

    // Attach the completed view tree only after all page members and callbacks exist.
    writeRuntimeLog("INFO", "BROWSE_PAGE", "ROOT_ATTACH_BEGIN");
    addView(left_);
    addView(paperSpine);
    addView(pane_);
    addView(sink_);
    addView(new ui::MenuAtmosphere(searchMode_ ? 0.41f : 0.29f));
    writeRuntimeLog("INFO", "BROWSE_PAGE", "ROOT_ATTACH_SUCCESS");

    if (searchMode_) {
        updateHeader();
        showEmptyState("Find mods across all sources by name, author or keyword, or enter a mod number.", "Search all sources");
    } else {
        writeRuntimeLog("INFO", "BROWSE_PAGE", "INITIAL_RELOAD_BEGIN");
        reload();
        writeRuntimeLog("INFO", "BROWSE_PAGE", "INITIAL_RELOAD_SUCCESS");
    }
    writeRuntimeLog("INFO", "BROWSE_PAGE", "CONSTRUCTOR_SUCCESS");
}

void BrowsePage::setSource(Source s) {
    if (s == source_) return;
    source_ = s;
    updateTabs();
    reload();
}

void BrowsePage::updateTabs() {
    if (!tabs_) return;
    for (int i = 0; i < 2; ++i) {
        bool on = static_cast<int>(source_) == i;
        auto* pill = static_cast<brls::Box*>(tabLabels_[i]->getParent());
        pill->setBackgroundColor(on ? ui::accent() : nvgRGBA(0, 0, 0, 0));
        tabLabels_[i]->setTextColor(on ? ui::paper() : ui::muted());
    }
}

std::unique_ptr<InstallFlow> BrowsePage::makeFlow() {
    auto flow = std::make_unique<InstallFlow>(pane_, sink_);
    flow->onExit = [this] { backToPreview(); };
    return flow;
}

void BrowsePage::clearPane() {
    ui::parkFocusIfInside(pane_, sink_);
    *previewToken_ = false;  // late image/details callbacks for the old preview must not touch it
    pane_->clearViews();
}

// Shown when the list is empty (nothing found, nothing left after the NSFW filter, or an
// error): a message on the right and a focusable action on the left.
void BrowsePage::showEmptyState(const std::string& message, const std::string& action) {
    ui::parkFocusIfInside(listEmpty_, sink_);
    listEmpty_->clearViews();
    auto* row = ui::focusRow();
    ui::tappable(row, ui::Tap::Act);
    row->addView(ui::label(searchMode_ ? ui::icon::search : ui::icon::browse, 24, ui::accent()));
    auto* l = ui::label(action, 18, ui::text());
    l->setMarginLeft(12);
    row->addView(l);
    row->registerClickAction([this](brls::View*) {
        if (searchMode_)
            openSearchKeyboard();
        else
            reload();
        return true;
    });
    listEmpty_->addView(row);
    listEmpty_->setVisibility(brls::Visibility::VISIBLE);
    scroll_->setVisibility(brls::Visibility::GONE);
    clearPane();
    pane_->addView(ui::label(message, 18, ui::muted(), false));
    if (ui::focusInside(this) || ui::focusParked()) brls::Application::giveFocus(row);
}

BrowsePage::~BrowsePage() {
    *alive_ = false;
    if (previewDelay_) brls::cancelDelay(previewDelay_);
    AppState::get().libraryChanged()->unsubscribe(libSub_);
}


void BrowsePage::onLayout() {
    // Layout can be requested while the constructor is still assembling its child tree.
    if (!left_ || !pane_) return;

    // A two-column preview is useful on landscape/tablet screens, but becomes cramped
    // on narrow portrait displays. Stack the list above the preview below this width.
    const bool stacked = getWidth() < 860.0f;
    if (stacked == stackedLayout_) return;

    stackedLayout_ = stacked;
    setAxis(stacked ? brls::Axis::COLUMN : brls::Axis::ROW);
    if (stacked) {
        if (paperSpine_) { paperSpine_->setWidth(brls::View::AUTO); paperSpine_->setHeight(12); }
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
        if (paperSpine_) { paperSpine_->setWidth(36); paperSpine_->setHeight(brls::View::AUTO); }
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

brls::View* BrowsePage::getDefaultFocus() {
    if (flow_->active()) return pane_->getDefaultFocus();
    if (listEmpty_->getVisibility() == brls::Visibility::VISIBLE) return listEmpty_->getDefaultFocus();
    return rowFocus();
}

brls::View* BrowsePage::rowFocus() {
    if (rows_.empty()) return listEmpty_->getVisibility() == brls::Visibility::VISIBLE ? listEmpty_->getDefaultFocus() : scroll_;
    int row = std::clamp(focusedRow_, 0, static_cast<int>(rows_.size()) - 1);
    return rows_[row];
}

void BrowsePage::updateHeader() {
    if (newSearch_) newSearch_->setVisibility(query_.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
    if (searchMode_)
        title_->setText(query_.empty() ? "Search" : "Results for \"" + query_ + "\"");
    else
        title_->setText(std::string(source_ == Source::Pc ? "PC · " : "") + sortTitle(sort_));
    count_->setText(total_ ? formatCount(total_) + " mods" : "");
}

void BrowsePage::reload() {
    writeRuntimeLog("INFO", "BROWSE_PAGE", "RELOAD_BEGIN");
    ui::parkFocusIfInside(this, sink_);  // the rows and the preview are about to go
    loading_ = false;                    // a reply for the old list is ignored (generation check)
    items_.clear();
    page_ = 0;
    total_ = 0;
    reachedEnd_ = false;
    focusedRow_ = -1;
    lastThumbnailScrollRow_ = -1;
    updateHeader();
    ++generation_;
    rows_.clear();
    list_->clearViews();
    writeRuntimeLog("INFO", "BROWSE_PAGE", "RELOAD_LIST_CLEARED");
    scroll_->setContentOffsetY(0, false);
    writeRuntimeLog("INFO", "BROWSE_PAGE", "LOAD_MORE_CALL_BEGIN");
    loadMore();
    writeRuntimeLog("INFO", "BROWSE_PAGE", "RELOAD_SUCCESS");
}

namespace {
bool isModNumber(const std::string& q) {
    return !q.empty() && q.size() <= 9 && std::all_of(q.begin(), q.end(), [](unsigned char c) { return std::isdigit(c); });
}
}  // namespace

void BrowsePage::loadMore() {
    writeRuntimeLog("INFO", "BROWSE_PAGE", "LOAD_MORE_ENTER");
    if (loading_ || reachedEnd_ || std::chrono::steady_clock::now() < retryAfter_) return;
    if (searchMode_ && query_.empty()) return;
    loading_ = true;
    int page = page_ + 1;
    auto game = AppState::get().game();
    auto sort = sort_;
    auto query = query_;
    bool search = searchMode_;
    bool hideNsfw = AppState::get().settings().hideNsfw;
    auto alive = alive_;
    int gen = generation_;
    if (items_.empty() && !flow_->active()) {
        writeRuntimeLog("INFO", "BROWSE_PAGE", "SPINNER_SETUP_BEGIN");
        clearPane();
        writeRuntimeLog("INFO", "BROWSE_PAGE", "PANE_CLEARED_FOR_SPINNER");
        pane_->addView(new brls::ProgressSpinner());
        writeRuntimeLog("INFO", "BROWSE_PAGE", "SPINNER_SETUP_SUCCESS");
    }
    int64_t gbGame = source_ == Source::Pc ? mm::gameInfo(game).gamebananaPcId : mm::gameInfo(game).gamebananaId;
    writeRuntimeLog("INFO", "BROWSE_PAGE", "NETWORK_SUBMIT_BEGIN");
    AppState::get().runNetwork([=, this] {
        mm::gb::Page result;
        size_t fetched = 0;  // mods on the page before hiding any
        std::string error;
        bool numberLookup = false;  // its errors already say what's wrong
        try {
            if (search && isModNumber(query)) {
                // A GameBanana mod number (the end of its link) goes straight to that mod.
                numberLookup = true;
                auto d = AppState::get().resolveLink("https://gamebanana.com/mods/" + query, game);
                result.mods.push_back(d.summary);
                result.totalCount = 1;
                result.isLast = true;
            } else {
                result = search ? AppState::get().searchGlobal(query, page, game)
                                : AppState::get().gamebanana().list(gbGame, sort, page, 30);
                fetched = result.mods.size();
            }
            if (!fetched) fetched = result.mods.size();
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([=, this] {
            writeRuntimeLog("INFO", "BROWSE_PAGE", "NETWORK_UI_CALLBACK_BEGIN");
            if (!*alive || gen != generation_) return;  // the list was reloaded meanwhile
            loading_ = false;
            if (!error.empty()) {
                if (items_.empty())
                    showEmptyState(numberLookup ? error
                                   : std::string("Couldn't reach any search source") +
                                         ". Check your internet connection.\n\n" + error,
                                   search ? "Search again" : "Try again");
                else
                    retryAfter_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);  // retried on scroll
                return;
            }
            page_ = page;
            total_ = result.totalCount;
            reachedEnd_ = result.isLast || fetched == 0;
            bool wasEmpty = items_.empty();
            size_t firstNew = items_.size();
            for (const auto& m : result.mods)
                if (!(hideNsfw && m.nsfw)) items_.push_back(m);
            updateHeader();
            bool empty = items_.empty();
            if (empty && reachedEnd_) {
                showEmptyState(search ? "No mods found for \"" + query + "\"." : "No mods to show here.",
                               search ? "Search again" : "Reload");
                return;
            }
            scroll_->setVisibility(empty ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
            listEmpty_->setVisibility(brls::Visibility::GONE);
            appendRows(firstNew);
            // The ScrollingFrame content is detached from the normal view tree.
            // Recalculate row geometry and the frame's content bounds as one batch.
            list_->invalidate();
            scroll_->invalidate();
            if (wasEmpty && !empty) {
                focusedRow_ = 0;
                showPreview(0);
                // Take focus only if it was in this page (or parked while it reloaded).
                if (ui::focusInside(this) || ui::focusParked()) brls::Application::giveFocus(rows_[0]);
            }
            // Short pages after filtering: keep going so the list fills up.
            if (!reachedEnd_ && items_.size() < 12) loadMore();
        });
    });
}

void BrowsePage::openSearchKeyboard() {
    auto alive = alive_;
    brls::Application::getImeManager()->openForText(
        [this, alive](std::string text) {
            if (!*alive) return;
            while (!text.empty() && text.back() == ' ') text.pop_back();
            if (text.empty()) return;
            searchMode_ = true;
            query_ = text;
            listEmpty_->setVisibility(brls::Visibility::GONE);
            reload();
        },
        "Search all sources", "Name, author, keyword or mod number", 48, query_);
}

void BrowsePage::appendRows(size_t from) {
    for (size_t i = from; i < items_.size(); ++i) {
        const auto& m = items_[i];
        auto* row = new ModRow();
        row->row = static_cast<int>(i);
        row->modId = m.id;
        row->sourceKey = m.sourceKey;
        row->name->setText(m.name);
        row->meta->setText(m.author + " · " + m.category);
        row->status->setText(AppState::get().snapshot().installedKeys.count(m.sourceKey) ? ui::icon::check : "");
        row->onFocus = [this](int r) { onRowFocused(r); };
        int index = static_cast<int>(i);
        row->registerClickAction([this, index](brls::View*) {
            onRowClicked(index);
            return true;
        });
        row->updateActionHint(brls::BUTTON_A, "Install");
        list_->addView(row);
        rows_.push_back(row);
    }
    updateThumbnails(std::max(focusedRow_, 0));
}

void BrowsePage::updateThumbnails(int around) {
    // Keep textures only for rows near the highlighted one; long lists would otherwise
    // fill the Switch's limited applet memory with thumbnails.
    auto alive = alive_;
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        auto* row = rows_[i];
        bool near = i >= around - 12 && i <= around + 20;
        bool far = i < around - 50 || i > around + 60;
        if (near && !row->imageLoaded) {
            row->imageLoaded = true;
            int64_t id = row->modId;
            int gen = generation_;
            AppState::get().loadImage(row->thumb, items_[i].thumbnailUrl, [this, alive, gen, row, id] {
                return *alive && gen == generation_ && row->imageLoaded && row->modId == id;
            });
        } else if (far && row->imageLoaded) {
            row->imageLoaded = false;
            row->thumb->clear();
        }
    }
}

void BrowsePage::refreshCells() {
    const auto& installed = AppState::get().snapshot().installedKeys;
    for (auto* r : rows_) r->status->setText(installed.count(r->sourceKey) ? ui::icon::check : "");
}

void BrowsePage::onListScrolled() {
    if (flow_->active() || rows_.empty()) return;

    // Load thumbnails around the first visible row even when focus stays on another row.
    // The list has 28 px top padding and fixed 74 px rows.
    constexpr float rowHeight = 74.0f;
    constexpr float topPadding = 28.0f;
    const float offset = std::max(0.0f, scroll_->getContentOffsetY() - topPadding);
    const int firstVisibleRow = static_cast<int>(offset / rowHeight);
    if (firstVisibleRow != lastThumbnailScrollRow_) {
        lastThumbnailScrollRow_ = firstVisibleRow;
        updateThumbnails(firstVisibleRow + 8);
    }

    if (loading_ || reachedEnd_) return;

    // Match the existing controller prefetch window: about 14 rows before the end.
    constexpr float prefetchDistance = 14.0f * rowHeight;
    const float visibleBottom = scroll_->getContentOffsetY() + scroll_->getHeight();
    const float prefetchStart = list_->getHeight() - prefetchDistance;
    if (visibleBottom >= prefetchStart) loadMore();
}

void BrowsePage::onRowFocused(int row) {
    // Moving back into the list abandons an install that hasn't started working yet.
    if (flow_->active() && !flow_->busy()) {
        flow_->onExit = nullptr;
        flow_ = makeFlow();
        focusedRow_ = -1;
    }
    if (flow_->active() || row == focusedRow_) return;
    focusedRow_ = row;
    updateThumbnails(row);
    // Start fetching with more rows still available, so the next page is ready before the list ends.
    if (row >= static_cast<int>(items_.size()) - 14) loadMore();
    if (previewDelay_) brls::cancelDelay(previewDelay_);
    showPreview(row);
}

void BrowsePage::onRowClicked(int row) {
    if (flow_->active() || row < 0 || row >= rowCount()) return;
    auto summary = items_[row];
    *previewToken_ = false;
    if (auto d = AppState::get().cachedDetails(summary.sourceKey)) {
        flow_->showFilePicker(*d);
        return;
    }
    flow_->showLoading("Loading files…");
    auto alive = alive_;
    // Ignore the reply if the user moved on (another A press, or left this flow).
    int token = ++clickToken_;
    InstallFlow* flow = flow_.get();
    auto current = [this, alive, token, flow] { return *alive && token == clickToken_ && flow_.get() == flow && flow_->active(); };
    AppState::get().runNetwork([=, this] {
        try {
            auto d = AppState::get().fetchDetails(summary);
            brls::sync([=, this] {
                if (!current()) return;
                AppState::get().cacheDetails(d);
                flow_->showFilePicker(d);
            });
        } catch (const std::exception& e) {
            std::string err = e.what();
            brls::sync([=, this] {
                if (current()) flow_->showMessage("Couldn't load this mod", err, true);
            });
        }
    });
}

// ------------------------------------------------------------------ preview pane

void BrowsePage::backToPreview() {
    int row = focusedRow_;
    if (row >= 0 && row < rowCount()) {
        focusedRow_ = row;  // set before showPreview: the preview only fills in for the focused row
        showPreview(row);
    } else {
        clearPane();
    }
    ui::tryFocus(rowFocus());
}

void BrowsePage::showPreview(int row) {
    if (row < 0 || row >= rowCount()) return;
    const auto summary = items_[row];
    clearPane();
    auto token = std::make_shared<bool>(true);
    previewToken_ = token;

    // Everything scrolls together: move right into the pane to read the whole description.
    auto* content = ui::vbox();
    content->setPadding(0, 22, 20, 0);  // right: keep text clear of the scroll bar
    auto* scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    scroll->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);
    scroll->setContentView(content);
    pane_->addView(scroll);
    content->registerAction("Back to list", brls::BUTTON_B, [this](brls::View*) {
        ui::tryFocus(rowFocus());
        return true;
    });
    content->registerAction("Install", brls::BUTTON_A, [this](brls::View*) {
        onRowClicked(focusedRow_);
        return true;
    });

    auto* heroFrame = ui::vbox();
    heroFrame->setPadding(4, 4, 4, 4);
    heroFrame->setBackgroundColor(ui::accentDim());
    heroFrame->setCornerRadius(5);
    heroFrame->setMarginBottom(10);
    content->addView(heroFrame);
    auto* hero = new ui::AspectImage();
    hero->setWidthPercentage(100);
    hero->setCornerRadius(3);
    hero->setBackgroundColor(ui::thumbBg());
    // The view and its frame follow the decoded thumbnail ratio; FIT remains unchanged.
    hero->setScalingType(brls::ImageScalingType::FIT);
    hero->setClipsToBounds(true);
    heroFrame->addView(hero);
    auto alive = alive_;
    auto key = summary.sourceKey;
    // Only for this preview, while it's on screen (it may be rebuilt for the same mod).
    auto wanted = [alive, token] { return *alive && *token; };
    AppState::get().loadImage(hero, summary.thumbnailUrl, wanted);

    auto* profileCard = ui::vbox();
    profileCard->setPadding(14, 16, 14, 16);
    profileCard->setBackgroundColor(ui::sidebarBg());
    profileCard->setCornerRadius(4);
    profileCard->setLineLeft(4);
    profileCard->setLineColor(ui::accent());
    profileCard->setMarginTop(6);
    content->addView(profileCard);
    profileCard->addView(ui::brandLabel("MOD PROFILE", 16, ui::accent()));

    auto* titleRow = ui::hbox();
    titleRow->setMarginTop(5);
    titleRow->setMinHeight(38);
    auto* name = ui::brandTitle(summary.name, 30, ui::text());
    name->setShrink(1);
    titleRow->addView(name);
    titleRow->addView(ui::grow());
    if (summary.sourceKey.rfind("gb:", 0) == 0) {  // other sources have no likes
        auto* likes = ui::label(std::string(ui::icon::heart) + " " + formatCount(summary.likes), 16, ui::muted());
        likes->setShrink(0);
        likes->setMarginLeft(12);
        titleRow->addView(likes);
    }
    profileCard->addView(titleRow);
    auto* meta = ui::brandUi("by " + summary.author + " · " + summary.category, 17, ui::muted());
    meta->setMarginTop(6);
    profileCard->addView(meta);

    // Touchscreen actions are explicit controls: install follows the same file-picker
    // flow as controller A, while Back returns focus to the selected mod in the list.
    auto* actions = ui::hbox();
    actions->setMarginTop(18);
    actions->setMarginBottom(10);

    auto* installAction = ui::focusRow();
    installAction->setGrow(1);
    installAction->setHeight(48);
    installAction->setPadding(10, 14, 10, 14);
    installAction->setBackgroundColor(ui::accent());
    ui::tappable(installAction, ui::Tap::Act);
    installAction->addView(ui::brandLabel(ui::icon::add, 22, ui::paper()));
    auto* installLabel = ui::brandTitle("INSTALL", 19, ui::paper());
    installLabel->setMarginLeft(10);
    installAction->addView(installLabel);
    installAction->registerClickAction([this](brls::View*) {
        onRowClicked(focusedRow_);
        return true;
    });
    actions->addView(installAction);

    content->addView(actions);

    auto* body = ui::vbox();
    body->setMarginTop(14);
    body->addView(new brls::ProgressSpinner());
    content->addView(body);

    ModRow* listRow = row < static_cast<int>(rows_.size()) ? rows_[row] : nullptr;
    int gen = generation_;
    auto rowWanted = [this, alive, gen, listRow, key] { return *alive && gen == generation_ && listRow->sourceKey == key; };
    auto fill = [body, hero, wanted, key, listRow, rowWanted](const ModDetails& d) {
        if (!wanted()) return;
        body->clearViews();
        auto& st = AppState::get();
        auto game = st.game();
        const auto& installed = st.gameVersion(game);
        if (!d.screenshotUrls.empty()) st.loadImage(hero, d.screenshotUrls[0], wanted);
        (void)rowWanted;

        body->addView(ui::brandLabel("INSTALL DETAILS", 17, ui::accent()));
        auto line = [body](const std::string& text, NVGcolor color) {
            auto* card = ui::hbox();
            card->setPadding(9, 11, 9, 11);
            card->setBackgroundColor(ui::rowBg());
            card->setCornerRadius(3);
            card->setLineLeft(3);
            card->setLineColor(color);
            card->setMarginBottom(7);
            auto* l = ui::label(text, 16, color, false);
            l->setGrow(1);
            l->setShrink(1);
            card->addView(l);
            body->addView(card);
        };
        if (st.snapshot().installedKeys.count(key)) line(std::string(ui::icon::check) + "  Installed", ui::ok());
        if (d.summary.gameId && d.summary.gameId == mm::gameInfo(game).gamebananaPcId)
            line(std::string(ui::icon::pc) + "  A PC mod: its files are adapted for the Switch when installed", ui::accent());
        if (st.pendingFor(key)) line(std::string(ui::icon::file) + "  Downloaded, not installed yet: press A to finish", ui::accent());

        bool anyMatch = false;
        bool versionWordIsMod = modUsesVersionWord(d, game);
        for (const auto& f : d.files) {
            anyMatch |= noteFor(f, game, installed, versionWordIsMod).matches;
        }
        if (d.files.empty()) {
            line("No downloadable files", ui::warn());
        } else if (anyMatch) {
            line(std::string(ui::icon::check) + "  Has a file for your game" + (installed.empty() ? std::string() : " (v" + installed + ")"), ui::ok());
        } else {
            auto named = mm::mentionedGameVersions(d.descriptionHtml, game, true);
            if (!installed.empty() && mm::checkCompat(installed, named) == mm::Compat::Mismatch)
                line(std::string(ui::icon::warning) + "  Mentions game v" + named.front() + ", you have v" + installed, ui::warn());
        }
        line(std::to_string(d.files.size()) + (d.files.size() == 1 ? " file" : " files") +
                 (key.rfind("gb:", 0) == 0 ? " · " + formatCount(d.downloads) + " downloads" : std::string()),
             ui::muted());

        // Full description, one focusable chunk per paragraph so it can be scrolled through.
        auto paras = paragraphs(stripHtml(d.descriptionHtml, 12000));
        if (paras.size() > 1) line("Use the right direction to read the full description", ui::muted());
        for (size_t i = 0; i < paras.size(); ++i) {
            auto* chunk = ui::vbox();
            chunk->setFocusable(true);
            chunk->setHideHighlightBackground(true);
            chunk->setHighlightPadding(4);
            chunk->setMarginTop(i == 0 ? 10 : 8);
            chunk->addView(ui::label(paras[i], 16, nvgRGB(0xc8, 0xc8, 0xc8), false));
            body->addView(chunk);
        }
    };

    if (auto d = AppState::get().cachedDetails(key)) {
        fill(*d);
        return;
    }
    // Debounce: only fetch if the user stays on this row for a moment.
    previewDelay_ = brls::delay(250, [this, alive, summary, fill, wanted] {
        // (the debounce: only fetch if the preview is still showing this mod)
        if (!*alive) return;
        previewDelay_ = 0;
        if (!wanted()) return;
        AppState::get().runNetwork([alive, summary, fill] {
            try {
                auto d = AppState::get().fetchDetails(summary);
                brls::sync([alive, d, fill] {
                    if (!*alive) return;
                    AppState::get().cacheDetails(d);
                    fill(d);
                });
            } catch (const std::exception& e) {
                brls::Logger::warning("details {} failed: {}", summary.sourceKey, e.what());
            }
        });
    });
}

}  // namespace app
