# CNC Software Skills Documentation — For Raspberry Pi Console-Based Software

This document captures all the essential knowledge from the ncSender project for building your own CNC software on Raspberry Pi, running in console mode. It documents G-code handling, communication protocols, command processing, and all functional areas you'll need to implement.

---

## 1. Project Structure

Your Raspberry Pi CNC software should be organized similarly to ncSender's architecture:

```
your-cnc-software/
├── core/                    # Core library with interfaces, models, constants
│   ├── interfaces/          # IProtocolHandler, ICncController, ICommandProcessor
│   ├── models/              # MachineState, FirmwareData, GcodeFileModels
│   └── constants/           # GrblAlarms, GrblErrors
└── server/                  # Server/service layer (headless)
    ├── connection/          # Serial/Tcp/WebSocket transports
    ├── protocols/           # GrblHalProtocol, GrblProtocol, FluidNcProtocol
    ├── command-processor/   # Safety checks, M6/M98/$TLS/$PARK/$SAFEZ
    ├── job/                 # GcodeJobProcessor, JobManager
    └── gcode-files/         # GcodeFileService - file upload/load/cache
```

**Key Insight**: The `server/` layer can run headlessly on Raspberry Pi, accessible via console or network. The `core/` layer is firmware-agnostic and should be your foundation.

---

## 2. G-Code File Loading & Processing

### 2.1 File Loading

```csharp
// ncSender pattern for loading G-code files
public async Task LoadFileAsync(string filePath) {
    // Read file content
    var content = await File.ReadAllTextAsync(filePath);
    
    // Cache at ~/.config/ncSender/gcode-cache/current.gcode
    await File.WriteAllTextAsync(gcodeCachePath, content);
    
    // Apply plugin transforms if any
    content = ApplyPluginTransforms(content);
    
    // Estimate run time via GCodePreAnalyzer
    // (velocity continuity model with look-ahead)
}
```

**Storage locations** (Raspberry Pi):
- G-code files: `~/.config/ncSender/gcode-files/`
- Cache: `~/.config/ncSender/gcode-cache/current.gcode`

### 2.2 Processing Flow

```
JobManager.StartJobAsync()
    → GcodeJobProcessor.ProcessLinesAsync()
        → CommandProcessor.ProcessAsync(line)      // Safety checks
            → GrblTranslator.Translate(line)        // G-code translation
                → Send to controller via CncController
        → Broadcast progress via WebSocket/console
```

**Safety checks** (must implement):
- Door state check
- Hold state check  
- Bitfield validation
- Feed rate limits (jog: max 1000 mm/min with door closed)

---

## 3. CNC Controller Communication

### 3.1 Transports (Choose One)

#### Serial/USB Transport
```bash
# Raspberry Pi device files
/dev/ttyACM0  # Typical GRBL/grblHAL
/dev/ttyUSB0  # Alternative
# Settings: 115200 baud, 8N1, DTR/RTS enabled
```

```csharp
// ncSender SerialTransport pattern
var transport = new SerialTransport("/dev/ttyACM0", 115200);
transport.DataReceived += (s, e) => {
    // Line framing at newlines
    // Inline <status> reports spliced from responses
};
```

#### Ethernet/TCP Transport
```csharp
// ncSender TcpTransport pattern
var transport = new TcpTransport("192.168.1.100", 23); // port 23 common for GrblHAL telnet
// Same line framing as serial
// Fixed bug: filter '<' in PINSTATE labels that corrupt framing
```

### 3.2 Command Flow (Every Command)

```
1. Queue command with metadata (priority, timeout)
2. Queue consumer processes sequentially
3. Translator converts NGC → controller-specific
4. Send line, await "ok" response
5. Timeout handling:
   - Jog commands: 0.5-2s timeout
   - Other commands: indefinite wait
6. Parse status report on response
```

### 3.3 Protocol Detection

