#include "gcode.h"
#include "limits.h"
#include "stepper.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

// Static state
static GcodeParserState g_parser = {0, false, true}; // Default absolute, position at 0
FILE* g_current_file = nullptr;
static char g_line_buffer[256];

// G-code word parsing parameters
static float g_words[26]; // A-Z words

// Initialize G-code parser
void gcode_parser_init(void) {
    g_parser.x = 0;
    g_parser.y = 0;
    g_parser.z = 0;
    g_parser.initialized = true;
    g_parser.absolute = true;
    memset(g_words, 0, sizeof(g_words));
    printf("G-code parser initialized\n");
}

// Parse a G-code line
bool gcode_parser_parse_line(const char* line, GcodeCommand* cmd) {
    if (!line || !cmd) return false;
    
    // Clear command
    memset(cmd, 0, sizeof(GcodeCommand));
    
    // Make a copy to modify
    char buf[256];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    
    // Remove comments (anything after semicolon)
    char* comment = strchr(buf, ';');
    if (comment) *comment = '\0';
    
    // Trim leading whitespace
    char* p = buf;
    while (*p && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    
    if (!*p) return false;
    
    // Parse words
    memset(g_words, 0, sizeof(g_words));
    
    while (*p) {
        // Skip whitespace
        while (*p && (*p == ' ' || *p == '\t')) p++;
        if (!*p) break;
        
        // Get the letter
        char letter = toupper(*p);
        p++;
        
        // Get the value (number after letter)
        char val_buf[32] = {0};
        int vi = 0;
        
        // Handle negative sign
        bool negative = false;
        if (*p == '-') {
            negative = true;
            p++;
        }
        
        // Collect digits and decimal point
        while (*p && (*p >= '0' && *p <= '9' || *p == '.' || *p == '-')) {
            if (vi < 31) {
                val_buf[vi++] = *p;
            }
            p++;
        }
        val_buf[vi] = '\0';
        
        if (vi > 0) {
            float val = atof(val_buf);
            if (negative) val = -val;
            g_words[letter - 'A'] = val;
        }
    }
    
    // Extract command from parsed words
    cmd->g_code = (uint8_t)g_words['G' - 'A'];
    cmd->m_code = (uint8_t)g_words['M' - 'A'];
    cmd->x = g_words['X' - 'A'];
    cmd->y = g_words['Y' - 'A'];
    cmd->z = g_words['Z' - 'A'];
    cmd->e = g_words['E' - 'A'];
    cmd->f = g_words['F' - 'A'];
    
    // Set modal values from parsing
    if (cmd->g_code == 90 || cmd->g_code == 91) {
        g_parser.absolute = (cmd->g_code == 90);
    }
    
    return true;
}

// Execute a parsed G-code command
bool gcode_parser_execute(GcodeCommand cmd) {
    // Handle based on G/M code
    switch (cmd.g_code) {
        case 0:  // G00 - Rapid positioning
            return gcode_handle_g00(cmd);
        case 1:  // G01 - Linear interpolation
            return gcode_handle_g01(cmd);
        case 2:  // G02 - Circular interpolation CW
        case 3:  // G03 - Circular interpolation CCW
            printf("G%d not fully implemented yet\n", cmd.g_code);
            return false;
        case 28: // G28 - Return to home position
            return gcode_handle_g28(cmd);
        case 90: // G90 - Absolute positioning
            g_parser.absolute = true;
            printf("G90: Absolute positioning\n");
            return true;
        case 91: // G91 - Incremental positioning
            g_parser.absolute = false;
            printf("G91: Incremental positioning\n");
            return true;
        default:
            printf("G%d not handled\n", cmd.g_code);
            return false;
    }
}

// Process NC file
bool gcode_parser_process_file(const char* filename) {
    if (!filename) return false;
    
    // Close any existing file
    if (g_current_file) {
        fclose(g_current_file);
        g_current_file = nullptr;
    }
    
    g_current_file = fopen(filename, "r");
    if (!g_current_file) {
        printf("Error: Cannot open file %s\n", filename);
        return false;
    }
    
    printf("Processing file: %s\n", filename);
    
    // Home axes at start
    limits_home_all();
    
    // Process line by line
    char line[256];
    GcodeCommand cmd;
    
    while (fgets(line, sizeof(line), g_current_file)) {
        // Parse the line
        if (!gcode_parser_parse_line(line, &cmd)) {
            continue; // Skip empty/invalid lines
        }
        
        // Check for limit switches before moving
        if (limits_any_triggered() && cmd.g_code == 1) { // G01 only
            printf("Limit switch triggered, pausing\n");
            break;
        }
        
        // Execute the command
        bool result = gcode_parser_execute(cmd);
        
        if (!result) {
            printf("Unrecognized G-code: G%d M%d\n", cmd.g_code, cmd.m_code);
        }
    }
    
    // End of file
    fclose(g_current_file);
    g_current_file = nullptr;
    
    // Return to origin
    printf("File complete, returning to origin\n");
    
    return true;
}

// Read next line from file
bool gcode_parser_get_next_line(const char* filename, char* buffer, int max_len) {
    if (!g_current_file) return false;
    
    if (fgets(buffer, max_len, g_current_file)) {
        // Remove trailing newline
        int len = strlen(buffer);
        if (len > 0 && buffer[len-1] == '\n') {
            buffer[len-1] = '\0';
        }
        if (len > 0 && buffer[len-1] == '\r') {
            buffer[len-1] = '\0';
        }
        return true;
    }
    return false;
}

// Set current position
void gcode_parser_set_position(float x, float y, float z) {
    g_parser.x = x;
    g_parser.y = y;
    g_parser.z = z;
}

// Get current position
void gcode_parser_get_position(float* x, float* y, float* z) {
    if (x) *x = g_parser.x;
    if (y) *y = g_parser.y;
    if (z) *z = g_parser.z;
}

// Handle G-code word
bool gcode_parser_parse_word(const char* word, float* value) {
    if (!word || !value) return false;
    
    // Skip leading spaces
    const char* p = word;
    while (*p && (*p == ' ' || *p == '\t')) p++;
    
    if (!*p) return false;
    
    // Get the letter
    char letter = toupper(*p);
    p++;
    
    // Get the value
    char val_buf[32] = {0};
    int vi = 0;
    
    // Handle negative sign
    bool negative = false;
    if (*p == '-') {
        negative = true;
        p++;
    }
    
    // Collect digits and decimal point
    while (*p && (*p >= '0' && *p <= '9' || *p == '.')) {
        if (vi < 31) {
            val_buf[vi++] = *p;
        }
        p++;
    }
    val_buf[vi] = '\0';
    
    if (vi > 0) {
        *value = (float)atof(val_buf);
        if (negative) *value = -*value;
        return true;
    }
    return false;
}

// G-code handlers

bool gcode_handle_g00(GcodeCommand cmd) {
    // Rapid positioning - move to position quickly
    float target_x = cmd.x;
    float target_y = cmd.y;
    float target_z = cmd.z;
    
    // Use absolute or incremental based on modal
    if (!g_parser.absolute) {
        target_x = g_parser.x + target_x;
        target_y = g_parser.y + target_y;
        target_z = g_parser.z + target_z;
    }
    
    // Clamp to travel limits
    if (target_x < 0) target_x = 0;
    if (target_x > cnf.x_max_travel) target_x = cnf.x_max_travel;
    if (target_y < 0) target_y = 0;
    if (target_y > cnf.y_max_travel) target_y = cnf.y_max_travel;
    if (target_z < 0) target_z = 0;
    if (target_z > cnf.z_max_travel) target_z = cnf.z_max_travel;
    
    // Move axes
    stepper_move_x_mm(target_x);
    stepper_move_y_mm(target_y);
    stepper_move_z_mm(target_z);
    
    // Update position
    g_parser.x = target_x;
    g_parser.y = target_y;
    g_parser.z = target_z;
    
    printf("G00: Move to X=%.2f Y=%.2f Z=%.2f\n", target_x, target_y, target_z);
    return true;
}

bool gcode_handle_g01(GcodeCommand cmd) {
    // Linear interpolation - controlled move
    float target_x = cmd.x;
    float target_y = cmd.y;
    float target_z = cmd.z;
    float feed_rate = cmd.f;
    
    // Use feed rate if specified, otherwise use default
    if (feed_rate <= 0) feed_rate = DEFAULT_FEED_RATE;
    
    // Use absolute or incremental based on modal
    if (!g_parser.absolute) {
        target_x = g_parser.x + target_x;
        target_y = g_parser.y + target_y;
        target_z = g_parser.z + target_z;
    }
    
    // Clamp to travel limits
    if (target_x < 0) target_x = 0;
    if (target_x > cnf.x_max_travel) target_x = cnf.x_max_travel;
    if (target_y < 0) target_y = 0;
    if (target_y > cnf.y_max_travel) target_y = cnf.y_max_travel;
    if (target_z < 0) target_z = 0;
    if (target_z > cnf.z_max_travel) target_z = cnf.z_max_travel;
    
    // Calculate stepper moves
    stepper_move_x_mm(target_x);
    stepper_move_y_mm(target_y);
    stepper_move_z_mm(target_z);
    
    // Update position
    g_parser.x = target_x;
    g_parser.y = target_y;
    g_parser.z = target_z;
    
    printf("G01: Move to X=%.2f Y=%.2f Z=%.2f F=%.1f\n", target_x, target_y, target_z, feed_rate);
    return true;
}

bool gcode_handle_g28(GcodeCommand cmd) {
    // Return to home position - go to limit switches
    printf("G28: Returning to home position\n");
    
    // Move X to min limit
    stepper_move_x_mm(0);
    // Move Y to min limit
    stepper_move_y_mm(0);
    // Move Z to max (or safe) position
    stepper_move_z_mm(cnf.z_max_travel);
    
    g_parser.x = 0;
    g_parser.y = 0;
    g_parser.z = cnf.z_max_travel;
    
    return true;
}

bool gcode_handle_m03(GcodeCommand cmd) {
    // Spindle on clockwise
    printf("M03: Spindle on CW\n");
    // TODO: Implement spindle control
    return true;
}

bool gcode_handle_m05(GcodeCommand cmd) {
    // Spindle off
    printf("M05: Spindle off\n");
    // TODO: Implement spindle control
    return true;
}

bool gcode_handle_m30(GcodeCommand cmd) {
    // Program end
    printf("M30: Program end\n");
    // Reset position
    g_parser.x = 0;
    g_parser.y = 0;
    g_parser.z = 0;
    // Close file if open
    if (g_current_file) {
        fclose(g_current_file);
        g_current_file = nullptr;
    }
    return true;
}

bool gcode_handle_m00(GcodeCommand cmd) {
    // Program stop
    printf("M00: Program stop\n");
    return true;
}

bool gcode_handle_m18(GcodeCommand cmd) {
    // Disable steppers
    stepper_set_enable(false);
    printf("M18: Steppers disabled\n");
    return true;
}

bool gcode_handle_m10(GcodeCommand cmd) {
    // Coolant on
    printf("M10: Coolant on\n");
    return true;
}

bool gcode_handle_m11(GcodeCommand cmd) {
    // Coolant off
    printf("M11: Coolant off\n");
    return true;
}