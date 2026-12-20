# Reaction-Time Game — 8051 Embedded C

Bare-metal reaction-time game built and demoed on real 8051 hardware for
CECS 262 (Microcontrollers) at CSULB. Press to start, wait for **GO!**, and
hit the button as fast as you can — your time and best time show on an
HD44780 LCD. Jump early and you get "Too soon!"; wait past 9.999 s and it's
"Too slow!"

## How it works

- **1 ms system tick** — Timer 0 in Mode 1 with a 64534 (0xFC16) reload at
  12 MHz, driving a `volatile` millisecond counter from the ISR. Reads are
  protected by briefly disabling the Timer 0 interrupt, and all timing uses
  subtraction so counter wraparound is handled.
- **Non-blocking state machine** — `ST_IDLE → ST_ARMED → ST_DELAY →
  ST_REACT → ST_HOLD`. No blocking delays in the main loop; every wait is a
  timestamp comparison against the tick.
- **Random delay** — a free-running seed increments while idle, so the
  1–4 s "Get ready..." wait depends on when you press.
- **Debounced input** — the button is polled through its own
  released/pressed/debounce state machine (20 ms of silence confirms a
  release), so one press = one event.
- **LCD driver from scratch** — HD44780 in 8-bit mode with busy-flag
  polling, pointer-walk string output, messages stored in code memory, and
  4-digit zero-padded number formatting via division/modulo.
- **Hardware debug signals** — a 2 Hz heartbeat LED proves the main loop is
  alive, a spare pin toggles every tick for oscilloscope verification, and a
  reaction LED lights on GO! so timing can be scope-checked against the LCD.

## Hardware

| Signal | Pin |
|---|---|
| Button (active-low) | P0.0 |
| LCD data (8-bit) | P1 |
| LCD RS / RW / E | P2.0 / P2.1 / P2.2 |
| Heartbeat LED | P3.5 |
| 1 ms tick (scope) | P3.6 |
| Reaction LED | P3.7 |

## Built with

Embedded C (Keil C51), 8051 microcontroller, HD44780 LCD, oscilloscope
verification of tick period and reaction timing.

## What I learned

Timer-interrupt timekeeping, writing ISRs that stay short (reload first,
no calls), state-machine design instead of `delay()` spaghetti, switch
debounce in software, and debugging hardware/software together with a scope
— including an active-low LED that looked dead until the wiring was traced.