```csharp
// ncSender protocol detection sequence:
// 1. Send soft reset immediately on connect (\x18)
// 2. Read greeting: "Grbl 1.1h '$' for help" or "GrblHAL 1.1f '$' for help"
// 3. Match against IProtocolHandler.MatchesGreeting()
// 4. Select protocol handler, send init commands:
//    $G (view G-code modes)
//    $# (view parameters)
//    $$ (view settings)
// 5. Start status polling (100ms interval by default)
```

**Supported Protocols:**
- **GrblHAL**: Full support (modern, recommended)
- **Grbl 1.1**: Classic (Shapeoko, etc.) - probe/Toolchange translated automatically
- **FluidNC**: Supported over USB or Wi-Fi

---

## 4. G-Code Commands Complete Reference

### 4.1 Motion Commands

| G-Code | Description | Notes |
|--------|-------------|-------|
| G0 | Rapid move | Fastest move, respects max rates |
| G1 | Linear move | With F word for feed rate |
| G2/G3 | Circular arc | Clockwise/Counter-clockwise |
| G28 | Return to home | Machine home position |
| G30 | Return to probe point | Second home position |
| G33 | Thread cutting | Z-axis linear move |
| G53 | Coordinate system move | Machine coordinates, ignores WCS |
| G54-G59 | Work coordinate sets | 6 offset groups selectable |
| G54.1 | Parametric work offsets | Firmware-dependent |

### 4.2 Spindle & Coolant

| Command | Description |
|---------|-------------|
| M3 | Spindle on (CW) |
| M4 | Spindle on (CCW) |
| M5 | Spindle off |
| M7 | Coolant on (mist) |
| M8 | Coolant on (flood) |
| M9 | Coolant off |

### 4.3 Tool Change

| Command | Description |
|---------|-------------|
| M6 | Tool change + pause | NCsender handles: pause + read T word, send M6 |
| M61 | Set tool | T word only, no pause |
| T word | Select tool | e.g., T01 selects tool 1 |

### 4.4 Work Coordinates

| Command | Description |
|---------|-------------|
| G92 | Set coordinate system | Sets current position to new values |
| G54-G59 | Select work offset | Machining center style |
| G54.1 | Parametric offsets | e.g., G54.1 P0 X0 Y0 |

### 4.5 Jogging

```bash
# Format: $J=X Y Z F<feed>
$J=X10 F100    # Jog X+10 at 100 mm/min
$J=Y-5 F200    # Jog Y-5 at 200 mm/min
$J=Z0 F300     # Jog Z at 300 mm/min
```

**Safety**: Door closed → max feed 1000 mm/min. Clamp to soft limits (grblHAL) or reject out-of-travel (Grbl).

### 4.6 Real-Time Commands

| Key | Action |
|-----|--------|
| `!` | Feed hold (immediate stop) |
| `~` | Resume from hold |
| `Ctrl+X` or `\x18` | Soft reset (same as connect-time reset) |
| `?` | Status request |
| `Ctrl+C` | Hard cancel (may lose position) |

### 4.7 Macro Subprograms

```gcode
M98 P<id>    # Call subprogram P
M98 P100 L5   # Call program 100, repeat 5 times
```

ncSender expands these by default (unlike passing through to some firmwares).

### 4.8 ncSender-Specific Commands

| Command | Description |
|---------|-------------|
| $PARK | Move to park position |
| $SAFEZ | Move to safe Z height |
| $TLS | Tool length setup |
| $NCSENDER_CLEAR_MSG | Clear console message |

---

## 5. G-Code Translator (Essential Component)

The `GrblTranslator` (≈840 lines) is the heart of G-code processing. It must implement:

### 5.1 Expression Evaluation
- Convert parameters/expressions to plain numbers
- Handle o-word IF/ELSE/ENDIF flow control
- Support arithmetic and logical operations

### 5.2 Unit Conversion
- `$13=0` (default): reports in mm
- `$13=1`: reports in inches
- Convert inch reports to mm for internal state
- Track unit changes

### 5.3 M6 Translation (Grbl-specific)
```csharp
// Grbl: M6 → pause + T word
// grblHAL: M6 → pass through (T word only)

// ncSender implementation:
// On M6:
// 1. Pause execution
// 2. Extract T word value
// 3. Wait for user confirmation (new tool loaded)
// 4. Resume with G-code continuation
```

