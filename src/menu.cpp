#include "menu.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <bcm2835.h>
#include <dirent.h>

// Function declarations (defined later in file but declared here)
extern FILE* g_current_file;

// OLED instance (defined in main.cpp)
extern OledDriver oled;

// Menu configuration flags from config.h
extern bool g_menu_show_status;
extern bool g_menu_show_origin;
extern bool g_menu_show_limits;
extern bool g_menu_show_files;
extern bool g_menu_show_axes;
extern bool g_menu_show_feedrate;
extern bool g_menu_autoscroll_enable;
extern int   g_menu_autoscroll_delay;

// Menu handler declarations
void menu_handle_home_axes(void);
void menu_handle_set_origin(void);
void menu_handle_load_file(void);
void menu_handle_status(void);
void menu_handle_config(void);
void menu_handle_exit(void);

// Main menu items - using function pointers from above declarations
// Visibility is controlled by the menu system based on config flags
MenuItem g_main_items[] = {
    {"Home Axes",       menu_handle_home_axes,     true},
    {"Set Origin",      menu_handle_set_origin,    true},
    {"Load NC File",    menu_handle_load_file,     true},
    {"Status",          menu_handle_status,        true},
    {"Config",          menu_handle_config,        true},
    {"Exit",            menu_handle_exit,          true}
};

// Menu state - initialized in menu_init()
Menu g_menu;
bool g_menu_running = false;

// Submenu files items
MenuItem g_files_items[] = {
    {"gcode_drilling.txt",   nullptr, true},
    {"gcode_traces_cutting.txt", nullptr, true},
    {"gcode_all_traces_v2.txt", nullptr, true},
    {"gcode_bottom_layer.txt", nullptr, true},
    {"Back",                nullptr, true}
};

// Submenu axes items
MenuItem g_axes_items[] = {
    {"X Axis",      nullptr, true},
    {"Y Axis",      nullptr, true},
    {"Z Axis",      nullptr, true},
    {"Back",        nullptr, true}
};

// Submenu feedrate items
MenuItem g_feedrate_items[] = {
    {"100 mm/min",   nullptr, true},
    {"500 mm/min",   nullptr, true},
    {"1000 mm/min",  nullptr, true},
    {"2000 mm/min",  nullptr, true},
    {"Back",         nullptr, true}
};

// File list from nc_files directory
const char* g_file_list[] = {
    "gcode_drilling.txt",
    "gcode_traces_cutting.txt",
    "gcode_all_traces_v2.txt",
    "gcode_all_traces_v3.txt",
    "gcode_bottom_layer.txt",
    "gcode_bottom_layer_v2.txt",
    "gcode_bottom_layer_v3.txt",
    "gcode_traces_cutting_v2.txt",
    "gcode_traces_cutting_v3.txt",
    "Back"
};

void menu_init(void) {
    // Asignar la tabla de items real al menu principal
    g_menu.title = "CNC Controller";
    g_menu.items = g_main_items;
    g_menu.count = (int)(sizeof(g_main_items) / sizeof(g_main_items[0]));
    g_menu.selected = 0;
    printf("Menu system initialized (%d items)\n", g_menu.count);
}

void menu_draw_main(void) {
    oled.clear();
    // Draw menu items using OLED print
    oled.print("CNC Controller Menu", 0, 0);
    for (int i = 0; i < g_menu.count; i++) {
        oled.print(i == g_menu.selected ? "> " : "  ", 0, i * 8 + 16);
        oled.print(g_menu.items[i].label, 8, i * 8 + 16);
    }
    oled.update();
}

void menu_draw_submenu(const char** items, int count, int selected) {
    oled.clear();
    for (int i = 0; i < count; i++) {
        oled.print(i == selected ? "> " : "  ", 0, i * 8);
        oled.print(items[i], 8, i * 8);
    }
    oled.update();
}

void menu_handle_selection(int item_id) {
    if (item_id < 0 || item_id >= g_menu.count) return;
    
    MenuItem* item = &g_menu.items[item_id];
    
    if (!item->enabled) return;
    
    printf("Menu selection: %s\n", item->label);
    
    if (item->action) {
        item->action();
    }
    // After action, redraw menu
    menu_draw_main();
}

void menu_run(void) {
    g_menu_running = true;
    
    while (g_menu_running) {
        menu_draw_main();
        
        // Read input - in real implementation this would read from GPIO
        // For now, simulate with keyboard
        int ch = getchar();
        
        switch (ch) {
            case 'w': // Up
            case 'K': // Up (alternative)
                if (g_menu.selected > 0) {
                    g_menu.selected--;
                }
                break;
            case 's': // Down
            case 'J': // Down (alternative)
                if (g_menu.selected < g_menu.count - 1) {
                    g_menu.selected++;
                }
                break;
            case '\n': // Enter
            case ' ': // Select
                menu_handle_selection(g_menu.selected);
                break;
            case 27: // Esc
                g_menu_running = false;
                break;
        }
    }
    
    printf("Menu exited\n");
}

