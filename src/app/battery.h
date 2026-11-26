#ifndef GEMINI_ESP32_BATTERY_H
#define GEMINI_ESP32_BATTERY_H

// Reads the GP2 battery divider and returns 0..100. `valid` is false when the
// measured voltage is outside the plausible Li-ion range (USB-only / no cell).
// `usbPlugged` is true while a USB host is present, so the UI can show the
// charging frame.
int batteryReadPercent(bool& valid, bool& usbPlugged);

#endif  // GEMINI_ESP32_BATTERY_H