### 5.4 G43.1 Tool Length Offset
- Apply tool length compensation
- Track ToolLengthSet state
- Reset on soft reset or M5/M9

### 5.5 Line Length Limit
- Enforce 79-character line limit (Grbl legacy)
- Truncate or warn on exceedance

### 5.6 Inch/MM Conversion
```csharp
if ($13 == 1) { // inches
    // Convert all positions: mm → inches
    // Xmm → Xmm/25.4
}
```

### 5.7 Report Correction
Grbl doesn't report expressions; ncSender corrects this:
```csharp
GrblTranslator.CorrectReport() // Convert inch reports to mm
```

---

## 6. Console/Command Interface

### 6.1 Terminal Features

**Must-have console capabilities:**
- Command history with auto-scroll toggle
- Quick-control buttons (must-have):
  - Home ($H)
  - Unlock ($X)
  - Soft Reset (\x18)
  - Status Report (0x87 / `$` followed by appropriate)
  - Help ($I)
  - Controller ($$ - view all settings)
- Command input area (Send or Ctrl+Enter)
- Three optional tabs:
  - Macros (M98 expanded programs)
  - Tools (plugin system)
  - Events (program start/end G-code)

### 6.2 Vue Store API (if using Electron/Vue pattern)

```javascript
// useConsoleStore actions:
addOrUpdateCommandLine(payload) // Adds to terminal display
  // Skips job commands and $NCSENDER_ commands

onCncCommand // Subscribe to command events
onCncCommandResult // Subscribe to command results  
onCncData // Subscribe to raw status data

startAutoScrollBindings(onActivity) // Wire auto-scroll

clearConsole() // Clear terminal display
```

### 6.3 G-Code Preview Tab

- Monaco editor with ncSender syntax highlighting
- Read/view/edit mode depending on job state
- Show line count, progress, file name

---

## 7. Movement Commands Implementation

### 7.1 Job Movement (G-code Execution)

**Translation pipeline** (`GrblTranslator.Translate()`):
```
1. Convert expressions/parameters → plain numbers
2. Handle o-word IF/ELSE/ENDIF flow control
3. M6 → pause + T word (Grbl) or pass-through (grblHAL)
4. M61 → T word only
5. G43.1 → Apply tool length offset
6. Inch→mm conversion if $13=1
7. Enforce 79-char line limit
8. Correct reports for Grbl's lack of expressions
```

### 7.2 Homing

```bash
$H  # Home all axes
$H=X  # Home X only
$H=Y  # Home Y only
$H=Z  # Home Z only
```

**Prerequisites** (check before homing):
- `$22` bit 0 (homing enabled) must be applicable
- Machine not already homed, OR cycle clear
- Track in `MachineState.Homed` and `HomingCycle`

**Implementation sequence:**
1. Send `$H`
2. Wait for each axis to hit limit switch
3. Set machine zero at limit switch position
4. Record `Homed = true` in state

### 7.3 Jogging (Console Mode)

```bash
# Console jog command format
JOG X+10 F100   # Jog +10mm on X at 100 mm/min
JOG Y-5 F200    # Jog -5mm on Y at 200 mm/min
JOG Z+0 F300    # Jog Z at 300 mm/min
```

**Safety checks:**
- Door state → limit jog feed to 1000 mm/min
- Clamp to soft limits
- Jog cancel (0x85) on direction change

### 7.4 Movement Safety

**Door safety:**
- Block G0 rapid moves when door closed
- Block spindle starts (M3/M4/M7/M8) when door closed
- Visual indicator in console

**Hold state:**
- `!` (feed hold) → pause line execution
- `~` (resume) → continue from paused position
- Track `MachineState.Hold` in state

**Soft reset:**
- `\x18` or `Ctrl+X`
- Clears command buffer
- Resets controller state
- Must re-home after critical errors

---

## 8. Firmware Communication Handling

### 8.1 Protocol Handler Selection

