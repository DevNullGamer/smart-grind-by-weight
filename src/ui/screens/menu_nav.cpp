#include "menu_nav.h"
#include "../ui_helpers.h"

namespace {

constexpr size_t kPageCount = static_cast<size_t>(MenuPage::COUNT);

// Header titles, as the lv_menu pages had them (indexed by MenuPage)
const char* const kTitles[kPageCount] = {
    "Menu", "Info", "Bluetooth", "WiFi", "Display", "Grind Settings", "Hardware board", "Scale", "Logs & Data",
    "Lifetime Stats", "Diagnostics",
};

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
