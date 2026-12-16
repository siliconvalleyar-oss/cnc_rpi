#ifndef _GCODE_H_
#define _GCODE_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// G-code command structure
typedef struct {
    uint8_t g_code;      // G-code number (G00, G01, etc.)
    uint8_t m_code;      // M-code number (M03, M30, etc.)

    // G-code parameters
    float x;             // X position
    float y;             // Y position
    float z;             // Z position
    float e;             // E value (extrusion)
    float f;             // Feed rate
    float p;             // P word (dwell time)
    float r;             // R word (retract plane)
    float q;             // Q word (peck depth)
    float s;             // S word (spindle speed)
    float t;             // T word (tool number)

    // Modal state flags
    bool has_g;
    bool has_m;
    bool has_x;
    bool has_y;
    bool has_z;
    bool has_e;
    bool has_f;
    bool has_p;
    bool has_r;
    bool has_q;
    bool has_s;
    bool has_t;
} GcodeCommand;

// Parser state - tracks position internally
typedef struct {
    float x;             // Current X position in mm (machine position)
    float y;             // Current Y position in mm
    float z;             // Current Z position in mm
    bool initialized;    // Whether parser is initialized
    bool absolute;       // Current positioning mode (G90/G91)
    bool feed_valid;     // Whether feed rate G94/G95 is set
    bool inches;         // Whether units are inches (G20)
} GcodeParserState;

// Initialize G-code parser
void gcode_parser_init(void);

// Parse a G-code line
// Supports: comments (;), line numbers (N), spaces, mixed G/M codes
// Returns true if line was parsed (even if no G/M words found)
bool gcode_parser_parse_line(const char* line, GcodeCommand* cmd);

// Execute a parsed G-code command
// Dispatches to appropriate handler based on G/M code
// Returns true if executed, false if not recognized
bool gcode_parser_execute(GcodeCommand cmd);

// Process NC file (streaming)
// Opens file, homes axes at start, processes line by line, returns true on success
bool gcode_parser_process_file(const char* filename);

// Read next line from current file
// Returns true if line read, false at EOF or error
bool gcode_parser_get_next_line(const char* filename, char* buffer, int max_len);

// Set current position
// Updates parser position; does NOT move steppers
void gcode_parser_set_position(float x, float y, float z);

// Get current position from parser
void gcode_parser_get_position(float* x, float* y, float* z);

// Handle G-code word parsing
// Returns true if word found and value parsed
bool gcode_parser_parse_word(const char* word, float* value);

// Common G-code handlers - return true if handled
bool gcode_handle_g00(GcodeCommand cmd);
bool gcode_handle_g01(GcodeCommand cmd);
bool gcode_handle_g28(GcodeCommand cmd);
bool gcode_handle_g90(GcodeCommand cmd);
bool gcode_handle_g91(GcodeCommand cmd);
bool gcode_handle_m00(GcodeCommand cmd);
bool gcode_handle_m01(GcodeCommand cmd);
bool gcode_handle_m03(GcodeCommand cmd);
bool gcode_handle_m05(GcodeCommand cmd);
bool gcode_handle_m30(GcodeCommand cmd);
bool gcode_handle_m0(GcodeCommand cmd);
bool gcode_handle_m1(GcodeCommand cmd);
bool gcode_handle_m3(GcodeCommand cmd);
bool gcode_handle_m4(GcodeCommand cmd);
bool gcode_handle_m5(GcodeCommand cmd);
bool gcode_handle_m8(GcodeCommand cmd);
bool gcode_handle_m9(GcodeCommand cmd);
bool gcode_handle_m7(GcodeCommand cmd);
bool gcode_handle_m10(GcodeCommand cmd);
bool gcode_handle_m11(GcodeCommand cmd);
bool gcode_handle_m18(GcodeCommand cmd); // Disable steppers
bool gcode_handle_g4(GcodeCommand cmd); // Dwell
bool gcode_handle_g20(GcodeCommand cmd); // Inches
bool gcode_handle_g21(GcodeCommand cmd); // Millimeters
bool gcode_handle_g40(GcodeCommand cmd); // Tool nose radius compensation off
bool gcode_handle_g41(GcodeCommand cmd); // Tool nose radius compensation on (left)
bool gcode_handle_g42(GcodeCommand cmd); // Tool nose radius compensation on (right)
bool gcode_handle_g43(GcodeCommand cmd); // Tool length compensation on
bool gcode_handle_g49(GcodeCommand cmd); // Tool length compensation off
bool gcode_handle_g53(GcodeCommand cmd); // Coordinate system selection
bool gcode_handle_g54(GcodeCommand cmd); // Work coordinate system 1
bool gcode_handle_g55(GcodeCommand cmd); // Work coordinate system 2
bool gcode_handle_g56(GcodeCommand cmd); // Work coordinate system 3
bool gcode_handle_g57(GcodeCommand cmd); // Work coordinate system 4
bool gcode_handle_g58(GcodeCommand cmd); // Work coordinate system 5
bool gcode_handle_g59(GcodeCommand cmd); // Work coordinate system 6
bool gcode_handle_g80(GcodeCommand cmd); // Cancel canned cycle
bool gcode_handle_g81(GcodeCommand cmd); // Drilling canned cycle
bool gcode_handle_g82(GcodeCommand cmd); // Peck drilling canned cycle
bool gcode_handle_g83(GcodeCommand cmd); // Deep drilling canned cycle
bool gcode_handle_g92(GcodeCommand cmd); // Set coordinate system
bool gcode_handle_g92_1(GcodeCommand cmd); // Set coordinate system (new)

// M-code dispatch table types
typedef bool (*mcode_handler_t)(GcodeCommand cmd);

// Report current position to OLED/console
void gcode_parser_report_position(void);

// Get parser state
GcodeParserState gcode_parser_get_state(void);

#endif // _GCODE_H_