# CNC Controller RPi - Homing Analysis Report

## Overview
This report analyzes the homing/limit switch functionality for the 3-axis CNC controller running on Raspberry Pi. The codebase implements axis homing for X, Y, and Z axes with configurable min/max limit homing.

## Homing Configuration

### Axis Limits and Directions (from `cnc.conf`)

| Axis | Home Dir | `use_min_limit` | Target Limit |
|------|----------|-----------------|--------------|
| X    | -1 (MIN) | `true`          | MIN          |
| Y    | -1 (MIN) | `true`          | MIN          |
| Z    | +1 (MAX) | `false`         | MAX          |

**Configuration source:**
- `x_home_dir = -1` → X homes to MIN limit
- `y_home_dir = -1` → Y homes to MIN limit
- `z_home_dir = 1` → Z homes to MAX limit

These values are read in `limits_init()` (cnc_limits.cpp:54-56):
```c
g_homing_defaults[0].use_min_limit = (cnf.x_home_dir < 0);
g_homing_defaults[1].use_min_limit = (cnf.y_home_dir < 0);
g_homing_defaults[2].use_min_limit = (cnf.z_home_dir < 0);
```

### Default Homing Parameters (fallback before config load)

```c
static HomingParams g_homing_defaults[3] = {
    {1000.0f, 250.0f, 5.0f, true,  true},  // X: seek, locate, pull-off, min-limit, active-low
    {1000.0f, 250.0f, 5.0f, true,  true},  // Y: seek, locate, pull-off, min-limit, active-low
    {400.0f,  100.0f, 10.0f, true, true}   // Z: seek, locate, pull-off, min-limit, active-low
};
```

**Note:** The defaults set `use_min_limit = true` for all axes, but these are **overridden** by `limits_init()` based on `cnc.conf` home_dir values. The Z default of `use_min_limit = true` would be corrected to `false` when `z_home_dir = 1` is set in config.

## Homing Sequence Per Axis

The function `limits_homming_axis(int axis)` (cnc_limits.cpp:188-270) implements a 3-step homing procedure:

### Step 1: Seek Limit
- Move toward the target limit (MIN or MAX) at `speed_seek` velocity
- Uses `stepper_move_raw_until_limit()` which checks the limit sensor **in every step**
- When the limit triggers, movement stops immediately
- Timeout after `max_mm + pull_off_distance + 10.0` mm of travel

### Step 2: Pull-off Retreat
- Retract away from the limit by `pull_off_distance` mm at `speed_locate` velocity
- Only retreats; this step does not check the switch

### Step 3: Verify and Set Position
- Read limit states to confirm the switch is now free
- If the switch is still triggered after retreat, homing fails (the free-switch check is done here)
- Set machine position:
  - **MIN homing**: `position = 0.0`
  - **MAX homing**: `position = max_travel` (e.g., Z = 250mm)

## Limit Sensor Detection Before Movement

**The code correctly detects limit sensor state before continuing movement.**

In `stepper_move_raw_until_limit()` (stepper.cpp:600-663), the main loop (lines 637-654) checks the limit state on every step:

```c
for (long i = 0; i < abs_steps; i++) {
    if (stepper_estop_triggered()) { if (error) *error = true; break; }
    bool min_t = false, max_t = false;
    limits_axis_triggered(axis, &min_t, &max_t);  // <-- Sensor read per step
    bool expected = positive ? max_t : min_t;
    bool opposite = positive ? min_t : max_t;
    if (expected) { hit = true; break; }  // <-- STOP when limit triggered
    if (opposite && !opposite_at_start) { if (error) *error = true; break; }
    // ... step the motor
}
```

Note: the opposite limit is only reported as an error if it was not already
active when the move started (the axis may be moving away from it).

This satisfies the requirement: **"el codigo primero debe detectar el estado del sensor de limites antes que ejecutar el movimiento"** (the code must first detect the limit sensor state before executing the movement).

## Homing Order: `limits_home_all()`

The function home all axes in this order (cnc_limits.cpp:272-318):

1. **Z axis first** (homes to MAX - raises Z up)
2. **X axis** (homes to MIN)
3. **Y axis** (homes to MIN)

```c
bool limits_home_all(void) {
    // 1) Z first
    if (limits_homming_axis(2)) { ... }
    // 2) X second
    if (limits_homming_axis(0)) { ... }
    // 3) Y third
    if (limits_homming_axis(1)) { ... }
}
```

This order is logical because:
- Z homes to MAX (up), clearing the work area
- Then X and Y can home to their respective MIN limits
- If any axis fails, the process stops and returns false

## Coherence Check

### ✅ Correct Behavior

1. **X homes to MIN** - Confirmed via `x_home_dir = -1` → `use_min_limit = true`
2. **Y homes to MIN** - Confirmed via `y_home_dir = -1` → `use_min_limit = true`
3. **Z homes to MAX** - Confirmed via `z_home_dir = 1` → `use_min_limit = false`
4. **Limit sensor checked per step** - Confirmed in `stepper_move_raw_until_limit()`
5. **Homing order Z → X → Y** - Logical and implemented
6. **Pull-off retraction** - Implemented with axis-specific distances (X: 5mm, Y: 5mm, Z: 10mm)
7. **Post-retreat verification** - Checks limits are free after pull-off

### ⚠️ Potential Considerations

1. **Default parameter mismatch**: The `g_homing_defaults` initial values set `use_min_limit = true` for all axes, but these are override-corrected in `limits_init()`. New users should ensure `cnc.conf` home_dir values are set correctly.

2. **No undo on partial failure**: If `limits_home_all()` fails partway (e.g., Z succeeds but X fails), the Z axis may have already moved. The function stops but doesn't physically return axes to previous positions. This is typical for embedded CNC firmware where the machine state must be managed externally.

3. **Z MAX homing sets position to `max_mm`**: After Z homes to MAX, the machine position is set to `cnf.z_max_travel` (250mm by default). `gcode_set_origin_after_home()` then sets `M.g92[2] = 0` and `M.g5x[2] = 0`, so Z stays in machine coordinates: the top limit is `z_max_travel` (250 mm), not zero. This keeps positive Z G-code (e.g. `G0 Z5`) inside the travel range.

## CNC Usage Validity

The implementation corresponds to a **standard 3-axis CNC controller** (router/mill style) with the following characteristics:

- **X-axis**: Minimum limit homing (common for machines where X=0 is the mechanical left side)
- **Y-axis**: Minimum limit homing (common for machines where Y=0 is the front mechanical side)
- **Z-axis**: Maximum limit homing (common for z=0 being the table surface, and homing raises the Z axis to its top limit)

This configuration is consistent with GRBL and other popular CNC firmwares where:
- X and Y typically home to MIN (0,0) corner
- Z homes to MAX (top of travel), then work origin is set at the table surface

The code correctly implements the "2) Home todos los ejes" option with proper sensor detection, pull-off retraction, and verification that limits are clear after homing.

## Files Modified/Analyzed

- `src/cnc_limits.cpp` - Core homing implementation
- `src/stepper.cpp` - Limit-aware movement functions
- `src/gcode.cpp` - G-code homing command (`G28`)
- `cnc.conf` - Configuration for home directions and polarities
- `include/cnc_limits.h` - Interface definitions