```csharp
// ncSender protocol detection sequence (implement in your software):

1. On connect, send soft reset: \x18
2. Read controller greeting:
   - "Grbl 1.1h '$' for help" → GrblProtocol
   - "GrblHAL 1.1f '$' for help" → GrblHalProtocol
   - "FluidNC" → FluidNcProtocol
3. Match against IProtocolHandler.MatchesGreeting() 
4. Select handler, send init commands:
   $G (view G-code modes)
   $# (view parameters)
   $$ (view settings)
   $N0 (set line number start)
5. Start status polling (100ms default interval)
```

### 8.2 Status Report Parsing

**Format:** `<Status:...|MPos:...|WPos:...|WCO:...|FS:...|T:...|Pn:...|...>`

**Must parse these fields:**
```csharp
ParseStatusReport(rawReport) {
    return {
        status: // Grbl status bytes (bitfield: Alarm, Hold, Door, Cycle, etc.)
        homed: // Boolean, all axes homed?
        workspace: // Current G54-G59 selection
        tool: // Current tool number
        toolLengthSet: // Boolean, G43 active?
        feedrate: // Current feed rate mm/min
        spindle: // RPM + on/off + direction
        probe: // Probe state (if supported)
        mpos: // Machine position (X, Y, Z)
        wpos: // Work position (X, Y, Z)
        wco: // Work coordinate offset
        bf: // Block finish flag
        ln: // Line number
        pn: // Tool parameter
        axes: // Axes bitmask
    };
}
```

**Inline status** (spliced from responses):
```
G0 X10 <Idle|MPos:0,0,0>  → Status + MPos extracted
```

### 8.3 G-Code Modes Parsing

```csharp
ParseGCodeModes(rawReport) {
    // Extract from [GC:G0 G17 G21 G90 G94 M5 M9 T0 F0 S0]
    return {
        gcode: G0/G1/G2/G3/etc,
        plane: G17/G18/G21 (inches/mm),
        direction: G90/G91 (absolute/incremental),
        units: G20/G21 (inches/mm),
        spindle: M5/M3/M4 off/on,
        coolant: M7/M8/M9 off/on,
        tool: T0,
        feed: F0
    };
}
```

### 8.4 Unit Conversion

```csharp
// $13 = 0 (default): mm
// $13 = 1: inches

if (unitsAreInches) {
    // Convert all position reports: mm → inches
    // Convert all commanded positions: mm → inches
    // Track when unit change occurs via $ command
}
```

### 8.5 Error Handling

```csharp
// ncSender error mapping (implement GrblErrors equivalent)
function parseError(code) {
    switch(code) {
        case 1: return "Reset detected";
        case 2: return "Input error";
        case 3: return "Cycle start ignored";
        case 4: return "Feed hold";
        case 5: return "Error lock";
        case 6: return "Memory error";
        // ... 20+ codes total
    }
}

// HandleCommandError()
// - Map error code to message
// - On critical errors: soft reset (\x18)
// - On non-critical: display, allow resume
```

### 8.6 Door Safety

```csharp
// Block these when door closed:
// - G0 rapid moves
// - M3/M4/M5 spindle commands
// - M7/M8/M9 coolant commands
// - Show "Door Open" warning in console
```

---

## 9. Job Management

### 9.1 Job Lifecycle

```
Start Job
  → Load G-code file → cache
  → Safety checks (door, hold, bitfield)
  → Process first line
  → Enter RUNNING state
  → Progress tracking (currentLine, progressPercent, runtime)
  → On pause: ! (feed hold)
  → On stop: soft reset + stop
  → On complete: Idle state
```

### 9.2 Progress Tracking

```csharp
// Track these metrics:
progressPercent: number      // (currentLine / totalLines) * 100
currentLine: number          // Which line being processed
runtime: number              // Estimated/actual run time
lineTimer: NodeJS.Timeout    // Per-line timing
```

### 9.3 Pause/Resume

```bash
!      # Feed hold (immediate stop, line pauses)
~      # Resume from hold
```

**In code:**
```csharp
// Pause
jobProcessor.Pause() // Sends ! to controller, sets Hold state

// Resume  
jobProcessor.Resume() // Sends ~ to controller, clears Hold state
```

