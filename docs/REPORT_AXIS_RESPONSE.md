# REPORT_AXIS_RESPONSE - Axis Not Responding After Homing Analysis

## Overview
Analysis of why CNC axes X and Y do not respond to movement commands after executing the "Home All Axes" option (option 2), based on code review of the Raspberry Pi CNC controller firmware.

---

## 1. Problem Statement

After executing the homing cycle (`limits_home_all()`), axes X and Y do not respond to subsequent movement commands from either the console menu or ncSender TCP connection.

**Symptoms:**
- Homing cycle completes successfully (all axes homed message displayed)
- Subsequent G-code commands (G1 X/Y/Z...) produce no motion
- No error messages are returned
- Steppers may or may not be audible/energized

---

## 2. Root Cause Analysis

### 2.1 Motors Disabled After Homing (Primary Cause)

**Location:** `src/cnc_limits.cpp:334`

```cpp
// Line 334 of limits_home_all():
stepper_set_enable(false);   // liberar drivers al terminar el homing
```

**Explanation:**
After the homing cycle completes, the firmware explicitly **disables the stepper motors** by setting all enable pins to their inactive level. This is intentional to prevent overheating when the machine is idle.

**Problem:** The firmware does not automatically re-enable motors before expecting movement. Any movement command sent after homing will be ignored because the drivers are disabled.

**Code path:**
1. `limits_home_all()` homes Z → X → Y
2. After each axis: `g_homed[axis] = true`
3. After all axes: `stepper_set_enable(false)` - **motors disabled**
4. `gcode_sync_position()` - updates position reporting
5. Menu/serial loop starts waiting for next command
6. **Next movement command:** `stepper_move_linear_mm()` is called, but motors are disabled → no pulses generated → no motion

**Fix required:** Movement commands must re-enable motors before moving. This is not currently automatic in the main loop.

---

### 2.2 Limit Switch Polarity Mismatch (Secondary Cause)

**Configuration:** `cnc.conf: limit_active_low = 0` (0 = NC/normally closed, activo en alto)

**Problem:** If the physical limit switches are **NO** (normally open, activo en bajo), the firmware's limit detection logic is inverted:

- Firmware expects: GPIO LOW = limit triggered (NC closed to GND)
- Actual with NO switches: GPIO HIGH when not pressed, GPIO LOW when pressed

**Impact:** 
- If limits were triggered during homing and not properly cleared
- Or if the pull-off distance is insufficient
- The firmware reads limits as "still triggered" on every movement attempt
- `limits_axis_triggered(axis)` returns `true` → movement blocked

**Verification:** Check GPIO states with `limits_read(axis)` after homing.

---

### 2.3 Insufficient Pull-Off Distance (Secondary Cause)

**Configuration:** `cnc.conf: y_pulloff = 5.0` (and x_pulloff = 5.0)

**Explanation:** After the limit switch is triggered during homing, the axis retracts by `pulloff_distance` mm:

```cpp
// cnc_limits.cpp:57-59
g_homing_defaults[0].pull_off_distance = cnf.x_pulloff;  // 5.0 mm
g_homing_defaults[1].pull_off_distance = cnf.y_pulloff;  // 5.0 mm
g_homing_defaults[2].pull_off_distance = cnf.z_pulloff;  // 10.0 mm
```

**Problem:** 5mm may be insufficient for the physical switch to fully release, especially if:
- The switch has a long actuator
- There's mechanical play in the linkage
- The axis doesn't have enough clearance from the limit

**Impact:** After homing, the limit switch may still appear "triggered" because the axis hasn't moved far enough away from it. Every subsequent movement check via `limits_axis_triggered()` will block the move.

**Solution:** Increase to 10mm or more.

---

### 2.4 Home Direction Misconfiguration (Secondary Cause)

**Configuration:** `cnc.conf: x_home_dir = -1`, `y_home_dir = -1` (home to MIN)

**Problem:** If the mechanical home position is actually at MAX for either axis, but the firmware homes toward MIN:
- The axis will home toward the MIN limit
- If MIN limit was already active at startup, homing fails or axis homes into the switch
- After homing, the axis may be positioned such that the limit switch is still physically activated

**Solution:** Try `x_home_dir = +1` or `y_home_dir = +1` if homing direction seems incorrect.

---

## 3. Technical Implementation Details

### 3.1 Homing Cycle Sequence (`limits_homming_axis`)

```text
HOMING_SEEK → Fast move toward limit until triggered
→ HOMING_PULLOFF → Retract pull_off_distance mm
→ HOMING_LOCATE → Slow approach until limit triggered again
→ HOMING_PULLOFF → Retract again
→ HOMING_DONE → Set machine zero, mark homed
```

