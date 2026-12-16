#include "gcode.h"
#include "config.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "gpio_hal.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <poll.h>
#include <unistd.h>

// Static state
static GcodeParserState g_parser = {
    0, 0, 0, true, true, false, false  // x=y=z=0, initialized, absolute, no feed, mm units
};

FILE* g_current_file = nullptr;
static char g_line_buffer[512];
static int g_line_number = 0;

// G-code word parsing parameters
// Index 0-25 correspond to A-Z words
static float g_words[26];

// Initialize G-code parser
void gcode_parser_init(void) {
    g_parser.x = 0;
    g_parser.y = 0;
    g_parser.z = 0;
    g_parser.initialized = true;
    g_parser.absolute = true;      // Default to absolute positioning
    g_parser.feed_valid = false;   // No feed rate set yet
    g_parser.inches = false;       // Default to millimeters
    memset(g_words, 0, sizeof(g_words));
    g_line_number = 0;
    printf("G-code parser initialized (abs mm)\n");
}

// Parse a G-code line
// Supports: comments (;), line numbers (N), spaces, mixed G/M codes
// Returns true if line was parsed (even if no G/M words found)
bool gcode_parser_parse_line(const char* line, GcodeCommand* cmd) {
    if (!line || !cmd) return false;

    // Clear command structure
    memset(cmd, 0, sizeof(GcodeCommand));
    cmd->has_g = false;
    cmd->has_m = false;

    // Make a copy to modify
    char buf[512];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    // Remove comments: anything after semicolon at content start
    char* comment = strchr(buf, ';');
    if (comment) *comment = '\0';

    // Trim leading whitespace
    char* p = buf;
    while (*p && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;

    // Handle line number N prefix
    if (*p == 'N') {
        p++;  // Skip N
        while (*p == ' ') p++;  // Skip whitespace after N
    }

    if (!*p) return false;  // Empty line after trimming

    // Parse words - allow multiple G and M codes per line
    memset(g_words, 0, sizeof(g_words));
    cmd->has_g = false;
    cmd->has_m = false;
    cmd->has_x = false;
    cmd->has_y = false;
    cmd->has_z = false;
    cmd->has_e = false;
    cmd->has_f = false;
    cmd->has_p = false;
    cmd->has_r = false;
    cmd->has_q = false;
    cmd->has_s = false;
    cmd->has_t = false;

    while (*p) {
        // Skip whitespace
        while (*p && (*p == ' ' || *p == '\t')) p++;
        if (!*p) break;

        // Get the letter (must be alphabetic)
        char letter = toupper(*p);
        if (letter < 'A' || letter > 'Z') {
            p++;  // Skip non-alpha character
            continue;
        }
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

            // Store word based on letter
            int idx = letter - 'A';
            g_words[idx] = val;

            // Track which words were present
            switch (letter) {
                case 'G': cmd->has_g = true; break;
                case 'M': cmd->has_m = true; break;
                case 'X': cmd->has_x = true; break;
                case 'Y': cmd->has_y = true; break;
                case 'Z': cmd->has_z = true; break;
                case 'E': cmd->has_e = true; break;
                case 'F': cmd->has_f = true; break;
                case 'P': cmd->has_p = true; break;
                case 'R': cmd->has_r = true; break;
                case 'Q': cmd->has_q = true; break;
                case 'S': cmd->has_s = true; break;
                case 'T': cmd->has_t = true; break;
            }
        }
    }

    // Extract command from parsed words
    // G code: first G found becomes the active G code
    // M code: first M found becomes the active M code
    cmd->g_code = 0;
    cmd->m_code = 0;
    cmd->x = 0;
    cmd->y = 0;
    cmd->z = 0;
    cmd->e = 0;
    cmd->f = 0;
    cmd->p = 0;
    cmd->r = 0;
    cmd->q = 0;
    cmd->s = 0;
    cmd->t = 0;

    if (cmd->has_g) {
        cmd->g_code = (uint8_t)g_words['G' - 'A'];
    }
    if (cmd->has_m) {
        cmd->m_code = (uint8_t)g_words['M' - 'A'];
    }
    if (cmd->has_x) cmd->x = g_words['X' - 'A'];
    if (cmd->has_y) cmd->y = g_words['Y' - 'A'];
    if (cmd->has_z) cmd->z = g_words['Z' - 'A'];
    if (cmd->has_e) cmd->e = g_words['E' - 'A'];
    if (cmd->has_f) cmd->f = g_words['F' - 'A'];
    if (cmd->has_p) cmd->p = g_words['P' - 'A'];
    if (cmd->has_r) cmd->r = g_words['R' - 'A'];
    if (cmd->has_q) cmd->q = g_words['Q' - 'A'];
    if (cmd->has_s) cmd->s = g_words['S' - 'A'];
    if (cmd->has_t) cmd->t = g_words['T' - 'A'];

    // Update modal state
    if (cmd->has_g) {
        if (cmd->g_code == 90 || cmd->g_code == 91) {
            g_parser.absolute = (cmd->g_code == 90);
        }
        // Other G codes update modal state as needed
        else if (cmd->g_code == 20) g_parser.inches = true;
        else if (cmd->g_code == 21) g_parser.inches = false;
    }

    // Track line number
    g_line_number++;

    return true;
}

