#pragma once
#include <cstdint>

namespace wsm::core {

// Tells whether the guest is really using its disks, from QEMU's block counters.
// The qcow2 file's size can't: it stays put while the guest reads, or rewrites clusters that are
// already allocated, which macOS's installer does for minutes at a time.
class DiskActivity {
public:
    // Above this the guest is working, not idling.
    static constexpr uint64_t kBusyBytesPerSecond = 2ull * 1024 * 1024;

    // io_bytes: bytes read and written since QEMU started. Call about every 20 s.
    bool observe(uint64_t io_bytes, int64_t now_ms) {
        const bool first = last_ms_ < 0;
        const bool restarted = !first && io_bytes < last_bytes_;   // a new QEMU counts from zero
        const uint64_t delta = first || restarted ? 0 : io_bytes - last_bytes_;
        const int64_t ms = first ? 0 : now_ms - last_ms_;
        last_bytes_ = io_bytes;
        last_ms_ = now_ms;
        if (first || restarted) return true;                       // nothing to compare with yet
        return ms > 0 && delta * 1000 / static_cast<uint64_t>(ms) >= kBusyBytesPerSecond;
    }

private:
    uint64_t last_bytes_ = 0;
    int64_t last_ms_ = -1;
};

} // namespace wsm::core
