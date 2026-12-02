// Max Payne 3 KEX: files the lab aids write into plugins\traces\ (the match trace, squad.cpp's trace.inc, and the
// level survey, survey.cpp). Text goes through a buffer and reaches the file when the buffer is full, at Flush and
// at Close.
#pragma once
#include <cstddef>

namespace kex {

class LabFile {
public:
    LabFile() = default;
    LabFile(const LabFile&) = delete;
    LabFile& operator=(const LabFile&) = delete;
    ~LabFile() { Close(); }

    // Makes plugins\traces\<kind>-<local date and time>-L<level>.txt. False when it cannot be made. `name` gets the
    // file's name (for the log), `stamp` the local date and time as "YYYY-MM-DD HH:MM:SS"; each holds `size` characters.
    bool Open(const char* kind, int level, char* name, char* stamp, size_t size);
    // One printf-style piece of text (at most kLongestLine - 1 characters; the rest is cut). Nothing when not open.
    void Print(const char* format, ...) __attribute__((format(printf, 2, 3)));
    void Flush();
    void Close();
    bool IsOpen() const { return handle_ != nullptr; }
    size_t Buffered() const { return used_; }
    // Bytes printed since Open (written or still in the buffer).
    long long Bytes() const { return bytes_; }

    static const size_t kLongestLine = 512;

private:
    static const size_t kBuffer = 64 * 1024;
    void* handle_ = nullptr;
    size_t used_ = 0;
    long long bytes_ = 0;
    char buffer_[kBuffer];
};

}  // namespace kex
