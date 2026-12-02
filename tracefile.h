// Max Payne 3 KEX: files the lab aids write into plugins\traces\ (the match trace, squad.cpp's trace.inc, and the
// level survey, peek.cpp).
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
    void Write(const char* data, size_t length);
    void Close();
    bool IsOpen() const { return handle_ != nullptr; }

private:
    void* handle_ = nullptr;
};

}  // namespace kex