void menu_set_enabled(const char* label, bool enabled) {
    for (int i = 0; i < g_menu.count; i++) {
        if (strcmp(g_menu.items[i].label, label) == 0) {
            g_menu.items[i].enabled = enabled;
            break;
        }
    }
}

int menu_get_selected(void) {
    return g_menu.selected;
}

void menu_show_message(const char* message) {
    oled.clear();
    oled.print(message, 0, 20);
    oled.update();
}

void menu_show_files_submenu(void) {
    menu_draw_submenu(g_file_list, sizeof(g_file_list)/sizeof(const char*), g_menu.selected);
}

void menu_show_axes_submenu(void) {
    menu_draw_submenu((const char**)g_axes_items, sizeof(g_axes_items)/sizeof(MenuItem), g_menu.selected);
}

void menu_show_feedrate_submenu(void) {
    menu_draw_submenu((const char**)g_feedrate_items, sizeof(g_feedrate_items)/sizeof(MenuItem), g_menu.selected);
}

int menu_process_input(int input) {
    // Process GPIO input or keyboard
    switch (input) {
        case 1: // Up
            if (g_menu.selected > 0) {
                g_menu.selected--;
                return 1;
            }
            return 0;
        case 2: // Down
            if (g_menu.selected < g_menu.count - 1) {
                g_menu.selected++;
                return 1;
            }
            return 0;
        case 3: // Select/Enter
            menu_handle_selection(g_menu.selected);
            return 1;
        case 4: // Back/Escape
            return -1; // Signal to exit submenu
        default:
            return 0;
    }
}

bool menu_is_running(void) {
    return g_menu_running;
}

void menu_set_running(bool running) {
    g_menu_running = running;
}

void menu_cleanup(void) {
    g_menu_running = false;
    printf("Menu cleanup\n");
}

// Menu handler definitions - must come after g_main_items is defined
void menu_handle_home_axes(void) {
    printf("Homing all axes...\n");
    limits_home_all();
    oled.clear();
    oled.print("Homing complete", 0, 20);
    oled.update();
    bcm2835_delay(1000);
    menu_draw_main();
}

void menu_handle_set_origin(void) {
    printf("Setting origin at current position\n");
    gcode_parser_set_position(0, 0, 0);
    oled.clear();
    oled.print("Origin set at 0,0,0", 0, 20);
    oled.update();
    bcm2835_delay(1000);
    menu_draw_main();
}

void menu_handle_load_file(void) {
    printf("Loading NC file...\n");
    menu_show_files_submenu();
    
    // In real implementation, would wait for file selection
    // For now, just load the first file
    // gcode_parser_process_file("nc_files/gcode_drilling.txt");
    
    oled.clear();
    oled.print("File loading...", 0, 20);
    oled.update();
    bcm2835_delay(1000);
    menu_draw_main();
}

void menu_handle_status(void) {
    char buf[32];
    
    // Get position from gcode parser
    float x, y, z;
    gcode_parser_get_position(&x, &y, &z);
    
    oled.clear();
    oled.print("X:", 0, 0);
    snprintf(buf, sizeof(buf), "%.1f", x);
    oled.print(buf, 20, 0);
    
    oled.print("Y:", 0, 8);
    snprintf(buf, sizeof(buf), "%.1f", y);
    oled.print(buf, 20, 8);
    
    oled.print("Z:", 0, 16);
    snprintf(buf, sizeof(buf), "%.1f", z);
    oled.print(buf, 20, 16);
    
    // Show status
    snprintf(buf, sizeof(buf), "Status: %s", 
        stepper_any_moving() ? "MOVING" : "IDLE");
    oled.print(buf, 0, 32);
    
    // Show limit status
    bool min_x = limits_min_triggered(0);
    bool max_x = limits_max_triggered(0);
    oled.print(min_x ? "X-min TRIG" : "X-min OK", 0, 40);
    oled.print(max_x ? "X-max TRIG" : "X-max OK", 0, 48);
    
    oled.update();
    
    bcm2835_delay(2000);
    menu_draw_main();
}

void menu_handle_config(void) {
    printf("Config menu - not fully implemented\n");
    oled.clear();
    oled.print("Config menu", 0, 20);
    oled.update();
    bcm2835_delay(1000);
    menu_draw_main();
}

void menu_handle_exit(void) {
    printf("Exiting...\n");
    g_menu_running = false;
    if (g_current_file) {
        fclose(g_current_file);
        g_current_file = nullptr;
    }
    stepper_set_enable(false);
    oled.clear();
    oled.update();
    bcm2835_close();
}