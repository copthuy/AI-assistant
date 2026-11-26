#ifndef GEMINI_ESP32_GEMINI_TOOLS_H
#define GEMINI_ESP32_GEMINI_TOOLS_H

#include <ArduinoJson.h>

#include <cstddef>

// Central registry for Gemini function-calling commands.
//
// A command is registered once in gemini_tools.cpp with:
//   * its JSON function declaration, and
//   * a handler with the uniform GeminiToolHandler signature.
// The transport layer only knows about the registry, so adding a command does
// not require touching the WebSocket/session code.

using GeminiToolHandler = bool (*)(JsonVariantConst args, char* result,
                                   size_t resultLen);

// Appends the comma-separated function declaration objects (without the outer
// {"functionDeclarations":[...]}) and keeps `used` NUL-terminated.
// Returns false when dst is too small.
bool geminiToolsAppendDeclarations(char* dst, size_t cap, size_t* used);

// Runs the handler registered for `name`. On an unknown name it writes a short
// error into `result` and returns false.
bool geminiToolsDispatch(const char* name, JsonVariantConst args, char* result,
                         size_t resultLen);

#endif  // GEMINI_ESP32_GEMINI_TOOLS_H