// Execute a parsed G-code command
// Dispatches to appropriate handler based on G/M code
bool gcode_parser_execute(GcodeCommand cmd) {
    // Handle based on G/M code
    switch (cmd.g_code) {
        case 0:  // G00 - Rapid positioning
            return gcode_handle_g00(cmd);
        case 1:  // G01 - Linear interpolation
            return gcode_handle_g01(cmd);
        case 2:  // G02 - Circular interpolation CW
        case 3:  // G03 - Circular interpolation CCW
            printf("G%d: Circular interpolation not fully implemented yet\n", cmd.g_code);
            return false;
        case 4:  // G04 - Dwell
            return gcode_handle_g4(cmd);
        case 20: // G20 - Inches
            g_parser.inches = true;
            printf("G20: Inches mode\n");
            return true;
        case 21: // G21 - Millimeters
            g_parser.inches = false;
            printf("G21: Millimeters mode\n");
            return true;
        case 28: // G28 - Return to home position
            return gcode_handle_g28(cmd);
        case 40: // G40 - Tool nose radius compensation off
            printf("G40: Tool radius compensation off\n");
            return true;
        case 41: // G41 - Tool nose radius compensation on (left)
            printf("G41: Tool radius compensation on (left)\n");
            return true;
        case 42: // G42 - Tool nose radius compensation on (right)
            printf("G42: Tool radius compensation on (right)\n");
            return true;
        case 43: // G43 - Tool length compensation on
            printf("G43: Tool length compensation on\n");
            return true;
        case 49: // G49 - Tool length compensation off
            printf("G49: Tool length compensation off\n");
            return true;
        case 53: // G53 - Machine coordinate system
            return gcode_handle_g53(cmd);
        case 54: // G54 - Work coordinate system 1
            return gcode_handle_g54(cmd);
        case 55: // G55 - Work coordinate system 2
            return gcode_handle_g55(cmd);
        case 56: // G56 - Work coordinate system 3
            return gcode_handle_g56(cmd);
        case 57: // G57 - Work coordinate system 4
            return gcode_handle_g57(cmd);
        case 58: // G58 - Work coordinate system 5
            return gcode_handle_g58(cmd);
        case 59: // G59 - Work coordinate system 6
            return gcode_handle_g59(cmd);
        case 80: // G80 - Cancel canned cycle
            return gcode_handle_g80(cmd);
        case 81: // G81 - Drilling canned cycle
            return gcode_handle_g81(cmd);
        case 82: // G82 - Peck drilling canned cycle
            return gcode_handle_g82(cmd);
        case 83: // G83 - Deep drilling canned cycle
            return gcode_handle_g83(cmd);
        case 90: // G90 - Absolute positioning
            g_parser.absolute = true;
            printf("G90: Absolute positioning\n");
            return true;
        case 91: // G91 - Incremental positioning
            g_parser.absolute = false;
            printf("G91: Incremental positioning\n");
            return true;
        case 92: // G92 - Set coordinate system
            return gcode_handle_g92(cmd);
        case 94: // G94 - Feed rate in units/min
            g_parser.feed_valid = true;
            printf("G94: Feed rate units/min\n");
            return true;
        case 95: // G95 - Feed rate in units/rev
            printf("G95: Feed rate units/rev (not fully supported)\n");
            return true;
        default:
            printf("G%d: Not handled (G code %d)\n", cmd.g_code, cmd.g_code);
            return false;
    }
}

