#include "gui/ui.h"

#include <Arduino.h>

#include "gui/page_manager.h"
#include "gui/screens/ui_boot_page.h"
#include "gui/screens/ui_home_page.h"
#include "gui/screens/ui_music_page.h"
#include "gui/screens/ui_setting_page.h"
#include "gui/screens/ui_file_browser_page.h"
#include "gui/screens/ui_mono1_selftest_page.h"
#include "gui/screens/ui_spring_test_page.h"
#include "gui/ui_popups.h"
#include "app/settings_app.h"

void gui_init() {
    gui_page_manager_init();

#if MONO1_SELFTEST_ENABLE
    if (!gui_page_manager_register(&ui_spring_test_page_descriptor()) ||
        !gui_page_manager_register(&ui_mono1_selftest_page_descriptor())) {
        Serial.println("[GUI] failed to register MONO1 self-test page");
        abort();
    }
    if (!gui_page_manager_load(UiPage::SpringTest)) {
        Serial.println("[GUI] failed to load Spring test menu");
        abort();
    }
    Serial.println("[GUI] Spring test menu active; fonts/poetry/network tasks disabled");
#else
    GuiPageDescriptor *pages[] = {
        &ui_boot_page_descriptor(),
        &ui_home_page_descriptor(),
        &ui_music_page_descriptor(),
        &ui_setting_page_descriptor(),
        &ui_file_browser_page_descriptor(),
    };
    for (GuiPageDescriptor *page : pages) {
        if (!gui_page_manager_register(page)) {
            Serial.printf("[GUI] failed to register page %s\n", page->name);
            abort();
        }
    }
    if (!gui_page_manager_load(UiPage::Boot)) {
        Serial.println("[GUI] failed to load boot page");
        abort();
    }
    settings_app_init();
    ui_popups_init();
#endif
}
