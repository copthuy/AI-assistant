#include "portal_ui.h"

#include <Arduino.h>
#include <cstdio>

#include "button.h"
#include "config.h"
#include "config_portal.h"
#include "credentials.h"
#include "roboeyes_display.h"

void runConfigPortal(RoboEyesDisplay& display, Gp1Button& button) {
    char msg[256];
    snprintf(msg, sizeof(msg),
             "Cấu hình WiFi\nAP: %s\nMật khẩu: %s\n%s",
             CONFIG_PORTAL_SSID, CONFIG_PORTAL_PASSWORD, CONFIG_PORTAL_URL);
    display.ShowText(msg, 600000);

    if (!configPortalBegin()) {
        display.ShowText("Không tạo được AP cấu hình", 600000);
        for (;;) {
            delay(1000);
        }
    }

    for (;;) {
        configPortalLoop();
        if (button.update() == Gp1Button::LONG) {
            if (!credentialsComplete()) {
                display.ShowText("Chưa có cấu hình WiFi/API key", 3000);
            } else {
                display.ShowText("Đang thoát cài đặt...", 600000);
                delay(800);
                ESP.restart();
            }
        }
        delay(5);
    }
}
