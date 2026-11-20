# ESP-NOW RC 160x80 Flight HUD

## Goal

Design a 160x80 landscape TFT interface for the ESP32-C3 remote controller. The
screen must prioritize safety state, radio health, battery voltage, and the
values needed during flight. The layout must remain practical for the existing
ST7735S renderer and its small text primitives.

## Page Structure

Create a new Figma page named `ESP-NOW RC / 160x80 HUD`. Do not modify the
existing `Page 1` pedal-control frames.

The page contains five 160x80 state frames:

1. `RC / 01 SAFE LINKED`
2. `RC / 02 ARMED`
3. `RC / 03 LINK LOST`
4. `RC / 04 PAIRING`
5. `RC / 05 TRIM MODE`

Add a design-note frame containing the color tokens, typography, spacing, and
state behavior.

## Shared Grid

- Canvas: 160x80 px.
- Outer safe area: 2 px.
- Header: y=0..12.
- Main content: y=14..59.
- Footer: y=61..79.
- Panel border: 1 px.
- Primary value text: 13-16 px equivalent, pixel/mono style.
- Label and metadata text: 6-8 px equivalent, uppercase.
- Use no anti-aliased iconography that cannot be reproduced by the current
  5x7 bitmap font.

## Header

- Left status badge: x=2..45.
  - `SAFE`: amber.
  - `ARMED`: green.
  - `PAIRING`: cyan.
  - `LINK` failure is communicated by the red frame treatment.
- Center link status: x=48..104.
  - Green dot plus `-48 dBm` while linked.
  - Red `NO RX` when the link is lost.
- Right battery voltage: x=106..158.
  - White normally.
  - Red below 3.4 V.

## Main Content

Use three compact panels:

1. Throttle panel, x=2..52.
   - Label `THR`.
   - Primary percentage value.
   - Vertical fill bar.
2. Steering panel, x=54..104.
   - Label `STR`.
   - Signed centered value.
   - Horizontal center marker.
3. Servo panel, x=106..158.
   - Two rows, `S1` and `S2`.
   - Signed values and short bidirectional indicators.

Panel fill is dark navy, borders are muted blue-gray, and active values use
cyan or white.

## Footer

- Primary message area: x=2..96.
- Mode chips: x=98..158.
- Available chips: `HI`, `EXPO`, `TRIM`.
- Inactive chips are outlines; active chips use filled cyan or amber.

## States

### SAFE LINKED

- Amber `SAFE` badge.
- Normal link and battery data.
- Footer message `THROTTLE ZERO` or `LINK READY`.
- No alarm border.

### ARMED

- Green `ARMED` badge.
- Stronger green accent around the main value area.
- Footer message `MOTORS ARMED`.

### LINK LOST

- Deep red outer border and red header treatment.
- Header center reads `NO RX`.
- Main values are dimmed.
- Footer message `FAILSAFE / MOTORS OFF`.
- The state must remain unambiguous at a glance.

### PAIRING

- Cyan `PAIRING` badge.
- Footer message `HOLD D 2 SEC`.
- Display `30s` as the pairing timeout.
- Optional pulsing blue perimeter.

### TRIM MODE

- Cyan `TRIM` badge.
- Footer identifies the selected axis: `STR`, `S1`, or `S2`.
- Show the current trim offset and instruction `MOVE STICK`.
- Mode chips remain visible.

## Color Tokens

- Background: `#06141F`
- Header surface: `#0B2231`
- Panel surface: `#0E2635`
- Primary text: `#F4F8FA`
- Secondary text: `#8BA6B5`
- Cyan accent: `#20BDE8`
- Yellow accent: `#FFCD38`
- Safe amber: `#FFAD3D`
- Armed green: `#39D98A`
- Failsafe red: `#FF4D5A`
- Border: `#214A60`

## Implementation Constraints

- The visual must remain readable when rendered with the existing 5x7 font.
- Avoid gradients and thin detail below 1 px.
- Use uppercase English labels in the state frames.
- Include annotations identifying which values are live telemetry and which are
  command state.
