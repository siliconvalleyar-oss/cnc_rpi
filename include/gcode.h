#ifndef _GCODE_H_
#define _GCODE_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// G-code command structure
typedef struct {
    uint8_t g_code;     // G-code number (G00, G01, etc.)
    uint8_t m_code;     // M-code number (M03, M30, etc.)
    
    // G-code parameters
    float x;            // X position
    float y;            // Y position
    float z;            // Z position
    float e;            // E value (extrusion)
    float f;            // Feed rate
} GcodeCommand;

// Parser state - tracks position internally
typedef struct {
    float x;            // Current X position
    float y;            // Current Y position
    float z;            // Current Z position
    bool initialized;   // Whether parser is initialized
    bool absolute;      // Current positioning mode (G90/G91)
} GcodeParserState;

// Initialize G-code parser
void gcode_parser_init(void);

// Parse a G-code line
bool gcode_parser_parse_line(const char* line, GcodeCommand* cmd);

// Execute a parsed G-code command
bool gcode_parser_execute(GcodeCommand cmd);

// Process NC file
bool gcode_parser_process_file(const char* filename);

// Read next line from file
bool gcode_parser_get_next_line(const char* filename, char* buffer, int max_len);

// Set current position
void gcode_parser_set_position(float x, float y, float z);

// Get current position
void gcode_parser_get_position(float* x, float* y, float* z);

// Handle G-code word
bool gcode_parser_parse_word(const char* word, float* value);

// Common G-code handlers
bool gcode_handle_g00(GcodeCommand cmd);
bool gcode_handle_g01(GcodeCommand cmd);
bool gcode_handle_g28(GcodeCommand cmd);
bool gcode_handle_g90(GcodeCommand cmd);
bool gcode_handle_g91(GcodeCommand cmd);
bool gcode_handle_m03(GcodeCommand cmd);
bool gcode_handle_m05(GcodeCommand cmd);
bool gcode_handle_m30(GcodeCommand cmd);
bool gcode_handle_m00(GcodeCommand cmd);
bool gcode_handle_m18(GcodeCommand cmd); // Disable steppers
bool gcode_handle_m10(GcodeCommand cmd); // Coolant on
bool gcode_handle_m11(GcodeCommand cmd); // Coolant off

#endif // _GCODE_H_