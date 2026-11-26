#ifndef GEMINI_ESP32_MIC_TASK_H
#define GEMINI_ESP32_MIC_TASK_H

// Starts the microphone task. While listening it builds 100 ms Gemini audio
// frames; while stopped it drains the I2S input and idles.
void micTaskStart();

#endif  // GEMINI_ESP32_MIC_TASK_H