// Revisa la consola sin bloquear: 'p' pausa, 'q' detiene.
// Devuelve 1 = continuar, 0 = pausado hasta reanudar, -1 = cancelar.
static int console_control_check(void) {
    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    if (poll(&pfd, 1, 0) <= 0 || !(pfd.revents & POLLIN)) return 1;
    char ch = 0;
    if (read(STDIN_FILENO, &ch, 1) != 1) return 1;
    if (ch == 'q' || ch == 'Q') return -1;
    if (ch == 'p' || ch == 'P') {
        printf("\n[PAUSA] Ejecucion en pausa. 'r' + Enter para reanudar, 'q' para detener.\n");
        while (true) {
            struct pollfd pp;
            pp.fd = STDIN_FILENO;
            pp.events = POLLIN;
            pp.revents = 0;
            if (poll(&pp, 1, 200) > 0 && (pp.revents & POLLIN)) {
                char c = 0;
                if (read(STDIN_FILENO, &c, 1) == 1) {
                    if (c == 'q' || c == 'Q') return -1;
                    if (c == 'r' || c == 'R' || c == '\n') {
                        printf("[REANUDAR]\n");
                        return 1;
                    }
                }
            }
        }
    }
    return 1;
}

// Process NC file (streaming)
// Opens file, homes axes at start, processes line by line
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

    // Home axes at start (respecting config)
    limits_home_all();

    // Process line by line
    char line[512];
    GcodeCommand cmd;
    bool had_errors = false;

    printf("Controles durante la ejecucion: 'p'=pausar, 'q'=detener\n");

    while (fgets(line, sizeof(line), g_current_file)) {
        int ctrl = console_control_check();
        if (ctrl < 0) {
            printf("Ejecucion cancelada por el usuario en la linea %d\n", g_line_number);
            fclose(g_current_file);
            g_current_file = nullptr;
            return false;
        }
        // Parse the line
        if (!gcode_parser_parse_line(line, &cmd)) {
            printf("Skipping line %d (parse error)\n", g_line_number);
            continue; // Skip empty/invalid lines
        }

        // Report progress every 10 lines or on major commands
        if (g_line_number % 10 == 0 || cmd.g_code == 1 || cmd.g_code == 0) {
            printf("Line %d: G%d M%d X%.2f Y%.2f Z%.2f F%.1f\n",
                   g_line_number, cmd.g_code, cmd.m_code,
                   cmd.x, cmd.y, cmd.z, cmd.f);
        }

        // Check for limit switches before moving (G01 only)
        if (limits_any_triggered() && cmd.g_code == 1) {
            printf("Limit switch triggered at line %d, pausing\n", g_line_number);
            // In real implementation, pause and wait for user
            break;
        }

        // Execute the command
        bool result = gcode_parser_execute(cmd);

        if (!result) {
            printf("Unrecognized at line %d: G%d M%d\n", g_line_number, cmd.g_code, cmd.m_code);
            had_errors = true;
        }
    }

    // End of file
    fclose(g_current_file);
    g_current_file = nullptr;

    // Return to origin (machine zero)
    printf("File complete, returning to origin\n");
    gcode_parser_set_position(0, 0, 0);

    return !had_errors;  // Return true if no errors, or still true but flag set
}

