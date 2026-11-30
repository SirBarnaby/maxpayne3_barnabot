// Max Payne 3 KEX: log file next to the plugin. One line per event, flushed at once.
#pragma once

namespace kex {

// Opens "<plugin folder>\MP3Kex.log"; the previous run's log is kept as MP3Kex.prev.log.
void LogOpen(void* pluginModule);

// printf-style line with an "elapsed seconds" prefix. Safe from any thread.
void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// UTF-16 text (paths, command line) to UTF-8 in a caller buffer.
const char* Utf8(const wchar_t* text, char* out, int outSize);

}  // namespace kex