### 9.4 Job Stop

```bash
# Safe stop sequence:
// 1. Brief pause (reduces marks)
// 2. Soft reset (\x18)
// 3. Return to safe position

jobProcessor.Stop() // Implements safe stop
```

---

## 10. G-Code File Caching (Raspberry Pi)

```csharp
// ncSender file caching pattern
const gcodePaths = {
    // Storage directory
    gcodeFiles: path.join home('.config/ncSender/gcode-files'),
    // Current job cache
    currentGcode: path.join home('.config/ncSender/gcode-cache/current.gcode'),
    // Temporary/working
    workingGcode: tempPath
};

// On file load:
// 1. Read from gcodeFiles directory
// 2. Cache at currentGcode
// 3. Apply transforms
// 4. Pre-analyze for estimated runtime (GCodePreAnalyzer)
// 5. Broadcast gcode-updated event
```

**Pre-analysis** (`GCodePreAnalyzer`):
- Velocity continuity model
- Look-ahead for rapid moves
- Estimated run time calculation
- Store in cache for quick access

---

## 11. Plugin System (Optional but Powerful)

```csharp
// ncSender plugin transform pipeline
function ApplyPluginTransforms(gcodeContent) {
    // Each plugin can modify G-code on load
    // Common transforms:
    // - Scale coordinates
    // - Add tool changes
    // - Mirror/rotate part
    // - Post-process for specific firmware
    
    // Plugin interface:
    // { id: string, name: string, transform: (gcode: string) => string }
}
```

**Plugin points** (from ncSender code):
- `ApplyPluginTransforms()` called on file load
- Can modify before caching and job processing
- Useful for post-processing your own G-code

---

## 12. Headless Mode (Raspberry Pi Ideal)

For Raspberry Pi running without display:

```csharp
// Headless server setup
// 1. Run server only (no Electron UI)
// 2. Access via WebSocket from any browser on network
// 3. Or access via console/terminal directly

// ncSender headless pattern:
// - Server runs on Raspberry Pi
// - Connect via: nc -telnet <ip> 23  (or custom port)
// - Or: browser to http://<ip>:5000 (WebSocket endpoint)
// - All functionality available: console, file load, job control
// - G-code stored in ~/.config/ncSender/
```

**Ports:**
- Serial: `/dev/ttyACM0` at 115200
- TCP/WebSocket: Custom port (default setup uses network port)
- The server broadcasts state via WebSocket for browser access

---

## 13. Settings & Configuration

### 13.1 Firmware Settings Browser

```csharp
// Read firmware settings:
$#  // View all parameters (array of values)
$G  // View G-code modes
$$  // View all settings (comprehensive)

# Key parameters to expose in UI/console:
$1= .. $31=   // Grbl parameters
$#<n>       // Specific parameter
$CW       // Settings checkpoint
```

### 13.2 Import/Export Settings

```csharp
// Export current settings:
// 1. Send $$ to controller
// 2. Parse response (key: value pairs)
// 3. Save to ~/.config/ncSender/settings/export.json

// Import settings:
// 1. Load saved JSON
// 2. Validate parameters range
// 3. Send $<n>=<value> for each
// 4. Verify with $# response
```

### 13.3 Unit Settings

```csharp
$13=0  # Set mm (default)
$13=1  # Set inches
// Track this in MachineState.units (mm/inches)
```

---

## 14. Complete Command Reference for Console Software

### 14.1 Controller Commands (Send to Grbl/grblHAL/FluidNC)

| Category | Command | Format | Description |
|----------|---------|--------|-------------|
| **Status** | `?` | Single char | Request status report |
| **Homing** | `$H` | Dollar H | Home all axes |
| **Jog** | `$J=X Y Z F<feed>` | Dollar J= | Jog movement |
| **Reset** | `\x18` or `Ctrl+X` | Ctrl-X | Soft reset |
| **Hold** | `!` | Exclamation | Feed hold |
| **Resume** | `~` | Tilde | Resume from hold |
| **Unlock** | `$X` | Dollar X | unlock from alarm/lock |
| **Settings** | `$` | Dollar | View settings prompt |
| **Parameters** | `$#` | Dollar # | View all parameters |
| **All Settings** | `$$` | Dollar Dollar | View all settings |
| **Greeting** | None | Auto | Controller init string |

