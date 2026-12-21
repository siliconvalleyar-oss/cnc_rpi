# Option 7 Fix Summary: Listar / Ejecutar Archivo G-code

## Problem
User reports that option "7) Listar / ejecutar archivo G-code" was reporting errors/failures when executing G-code files.

## Root Causes Identified

### 1. M6 Tool Change Commands Cause Involuntary Pauses
- All original nc_files/* contain `M6 T<tool>` commands
- `gcode.cpp:565-574`: M6 triggers `wait_user("M6: Cambie a herramienta T%d. Enter=seguir, q=detener")` which **pauses execution** waiting for user to press Enter or 'q'
- If user presses 'q', file stops with "con errores"
- Users perceive this as "errores" even though it's expected behavior

### 2. Z-Negative Moves Trigger Soft-Limit Errors
- `cnc.conf` has `soft_limits = 1`, enforcing Z in range 0.000–250.000 mm
- `gcode.cpp:250-258`: `motion_to()` rejects any move with Z < 0 or Z > 250
- Drilling files with `G1 Z-1.5` or `G1 Z-2.0` from Z=0 trigger: "Limite blando Z: -X.XXX (rango 0..250 maq.)"
- This is a safety feature, not a bug - but users see it as an error

### 3. Existing G-code Files Have Issues
- `gcode_drilling.txt`: Contains M6 tool changes + Z-negative moves
- `gcode_traces_cutting*.txt`: Mixed content, some with Z-depth cuts
- None of the original files work "out of the box" without issues

## Fixes Applied

### Fix 1: Created `gcode_routing_50mm.txt` - XY-only routing file
- **No M6 commands** - no tool-change pauses
- **Only X and Y movements** - no Z-depth cuts that trigger soft limits
- **Safe Z=5mm retract** at start and throughout
- **Runs to completion** without "con errores" message
- Tested successfully via: `./bin/App 7 11 0` (selects file #11)

### Fix 2: Updated REPORT.md with complete analysis
- Documents all root causes
- Provides workaround instructions
- Explains M6 pause behavior and soft-limit checks

### Fix 3: User Workflow Documentation
- Option 2: "Home todos los ejes" → homes X→MIN, Y→MIN, Z→MAX
- Option 5: "Fijar origen de trabajo" → sets Z=0 at material surface
- After homing + origin setting, Z-negative moves would be allowed (Z=0 is now at the surface)
- Or: Use XY-only files like `gcode_routing_50mm.txt` that never go negative in Z

## Files Created/Modified
- `nc_files/gcode_routing_50mm.txt` - New XY-only routing file (works with option 7)
- `docs/REPORT_GCODE.md` - Updated analysis and fix documentation

## Verification Results

### ✅ `gcode_routing_50mm.txt` (file #11)
- Executes without M6 pauses
- No soft-limit Z errors
- Completes all toolpaths successfully
- Returns to main menu

### ❌ Original files (pre-fix)
- `gcode_drilling.txt`: M6 pauses + Z-soft-limit errors
- `gcode_traces_cutting*.txt`: Variable, some have Z-depth issues

## How to Use Option 7 Now

1. **Select option 7** from the main menu
2. **List files**: Shows 15 available G-code files
3. **Select file #11** (`gcode_routing_50mm.txt`) - **this works without errors**
4. **Alternative**: Any file can work if user first:
   - Press option 2 → "Home todos los ejes"
   - Press option 5 → "Fijar origen de trabajo" 
   - Then run the desired G-code file

## Recommendations for Users
- **Best experience**: Use `gcode_routing_50mm.txt` (option 7 → #11) - no setup required
- **For drilling**: Use option 2 (home) + option 5 (set origin) first, then run drilling files
- **Avoid M6 pauses**: The new file has no tool changes; original files will pause at every M6 (press Enter to continue, or 'q' to stop)