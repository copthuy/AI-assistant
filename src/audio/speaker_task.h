#ifndef GEMINI_ESP32_SPEAKER_TASK_H
#define GEMINI_ESP32_SPEAKER_TASK_H

#include <stdint.h>

// Starts the task that drains Gemini reply PCM into the MAX98357A.
void speakerTaskStart();

// Temporarily hands exclusive ownership of I2S1 to the radio task. The
// speaker task acknowledges only after it is no longer inside i2s_write(), so
// audioOutEnd()/audioOutBegin() can be called safely by the radio task.
bool speakerPathSuspend(uint32_t timeoutMs);
void speakerPathResume();

#endif  // GEMINI_ESP32_SPEAKER_TASK_H