// Read next line from current file
// Returns true if line read, false at EOF or error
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
// Updates parser position; does NOT move steppers
void gcode_parser_set_position(float x, float y, float z) {
    g_parser.x = x;
    g_parser.y = y;
    g_parser.z = z;
}

// Get current position from parser
void gcode_parser_get_position(float* x, float* y, float* z) {
    if (x) *x = g_parser.x;
    if (y) *y = g_parser.y;
    if (z) *z = g_parser.z;
}

// Handle G-code word parsing (standalone function)
// Returns true if word found and value parsed
bool gcode_parser_parse_word(const char* word, float* value) {
    if (!word || !value) return false;

    // Skip leading spaces
    const char* p = word;
    while (*p && (*p == ' ' || *p == '\t')) p++;

    if (!*p) return false;

    // Get the letter
    char letter = toupper(*p);
    if (letter < 'A' || letter > 'Z') return false;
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

    // Convert inches to mm if needed
    if (g_parser.inches) {
        target_x *= 25.4;
        target_y *= 25.4;
        target_z *= 25.4;
    }

    // Clamp to travel limits
    if (target_x < 0) target_x = 0;
    if (target_x > cnf.x_max_travel) target_x = cnf.x_max_travel;
    if (target_y < 0) target_y = 0;
    if (target_y > cnf.y_max_travel) target_y = cnf.y_max_travel;
    if (target_z < 0) target_z = 0;
    if (target_z > cnf.z_max_travel) target_z = cnf.z_max_travel;

    // Movimiento lineal coordinado de los 3 ejes (rapido).
    CncPosition pos = stepper_get_position();
    stepper_move_linear_mm(target_x - pos.x, target_y - pos.y, target_z - pos.z, DEFAULT_TRAVERSE);

    // Update position (real, desde el stepper)
    pos = stepper_get_position();
    g_parser.x = pos.x;
    g_parser.y = pos.y;
    g_parser.z = pos.z;

    printf("G00: Move to X=%.3f Y=%.3f Z=%.3f (mm)\n", target_x, target_y, target_z);
    return true;
}

bool gcode_handle_g01(GcodeCommand cmd) {
    // Linear interpolation - controlled move
    float target_x = cmd.x;
    float target_y = cmd.y;
    float target_z = cmd.z;
    float feed_rate = cmd.f;

    // Use feed rate if specified and valid, otherwise use default
    if (feed_rate <= 0) {
        feed_rate = (cnf.default_feed > 0.0f) ? cnf.default_feed : DEFAULT_FEED_RATE;
    }

    // Use absolute or incremental based on modal
    if (!g_parser.absolute) {
        target_x = g_parser.x + target_x;
        target_y = g_parser.y + target_y;
        target_z = g_parser.z + target_z;
    }

    // Convert inches to mm if needed
    if (g_parser.inches) {
        target_x *= 25.4;
        target_y *= 25.4;
        target_z *= 25.4;
    }

    // Clamp to travel limits
    if (target_x < 0) target_x = 0;
    if (target_x > cnf.x_max_travel) target_x = cnf.x_max_travel;
    if (target_y < 0) target_y = 0;
    if (target_y > cnf.y_max_travel) target_y = cnf.y_max_travel;
    if (target_z < 0) target_z = 0;
    if (target_z > cnf.z_max_travel) target_z = cnf.z_max_travel;

    // Movimiento lineal coordinado con avance F.
    CncPosition pos = stepper_get_position();
    stepper_move_linear_mm(target_x - pos.x, target_y - pos.y, target_z - pos.z, feed_rate);

    // Update position (real, desde el stepper)
    pos = stepper_get_position();
    g_parser.x = pos.x;
    g_parser.y = pos.y;
    g_parser.z = pos.z;

    printf("G01: Move to X=%.3f Y=%.3f Z=%.3f F=%.1f mm/min\n",
           target_x, target_y, target_z, feed_rate);
    return true;
}