### 14.2 G-Code Motion Commands

| G-Code | Format | Description |
|--------|--------|-------------|
| G0 | G0 X... Y... F... | Rapid move |
| G1 | G1 X... Y... F... | Linear move with feed |
| G2/G3 | G2/3 X... Y... I... J... | Circular arc |
| G28 | G28 X Y Z | Return to home |
| G30 | G30 X Y Z | Return to probe point |
| G54-G59 | G54...G59 | Select work offset |
| G90 | G90 | Absolute positioning |
| G91 | G91 | Incremental positioning |
| G92 | G92 X Y Z | Set coordinate system |
| G53 | G53 X Y Z | Machine coordinates |

### 14.3 M-Code Commands

| M-Code | Format | Description |
|--------|--------|-------------|
| M3 | M3 S<rpm> | Spindle on CW |
| M4 | M4 S<rpm> | Spindle on CCW |
| M5 | M5 | Spindle off |
| M7 | M7 | Coolant mist on |
| M8 | M8 | Coolant flood on |
| M9 | M9 | Coolant off |
| M6 | M6 T<tool> | Tool change (with pause) |
| M61 | M61 T<tool> | Set tool (no pause) |

### 14.4 Coordinate & Work Offset Commands

| Command | Format | Description |
|---------|--------|-------------|
| G54 | G54 | Work offset 1 |
| G55 | G55 | Work offset 2 |
| G56 | G56 | Work offset 3 |
| G57 | G57 | Work offset 4 |
| G58 | G58 | Work offset 5 |
| G59 | G59 | Work offset 6 |
| G92 | G92 X Y Z | Set work coordinate |
| G54.1 | G54.1 P<num> X Y Z | Parametric work offset |

### 14.5 Real-Time Console Commands

| Key | Action | When Used |
|-----|--------|-----------|
| `!` | Feed hold | During job execution |
| `~` | Resume | After feed hold |
| `Ctrl+X` | Soft reset | On error or emergency |
| `?` | Status | Always, to update display |
| `Ctrl+C` | Hard cancel | Emergency only |

### 14.5 ncSender Internal Commands ( sent via console or job )

| Command | Format | Description |
|---------|--------|-------------|
| $PARK | $PARK | Move to park position |
| $SAFEZ | $SAFEZ | Move to safe Z |
| $TLS | $TLS | Tool length setup |
| $NCSENDER_CLEAR_MSG | Special | Clear console message |

---

## 15. Development Checklist for Raspberry Pi CNC Software

### 15.1 Foundation
- [ ] Set up project structure (core/, server/, models/)
- [ ] Implement IProtocolHandler interface
- [ ] Create MachineState model (all fields from ncSender)
- [ ] Define GrblAlarms and GrblErrors constants

