#ifndef _MENU_H_
#define _MENU_H_

#include <stdint.h>
#include <stdbool.h>
#include "oled_driver.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "gcode.h"

// Menu item structure
typedef struct {
    const char* label;
    void (*action)(void);
    bool enabled;
} MenuItem;

// Main menu structure
typedef struct {
    const char* title;
    MenuItem* items;
    int count;
    int selected;
} Menu;

// Main menu items
enum MainMenuItems {
    MENU_HOME_AXES,
    MENU_SET_ORIGIN,
    MENU_LOAD_FILE,
    MENU_STATUS,
    MENU_CONFIG,
    MENU_EXIT
};

// Submenu configurations
enum SubMenuIds {
    SUBMENU_FILES,
    SUBMENU_AXES,
    SUBMENU_FEEDRATE
};

// Initialize menu system
void menu_init(void);

// Draw main menu
void menu_draw_main(void);

// Draw submenu
void menu_draw_submenu(enum SubMenuIds id);

// Handle menu selection
void menu_handle_selection(int item_id);

// Run main menu loop
void menu_run(void);

// Set menu item enabled
void menu_set_enabled(const char* label, bool enabled);

// Get current menu state
int menu_get_selected(void);

// Show message on OLED
void menu_show_message(const char* message);

// Show file list submenu
void menu_show_files_submenu(void);

// Show axes config submenu
void menu_show_axes_submenu(void);

// Show feedrate submenu
void menu_show_feedrate_submenu(void);

// Process menu input (encoder/button)
int menu_process_input(int input);

// Cleanup menu
void menu_cleanup(void);

// Check/set whether the menu loop is running
bool menu_is_running(void);
void menu_set_running(bool running);

#endif // _MENU_H_