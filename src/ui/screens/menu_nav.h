#pragma once
// Navigator of the menu pages (chg029-M1). Replaces lv_menu: one page is shown at a time, every other page is hidden.
// The menu is two levels deep (root list -> one sub-page), so "back" is always "show the root list".
#include <lvgl.h>
#include <cstddef>
#include <cstdint>

// Order is the order of MenuScreen::debug_open_page() indices (0 = root list)
enum class MenuPage : uint8_t {
    ROOT,
    INFO,
    BLUETOOTH,
    WIFI,
    DISPLAY_PAGE,  // not DISPLAY: Arduino.h defines that macro
    GRIND,
    BOARD,
    SCALE,
    DATA,
    STATS,
    DIAGNOSTICS,
    COUNT
};

class MenuNav;

// User data of a main-list row: the page a tap opens
struct MenuNavTarget {
    MenuNav* nav;
    MenuPage page;
};

class MenuNav {
public:
    // Called after every page change (also when the page was already shown), as lv_menu's VALUE_CHANGED was
    using PageChangedCb = void (*)(MenuPage page, void* ctx);

    // The root list comes from the EEZ project (menu_main); a page without a registered panel gets a plain
    // scrolling column container under `content` in build_column_pages()
    void set_frame(lv_obj_t* title_label, lv_obj_t* content);
    void register_page(MenuPage page, lv_obj_t* panel);
    // Builds the missing sub-page containers (same look as an lv_menu_page: transparent, no padding, no gap)
    void build_column_pages();
    void set_changed_callback(PageChangedCb cb, void* ctx) { changed_cb_ = cb; changed_ctx_ = ctx; }

    void show_root() { show(MenuPage::ROOT); }
    void open(MenuPage page) { show(page); }
    // Shows the root list and returns true; false when the root list already is the shown page
    bool back();

    MenuPage current() const { return current_; }
    bool at_root() const { return current_ == MenuPage::ROOT; }
    lv_obj_t* panel(MenuPage page) const { return panels_[static_cast<size_t>(page)]; }
    lv_obj_t* current_panel() const { return panel(current_); }
    static const char* title(MenuPage page);

private:
    void show(MenuPage page);

    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_obj_t* panels_[static_cast<size_t>(MenuPage::COUNT)] = {};
    MenuPage current_ = MenuPage::ROOT;
    PageChangedCb changed_cb_ = nullptr;
    void* changed_ctx_ = nullptr;
};