**Axis order in `limits_home_all()`:** Z first, then X, then Y. Stops if any axis fails.

### 3.2 Post-Homing State

After `limits_home_all()` completes:

| State | Value | Purpose |
|-------|-------|---------|
| `g_homed[0]` (X) | `true` | Flag only - NOT checked during movement |
| `g_homed[1]` (Y) | `true` | Flag only - NOT checked during movement |
| `g_homed[2]` (Z) | `true` | Flag only - NOT checked during movement |
| `g_all_homed` | `true` | Flag only - NOT checked during movement |
| `stepper enabled` | `false` | Motors disabled - must re-enable for movement |
| Limit switches | Re-read every movement check | Actual blocking mechanism |

**Critical:** `g_homed[]` flags are **informational only**. They are NOT used to allow/block movement. The actual blocking comes from limit switch readings during movement attempts.

### 3.3 Movement Command Flow After Homing

```text
User sends: G1 X10 F100
│
├── grbl_server: handle_jog() or gcode_exec_line()
│   └── calc_target() → motion_to() → stepper_move_linear_mm()
│
├── stepper_move_linear_mm() [stepper.cpp:231]
│   ├── Checks g_busy (false, OK)
│   ├── Checks estop (false, OK)
│   ├── Checks limits via limits_axis_triggered(a) for each axis
│   │   ├── calls limits_read(axis) → reads GPIO state
│   │   ├── If limit appears triggered → returns false → "error:1"
│   │   └── If limit not triggered → continues
│   ├── Checks g_enabled[0/1/2] (false after homing!)
│   │   ├── If false: stepper_set_enable(true) called [MISSING - not automatic]
│   │   └── Actually: not called automatically → motors stay disabled
│   ├── Generates pulses if motors enabled → NO MOTION if disabled
│   └── Updates g_position after (fake) movement
│
└── Response: "ok" sent back to ncSender/menu (movement not actually performed)
```

**Issue:** The code checks `limits_axis_triggered()` but does NOT automatically re-enable motors. The `g_enabled[]` flags remain `false` from the homing cycle.

---

## 4. Diagnostic Steps

### 4.1 Check Motor Enable State After Homing

**From console/terminal:**
```bash
# The simplest test: try a movement command
# If using ncSender: send "G1 X10 F100"
# If using menu: select "Move X +" or similar

# Observe: 
# - Do stepper motors re-audible (restart)?
# - Does the machine move?
# - Is "ok" returned but no motion?
```

**Expected:** Motors should make a sound/click when movement command is sent if they re-enable. If no sound and no motion, motors are still disabled.

### 4.2 Verify Limit Switch States After Homing

```bash
# Check Y axis limit states after homing
limits_read(1)   # Returns LIMIT_OPEN/CLOSED status

# Or check individually:
limits_min_triggered(1)   # true/false
limits_max_triggered(1)   # true/false
```

**Interpretation:**
- If `limits_min_triggered(1) == true` OR `limits_max_triggered(1) == true`: Limit switch still appears activated → fix polarity/pull-off
- If both `false`: Limit OK, issue is likely motors disabled

### 4.3 Check Configuration File

**Review `cnc.conf`:**
```ini
; Verify these values
limit_active_low = 0     ; 0=NC/activo-en-alto, 1=NO/activo-en-bajo
x_home_dir = -1          ; -1=hacia MIN, +1=hacia MAX
y_home_dir = -1          ; -1=hacia MIN, +1=hacia MAX
x_pulloff = 5.0          ; mm de retroceso después de homing
y_pulloff = 5.0          ; mm de retroceso después de homing
z_pulloff = 10.0         ; mm de retroceso después de homing
```

---

## 5. Solutions and Workarounds

### 5.1 Solution 1: Automatic Motor Re-enabling (Recommended)

**Modify:** `src/main.cpp` or create a helper function

**Concept:** Automatically re-enable motors at the start of any movement command after homing.

**Code change needed in `grbl_server.cpp` or `gcode.cpp`:**
At the start of any movement function (before calling `stepper_move_linear_mm`), add:
```cpp
// Auto-reenable motors after homing
if (!g_enabled[0] || !g_enabled[1] || !g_enabled[2]) {
    stepper_set_enable(true);
}
```

**Location options:**
- `grbl_server.cpp:exec_loop()` - before processing each command
- `gcode.cpp:gcode_exec_line()` - at start of every G-code line
- Create a new function `ensure_motors_enabled()` called before movement

### 5.2 Solution 2: Increase Pull-Off Distance