bool gcode_handle_g28(GcodeCommand cmd) {
    // Return to home position - go to limit switches
    printf("G28: Returning to home position\n");

    // Move X to min limit position
    stepper_move_x_mm(0);
    // Move Y to min limit position
    stepper_move_y_mm(0);
    // Move Z to safe position (max travel)
    stepper_move_z_mm(cnf.z_max_travel);

    g_parser.x = 0;
    g_parser.y = 0;
    g_parser.z = cnf.z_max_travel;

    return true;
}

bool gcode_handle_g4(GcodeCommand cmd) {
    // Dwell - pause for specified time
    float dwell_time = cmd.p;  // G4 uses P word for dwell in milliseconds
    if (dwell_time <= 0) dwell_time = 0.0;  // Default 0 if not specified

    printf("G4: Dwell %.1f ms\n", dwell_time);

    // Use precision delay
    gpio_hal_delay_ms((uint64_t)dwell_time);

    return true;
}

bool gcode_handle_g20(GcodeCommand cmd) {
    // Set inches mode
    g_parser.inches = true;
    printf("G20: Inches mode\n");
    return true;
}

bool gcode_handle_g21(GcodeCommand cmd) {
    // Set millimeters mode
    g_parser.inches = false;
    printf("G21: Millimeters mode\n");
    return true;
}

bool gcode_handle_g40(GcodeCommand cmd) {
    // Tool nose radius compensation off
    printf("G40: Tool radius compensation off\n");
    return true;
}

bool gcode_handle_g41(GcodeCommand cmd) {
    // Tool nose radius compensation on (left side of tool path)
    float compensation_val = cmd.x;  // Use X word for offset value
    printf("G41: Tool radius compensation on (left), offset %.3f\n", compensation_val);
    return true;
}

bool gcode_handle_g42(GcodeCommand cmd) {
    // Tool nose radius compensation on (right side of tool path)
    float compensation_val = cmd.x;  // Use X word for offset value
    printf("G42: Tool radius compensation on (right), offset %.3f\n", compensation_val);
    return true;
}

bool gcode_handle_g43(GcodeCommand cmd) {
    // Tool length compensation on
    float tool_offset = cmd.z;  // Use Z word for tool length offset
    printf("G43: Tool length compensation on, offset %.3f\n", tool_offset);
    return true;
}

bool gcode_handle_g49(GcodeCommand cmd) {
    // Tool length compensation off
    printf("G49: Tool length compensation off\n");
    return true;
}

bool gcode_handle_g53(GcodeCommand cmd) {
    // Machine coordinate system (select)
    printf("G53: Machine coordinate system selected\n");
    return true;
}

bool gcode_handle_g54(GcodeCommand cmd) {
    // Work coordinate system 1
    printf("G54: Work coordinate system 1 selected\n");
    // Set parser position to origin of this WCS
    g_parser.x = 0;
    g_parser.y = 0;
    g_parser.z = 0;
    return true;
}

bool gcode_handle_g55(GcodeCommand cmd) {
    // Work coordinate system 2
    printf("G55: Work coordinate system 2 selected\n");
    return true;
}

bool gcode_handle_g56(GcodeCommand cmd) {
    // Work coordinate system 3
    printf("G56: Work coordinate system 3 selected\n");
    return true;
}

bool gcode_handle_g57(GcodeCommand cmd) {
    // Work coordinate system 4
    printf("G57: Work coordinate system 4 selected\n");
    return true;
}

bool gcode_handle_g58(GcodeCommand cmd) {
    // Work coordinate system 5
    printf("G58: Work coordinate system 5 selected\n");
    return true;
}

bool gcode_handle_g59(GcodeCommand cmd) {
    // Work coordinate system 6
    printf("G59: Work coordinate system 6 selected\n");
    return true;
}

bool gcode_handle_g80(GcodeCommand cmd) {
    // Cancel canned cycle
    printf("G80: Canned cycle cancelled\n");
    return true;
}

