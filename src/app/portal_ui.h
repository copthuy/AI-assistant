#ifndef GEMINI_ESP32_PORTAL_UI_H
#define GEMINI_ESP32_PORTAL_UI_H

class Gp1Button;
class RoboEyesDisplay;

// Runs the blocking Wi-Fi setup portal until the user long-presses GP1 with
// complete credentials. Never returns on success; reboot is requested instead.
void runConfigPortal(RoboEyesDisplay& display, Gp1Button& button);

#endif  // GEMINI_ESP32_PORTAL_UI_H
