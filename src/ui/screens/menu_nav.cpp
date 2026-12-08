#include "menu_nav.h"
#include "../ui_helpers.h"

namespace {

constexpr size_t kPageCount = static_cast<size_t>(MenuPage::COUNT);

// Header titles, as the lv_menu pages had them (indexed by MenuPage)
const char* const kTitles[kPageCount] = {
    "Menu", "Info", "Bluetooth", "WiFi", "Display", "Grind Settings", "Hardware board", "Scale", "Logs & Data",
    "Lifetime Stats", "Diagnostics",
};

// One lv_menu_page: width 100% and as high as the free space below the header, flex column with centred children,
// vertical scrolling. The theme gave the page only pad_hor 0 and pad_gap 0 (no card look), so it has no padding,
// no gap, no background and no border. The page also bubbled events to the menu (kept: nothing depends on it).
lv_obj_t* make_column_page(lv_obj_t* parent) {
    lv_obj_t* page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(page, 1);
    lv_obj_set_layout(page, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(page, 0, 0);
    lv_obj_set_style_pad_gap(page, 0, 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_event_bubble(page, true);
    lv_obj_set_hidden(page, true);
    return page;
}

}  // namespace

const char* MenuNav::title(MenuPage page) {
    const size_t index = static_cast<size_t>(page);
    return index < kPageCount ? kTitles[index] : "";
}

void MenuNav::set_frame(lv_obj_t* title_label, lv_obj_t* content) {
    title_label_ = title_label;
    content_ = content;
}

void MenuNav::register_page(MenuPage page, lv_obj_t* panel) {
    const size_t index = static_cast<size_t>(page);
    if (index < kPageCount) panels_[index] = panel;
}

void MenuNav::build_column_pages() {
    if (!content_) return;
    for (size_t i = 0; i < kPageCount; i++) {
        if (!panels_[i]) panels_[i] = make_column_page(content_);
    }
}

bool MenuNav::back() {
    if (at_root()) return false;
    show(MenuPage::ROOT);
    return true;
}

void MenuNav::show(MenuPage page) {
    if (static_cast<size_t>(page) >= kPageCount || !panels_[static_cast<size_t>(page)]) return;
    current_ = page;
    for (size_t i = 0; i < kPageCount; i++) {
        if (panels_[i]) lv_obj_set_hidden(panels_[i], i != static_cast<size_t>(page));
    }
    set_label_text_if_changed(title_label_, title(page));
    if (changed_cb_) changed_cb_(page, changed_ctx_);
}