bool gcode_handle_g81(GcodeCommand cmd) {
    // Drilling canned cycle ( Peck drilling )
    float R = cmd.r;          // Retract plane position
    float Z = cmd.z;          // Final drilling depth
    float F = cmd.f;          // Feed rate for drilling

    if (F <= 0) F = DEFAULT_FEED_RATE;

    printf("G81: Drilling canned cycle Z=%.3f R=%.3f F=%.1f\n",
           Z, R, F);

    // Simple drilling cycle: Z move at feed rate
    stepper_move_z_mm(R);     // Retract to R plane
    stepper_move_z_mm(Z);     // Drill to depth
    stepper_move_z_mm(R);     // Retract from hole

    g_parser.z += Z;  // Update position (note: this is Z-down)
    return true;
}

bool gcode_handle_g82(GcodeCommand cmd) {
    // Peck drilling canned cycle
    float R = cmd.r;          // Retract plane position
    float Z = cmd.z;          // Final drilling depth
    float F = cmd.f;          // Feed rate for drilling
    float P = cmd.p;          // Dwell at bottom of hole (optional)

    if (F <= 0) F = DEFAULT_FEED_RATE;

    printf("G82: Peck drilling Z=%.3f R=%.3f F=%.1f dwell=%.1f\n",
           Z, R, F, P > 0 ? P : 0.0);

    // Peck drilling: repeat retract-feed cycles
    // Simplified: just do a single move with dwell at bottom
    stepper_move_z_mm(R);     // Retract to R plane
    if (P > 0) {
        gpio_hal_delay_ms((uint64_t)P);  // Dwell at bottom
    }
    stepper_move_z_mm(Z);     // Drill to depth (peck)
    stepper_move_z_mm(R);     // Retract from hole

    g_parser.z += Z;
    return true;
}

bool gcode_handle_g83(GcodeCommand cmd) {
    // Deep drilling canned cycle ( peck with withdrawal )
    float R = cmd.r;          // Retract plane position
    float Z = cmd.z;          // Final drilling depth
    float F = cmd.f;          // Feed rate for drilling
    float Q = cmd.q;          // Withdraw distance per peck

    if (F <= 0) F = DEFAULT_FEED_RATE;

    printf("G83: Deep drilling Z=%.3f R=%.3f F=%.1f withdrawal=%.3f\n",
           Z, R, F, Q > 0 ? Q : 0.5);

    // Deep drilling: cycle with repeated withdrawals
    stepper_move_z_mm(R);     // Retract to R plane
    stepper_move_z_mm(Z);     // Drill to full depth
    stepper_move_z_mm(R);     // Retract from hole

    g_parser.z += Z;
    return true;
}

bool gcode_handle_g92(GcodeCommand cmd) {
    // Set coordinate system - establish new zero position
    // G92 X Y Z sets the current position to the given values
    printf("G92: Set coordinate system X%.1f Y%.1f Z%.1f\n",
           cmd.x, cmd.y, cmd.z);

    // Set the parser position to the specified values
    // This effectively shifts the coordinate system
    g_parser.x = cmd.x;
    g_parser.y = cmd.y;
    g_parser.z = cmd.z;

    return true;
}

bool gcode_handle_g92_1(GcodeCommand cmd) {
    // Set coordinate system (newer version, same as G92)
    return gcode_handle_g92(cmd);
}

bool gcode_handle_m00(GcodeCommand cmd) {
    // Program stop - program stops and waits for restart
    printf("M00: Program stop\n");
    printf(" - Program paused. Press OK to continue.\n");
    // In real implementation, wait for user input
    return true;
}

bool gcode_handle_m01(GcodeCommand cmd) {
    // Optional program stop - only stops if optional stop switch is on
    // For now, behave like M00
    printf("M01: Optional program stop\n");
    return gcode_handle_m00(cmd);
}

bool gcode_handle_m03(GcodeCommand cmd) {
    // Spindle on clockwise
    float s_value = cmd.s;  // Spindle speed
    if (s_value <= 0) s_value = 1000;  // Default speed

    printf("M03: Spindle on CW S%.0f\n", s_value);
    // TODO: Implement spindle GPIO control (output pin + PWM if available)
    return true;
}