### 15.2 Communication
- [ ] Implement SerialTransport (ttyACM/ttyUSB, 115200 baud, DTR/RTS)
- [ ] Implement TcpTransport (network connectivity)
- [ ] Protocol detection flow (greeting → init commands → status polling)
- [ ] Status report parsing (<Status:...|MPos:...|WPos:...>
- [ ] G-code modes parsing ([GC:...])

### 15.3 G-Code Processing
- [ ] G-code translator (GrblTranslator equivalent)
- [ ] Expression evaluation
- [ ] M6 tool change handling
- [ ] M98 macro expansion (or pass-through)
- [ ] G43.1 tool length offset
- [ ] Unit conversion ($13 mm/inches)
- [ ] 79-char line limit enforcement
- [ ] Report correction for Grbl limitations

### 15.4 Console Interface
- [ ] Terminal with command history
- [ ] Quick-control buttons ($H, $X, \x18, $$, $I)
- [ ] Command input (Send/Ctrl+Enter)
- [ ] Auto-scroll bindings
- [ ] G-code preview (Monaco or custom editor)

### 15.5 Job Management
- [ ] G-code file loading and caching
- [ ] Safety checks (door, hold, bitfield)
- [ ] Job start/stop/pause/resume
- [ ] Progress tracking (currentLine, progressPercent, runtime)
- [ ] Safe stop sequence

### 15.6 Firmware-Specific
- [ ] GrblHAL support (recommended)
- [ ] Grbl 1.1 support (with translated routines)
- [ ] FluidNC support (optional)
- [ ] Parameter/exposure of $# and $$ settings
- [ ] Door safety implementation

### 15.7 Raspberry Pi Specific
- [ ] Store data in ~/.config/ncSender/
- [ ] ARM64 compatibility
- [ ] Headless mode operation
- [ ] USB auto-detection for controllers
- [ ] Network/Ethernet fallback

### 15.8 Testing
- [ ] Test with actual CNC controller
- [ ] Test all G-code commands
- [ ] Test emergency stop/soft reset
- [ ] Test homing sequence
- [ ] Test jog movement in all axes
- [ ] Test pause/resume cycle
- [ ] Test error recovery

---

## 16. Key Differences: Grbl vs GrblHAL vs FluidNC

| Feature | Grbl 1.1 | grblHAL | FluidNC |
|---------|----------|---------|-----------|
| **M6 translation** | Pause + T word | Pass through (T word only) | Pass through |
| **Circular arcs G2/G3** | Full support | Full support | Full support |
| **Work offsets G54-G59** | 6 offsets | 6 offsets | 6 offsets + more |
| **Tool length G43** | Supported | Supported | Supported |
| **Expressions in G-code** | Not reported | Not reported (corrected) | Supported |
| **Probe support** | Limited | Limited | Better support |
| **WiFi/Network** | Not native | Not native | Native support |
| **Maximum features** | Basic | Extended | Most features |

**Recommendation for Raspberry Pi**: Start with grblHAL - it's the most actively maintained and has the best feature set for modern CNC machines. FluidNC is excellent if you have that firmware.

---

## 17. Data Persistence (Raspberry Pi)

**Storage locations** (all under `~/.config/ncSender/`):

```
~/.config/ncSender/
├── gcode-files/          # User's G-code files
├── gcode-cache/          # Cached current.gcode
├── settings/             # Exported/imported firmware settings
├── machines/             # Machine profiles (G54-G59 setups)
├── logs/                 # Operation logs
└── config.json           # User preferences (theme, units, etc.)
```

**Never hardcode paths** - always use `path.home()` or OS equivalent. On Raspberry Pi, this is `/home/pi/.config/ncSender/`.

---

## 18. Quick Start: Minimal Viable Console CNC Software

Based on ncSender's essentials, here's the minimum to implement:

```csharp
// Minimal console CNC software startup

1. Initialize protocol handler
2. Connect to /dev/ttyACM0 at 115200
3. Send \x18 (soft reset)
4. Read greeting, select protocol
5. Send $#, $$ to learn capabilities
6. Implement console loop:
   - Read user input
   - Parse command
   - Send to controller
   - Read response
   - Parse status report
   - Update display
7. Implement job processing:
   - Load G-code file
   - Safety checks
   - Process lines through translator
   - Track progress
   - Handle ! / ~ / \x18
```

**Then incrementally add:**
- Jog commands ($J=X Y Z F)
- Homing ($H)
- Work offsets (G54-G59)
- Spindle/coolant (M3/M4/M5/M7/M8/M9)
- Tool changes (M6)
- Full G-code support via translator

---

## 19. License & Legal

This project (ncSender) is dual-licensed:
- **GPL-3.0**: Open source - free to use/modify with source disclosure
- **Commercial**: Proprietary use requires separate license

For your own Raspberry Pi CNC software, you're free to use the knowledge documented here (which is system/architecture knowledge, not copyrighted code). Implement your own G-code translator and communication layer without copying ncSender's specific implementation.

---

*Document generated from ncSender codebase analysis on December 2026.*
*Target: Raspberry Pi console-based CNC software development.*