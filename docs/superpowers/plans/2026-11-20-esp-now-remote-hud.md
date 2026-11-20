# ESP-NOW Remote HUD Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the current dense remote-controller LCD page with the approved 160x80 flight HUD from Figma.

**Architecture:** Keep the ST7735S framebuffer and drawing primitives. Add HUD-specific RGB565 colors and a single state-priority renderer in `firmware/remote/main/main.c`. The renderer uses fixed 160x80 geometry and displays telemetry, command state, and transition messages without requiring a font-library expansion.

**Tech Stack:** C99, ESP-IDF 5.5.4, ST7735S, 5x7 bitmap font, ESP-NOW telemetry.

---

### Task 1: Add HUD color tokens

**Files:**
- Modify: `firmware/components/rc_display/include/rc_display.h`

- [x] **Step 1: Add RGB565 aliases for the Figma palette**

Add constants for background, header, panel, primary text, secondary text, cyan, yellow, safe amber, armed green, failsafe red, and border.

- [x] **Step 2: Build the shared components**

Run: `pwsh -File firmware/tools/build-all.ps1`

Expected: both projects compile.

### Task 2: Implement the state-priority HUD

**Files:**
- Modify: `firmware/remote/main/main.c`

- [x] **Step 1: Add reusable HUD drawing helpers**

Add helpers for outlined panels, centered text, compact signed channel values, horizontal/vertical indicators, mode chips, and state selection.

- [x] **Step 2: Replace `render_screen`**

Use the approved layout:

```text
Header y=0..12: state badge, link/RSSI, battery
Main y=14..59: THR panel, STR panel, servo panel
Footer y=61..79: state message and HI/EXP/TRM chips
```

State priority:

```text
button fault -> PAIRING -> LINK LOST -> TRIM -> ARMED -> SAFE
```

- [x] **Step 3: Preserve live values**

Display battery voltage, RSSI, throttle, steering, servo 1, servo 2, rate, expo, and trim state from `rc_control_snapshot_t`.

- [x] **Step 4: Build the firmware**

Run: `idf.py build` in `firmware/remote`.

Expected: link succeeds and the generated image fits the factory partition.

### Task 3: Verify and flash

**Files:**
- Output: `firmware/remote/build/esp_now_remote.bin`
- Reference: `screenshots/esp-now-rc-hud.png`

- [x] **Step 1: Run the full project build**

Run: `pwsh -File firmware/tools/build-all.ps1`

Expected: no compiler errors.

- [x] **Step 2: Flash the remote**

Run: `idf.py -p COM14 flash monitor`

Expected: LCD shows the new HUD and remains stable for at least 30 seconds.

- [ ] **Step 3: Verify all five visual states**

Check `SAFE`, `ARMED`, `LINK LOST`, `PAIRING`, and `TRIM MODE`. Verify that no header, footer, or main-panel text overlaps.