bool gcode_handle_m05(GcodeCommand cmd) {
    // Spindle off
    printf("M05: Spindle off\n");
    // TODO: Implement spindle off GPIO control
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

bool gcode_handle_m0(GcodeCommand cmd) {
    // Program stop (alias for M00)
    return gcode_handle_m00(cmd);
}

bool gcode_handle_m1(GcodeCommand cmd) {
    // Optional program stop (alias for M01)
    return gcode_handle_m01(cmd);
}

bool gcode_handle_m3(GcodeCommand cmd) {
    // Spindle on counter-clockwise
    float s_value = cmd.s;  // Spindle speed
    if (s_value <= 0) s_value = 1000;

    printf("M03: Spindle on CCW S%.0f\n", s_value);
    // TODO: Implement spindle CCW GPIO control
    return true;
}

bool gcode_handle_m4(GcodeCommand cmd) {
    // Spindle on counter-clockwise with flood coolant
    float s_value = cmd.s;  // Spindle speed
    if (s_value <= 0) s_value = 1000;

    printf("M04: Spindle on CCW with flood S%.0f\n", s_value);
    // TODO: Implement spindle CCW + flood coolant
    return true;
}

bool gcode_handle_m5(GcodeCommand cmd) {
    // Spindle stop (both rotation and coolant)
    printf("M05: Spindle stop\n");
    // TODO: Implement spindle stop + coolant off
    return gcode_handle_m05(cmd);
}

bool gcode_handle_m6(GcodeCommand cmd) {
    // Tool change
    int tool_num = cmd.t;  // Tool number
    if (tool_num <= 0) tool_num = 1;

    printf("M6: Tool change T%d\n", tool_num);
    // TODO: Implement tool change sequence
    // Pause, show tool number on OLED, wait for user OK
    return true;
}

bool gcode_handle_m7(GcodeCommand cmd) {
    // Flood coolant on
    printf("M7: Flood coolant on\n");
    // TODO: Implement flood coolant GPIO control
    return true;
}

bool gcode_handle_m8(GcodeCommand cmd) {
    // Flood coolant on + spindle on CW
    float s_value = cmd.s;  // Spindle speed
    if (s_value <= 0) s_value = 1000;

    printf("M8: Flood coolant on + spindle CW S%.0f\n", s_value);
    // TODO: Implement flood coolant + spindle CW
    return true;
}

bool gcode_handle_m9(GcodeCommand cmd) {
    // Flood coolant off + spindle stop
    printf("M9: Flood coolant off + spindle stop\n");
    // TODO: Implement flood coolant off + spindle stop
    return true;
}

bool gcode_handle_m10(GcodeCommand cmd) {
    // Coolant on (mist or flood, depending on setup)
    printf("M10: Coolant on\n");
    // TODO: Implement coolant on GPIO control
    return true;
}

bool gcode_handle_m11(GcodeCommand cmd) {
    // Coolant off
    printf("M11: Coolant off\n");
    // TODO: Implement coolant off GPIO control
    return true;
}

bool gcode_handle_m18(GcodeCommand cmd) {
    // Disable steppers
    stepper_set_enable(false);
    printf("M18: Steppers disabled\n");
    return true;
}

bool gcode_handle_m7_off(GcodeCommand cmd) {
    // Flood coolant off
    printf("M7 off\n");
    return true;
}

bool gcode_handle_m9_off(GcodeCommand cmd) {
    // Flood coolant off + spindle stop
    printf("M9 off\n");
    return true;
}

bool gcode_handle_m42(GcodeCommand cmd) {
    // General purpose M-code
    printf("M42: General purpose M%d\n", cmd.m_code);
    // Can be used for custom GPIO control
    return true;
}

// Report current position to OLED/console
void gcode_parser_report_position(void) {
    printf("Current position: X=%.3f Y=%.3f Z=%.3f (mm)\n",
           g_parser.x, g_parser.y, g_parser.z);
}

// Get parser state
GcodeParserState gcode_parser_get_state(void) {
    return g_parser;
}