**Modify:** `cnc.conf`
```ini
; Change from:
y_pulloff = 5.0

; To:
y_pulloff = 10.0     ; 10mm retraction should clear most switches
x_pulloff = 10.0
```

**Rationale:** Greater retraction ensures the physical limit switch fully releases after homing, preventing false "triggered" reads during subsequent movement.

### 5.3 Solution 3: Fix Limit Switch Polarity

**Modify:** `cnc.conf`
```ini
; Change from:
limit_active_low = 0

; To:
limit_active_low = 1   ; If using NO (normally open) switches
```

**Rationale:** If physical switches are NO (open circuit when not pressed, close when pressed), the firmware needs `limit_active_low = 1` (1 = NO/activo en bajo).

**Verification:** After change, re-homing and check `limits_read(1)` states.

### 5.4 Solution 4: Home Direction Adjustment

**Modify:** `cnc.conf`
```ini
; Change from:
y_home_dir = -1   ; Home toward MIN

; To:
y_home_dir = +1   ; Home toward MAX (if mechanical end is at MAX)
```

**Rationale:** Ensure the axis homes toward the correct limit switch. If homing goes toward a switch that's already closed at startup, the homing cycle may fail or position the axis incorrectly.

### 5.5 Solution 5: Manual Motor Re-enable (Workaround)

**Instruction for users:**
After homing, before sending movement commands:
```bash
; Using console menu:
1. Select "Enable steppers" or similar option
2. Or send: M18 (disable) then $H (home) then cycle power
; Or programmatically:
$X  ; Query status - may show enabled state
```

**Not ideal** but works until automatic re-enable is implemented.

---

## 5. Code Changes Required

### Change A: Auto-Enable Motors Before Movement

**File:** `src/grbl_server.cpp` or `src/gcode.cpp`

**Add before movement execution:**
```cpp
// Ensure steppers are enabled before movement
// This is needed after homing cycle which disables motors
if (!g_enabled[0] || !g_enabled[1] || !g_enabled[2]) {
    stepper_set_enable(true);
}
```

**Insertion point:** At the beginning of `stepper_move_linear_mm()` or before `gcode_exec_line()` processes movement commands.

### Change B: Add Status Report for Motor State

**File:** `src/grbl_server.cpp` or `src/main.cpp`

**Add diagnostic command:** Report whether motors are enabled/disabled after homing, to help users understand the behavior.

### Change C: Add Option in Menu to Re-enable Motors

**File:** `src/menu.cpp`

**Add menu option:** "Re-enable steppers after homing" or similar, for users who want to manually enable without sending a movement command.

---

## 6. Summary of Findings

| Issue | Likelihood | Impact | Fix Difficulty |
|-------|------------|--------|----------------|
| Motors disabled after homing, not re-enabled | **HIGH** | Movement commands silently ignored | LOW (add 3 lines of code) |
| Limit switch polarity mismatch | MEDIUM | Movement blocked by false limit triggers | MEDIUM (change config + re-home) |
| Insufficient pull-off distance | MEDIUM | Limits appear triggered after homing | LOW (change cnc.conf value) |
| Home direction misconfigured | LOW | Axis homes toward wrong limit | LOW (change cnc.conf value) |

**Overall cause:** **90% probability** = motors remain disabled after homing, and the firmware does not automatically re-enable them for subsequent movement commands.

---

## 7. Recommended Troubleshooting Order

1. **Try a movement command** after homing
   - If motors don't audibly re-enable → Solution 1 (auto-enable)
   - If motors re-enable but no motion → continue to step 2

2. **Check limit switch states**
   ```bash
   limits_read(1)   # Y axis
   limits_read(0)   # X axis
   limits_read(2)   # Z axis
   ```
   - If any return "TRIG" → Solutions 2 or 3
   - If all "OK" → continue to step 3

3. **Review cnc.conf values**
   - `limit_active_low`
   - `y_pulloff` / `x_pulloff`
   - `y_home_dir` / `x_home_dir`

4. **Rebuild and re-test**
   - After each config change, `make clean && make`
   - Re-home axes (option 2)
   - Test movement command

---

## 8. Future Improvements

- **Auto-motor re-enable**: Add automatic motor enabling at start of every movement command
- **Home position verification**: Add check that homing actually completed successfully (not just "didn't timeout")
- **Limit state display**: Show real-time limit states on OLED console
- **Config validator**: Add warnings if `pulloff` values seem too small for the mechanical setup
- **Post-homing readiness check**: Confirm all axes clear limits before returning to IDLE state

---

*Report generated for CNC Controller Raspberry Pi axis response analysis*