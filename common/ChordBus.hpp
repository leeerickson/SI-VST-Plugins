// The SI chord bus: how SI Chord Sender hands a track's audio to SI Harmony (chords) and
// SI Talkover (a voice to make room for) without any routing.
//
// A small block of named shared memory (per user session) holds 16 slots. A sender claims a slot,
// labels it ("Piano", "Music"...) and writes its track's audio (mono) into the slot's ring, with a
// heartbeat. SI Harmony lists the live slots by label, and reads the chosen one as if it were its
// sidechain. Because it is OS shared memory, it also works when the DAW runs plugins in separate
// processes.
//
// Timing: the reader takes the newest audio each block. The sender may run just before or just
// after the reader in the host's cycle, so the two can be one block apart; SI Harmony's 0.3 s
// look-ahead makes that irrelevant for hearing chords.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <random>
#include <algorithm>

#if defined(_WIN32)
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# ifndef NOMINMAX
#  define NOMINMAX
# endif
# include <windows.h>
#else
# include <sys/mman.h>
# include <sys/stat.h>
# include <fcntl.h>
# include <unistd.h>
#endif

namespace afx {
namespace bus {

static constexpr uint32_t kMagic = 0x53494342u;   // "SICB"
static constexpr uint32_t kVersion = 1;
static constexpr int kSlots = 16;
static constexpr int kRing = 1 << 16;             // ~1.4 s at 48 kHz
static constexpr int kLabels = 20;
static const char* const kLabelNames[kLabels] = {
    "Music", "Full Mix", "Piano", "Keys", "Acoustic Guitar", "Electric Guitar", "Bass", "Strings",
    "Pads", "Synth", "Organ", "Band", "Track A", "Track B", "Track C", "Track D",
    "Mic", "Host", "Guest", "Voice"   // added in 1.10: voices for SI Talkover
};
static constexpr int kMic = 16;                   // the first voice name; SI Harmony lists only the ones before it
static constexpr int64_t kAliveMs = 1500;         // a sender that wrote within this is live
static constexpr int64_t kStaleMs = 30000;        // a claimed slot silent this long can be taken over

#if ATOMIC_LLONG_LOCK_FREE != 2 || ATOMIC_INT_LOCK_FREE != 2
# error "the chord bus needs lock-free 32 and 64-bit atomics"
#endif

struct Slot {
    std::atomic<uint32_t> state;        // 0 free, 1 claimed
    std::atomic<uint32_t> label;
    std::atomic<uint32_t> rate;
    std::atomic<uint32_t> block;        // the sender's host block size (it writes this much at once)
    std::atomic<uint64_t> owner;        // random id of the claiming sender
    std::atomic<int64_t>  heartbeatMs;  // last write by the sender
    std::atomic<int64_t>  readerMs;     // last read by any SI Harmony (so the sender can say it is heard)
    std::atomic<uint64_t> writePos;     // samples written so far
    float ring[kRing];
};
struct Shared {
    std::atomic<uint32_t> magic;
    std::atomic<uint32_t> version;
    uint32_t reserved[14];
    Slot slots[kSlots];
};

inline int64_t nowMs() {
    using namespace std::chrono;
    return (int64_t)duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// the mapping, opened once per plugin binary and kept for its lifetime (nullptr if unavailable)
inline Shared* shared() {
    static Shared* s = []() -> Shared* {
        void* p = nullptr;
#if defined(_WIN32)
        HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)sizeof(Shared),
                                      L"Local\\StreamingIdiot.ChordBus.1");
        if (!h) return nullptr;
        p = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared));
        if (!p) { CloseHandle(h); return nullptr; }
        // the handle stays open on purpose: the mapping lives as long as the plugin binary
#else
        const int fd = shm_open("/si_chordbus_1", O_RDWR | O_CREAT, 0600);
        if (fd < 0) return nullptr;
        struct stat st;
        if (fstat(fd, &st) != 0) { close(fd); return nullptr; }
        if ((size_t)st.st_size < sizeof(Shared) && ftruncate(fd, (off_t)sizeof(Shared)) != 0) { close(fd); return nullptr; }
        p = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (p == MAP_FAILED) return nullptr;
#endif
        Shared* sh = static_cast<Shared*>(p);
        // new shared memory is zero-filled; the first user stamps it
        uint32_t expect = 0;
        if (sh->magic.compare_exchange_strong(expect, kMagic)) sh->version.store(kVersion);
        else if (expect != kMagic) return nullptr;
        if (sh->version.load() != kVersion) return nullptr;
        return sh;
    }();
    return s;
}

// ---------------------------------------------------------------- the sender side
class Sender {
public:
    Sender() {
        std::random_device rd;
        id_ = ((uint64_t)rd() << 32) ^ (uint64_t)rd() ^ (uint64_t)(uintptr_t)this;
        if (id_ == 0) id_ = 1;
    }
    ~Sender() { release(); }

    // claim a slot (or keep ours), with this label. Safe to call often.
    bool claim(int label) {
        Shared* sh = shared();
        if (!sh) return false;
        if (slot_ >= 0 && sh->slots[slot_].owner.load() == id_) { sh->slots[slot_].label.store((uint32_t)label); return true; }
        slot_ = -1;
        const int64_t now = nowMs();
        for (int pass = 0; pass < 2 && slot_ < 0; ++pass) {
            for (int i = 0; i < kSlots; ++i) {
                Slot& s = sh->slots[i];
                if (pass == 0) {
                    uint32_t free_ = 0;
                    if (!s.state.compare_exchange_strong(free_, 1u)) continue;
                    s.owner.store(id_);
                } else {   // second pass: take over a slot whose owner went away without letting go
                    if (now - s.heartbeatMs.load() < kStaleMs) continue;
                    uint64_t old = s.owner.load();
                    if (!s.owner.compare_exchange_strong(old, id_)) continue;
                    s.state.store(1u);
                }
                s.label.store((uint32_t)label);
                s.writePos.store(0);
                s.heartbeatMs.store(now);
                slot_ = i;
                break;
            }
        }
        return slot_ >= 0;
    }
    void release() {
        Shared* sh = shared();
        if (!sh || slot_ < 0) return;
        Slot& s = sh->slots[slot_];
        uint64_t me = id_;
        if (s.owner.compare_exchange_strong(me, 0)) { s.heartbeatMs.store(0); s.state.store(0); }
        slot_ = -1;
    }
    // the host's block size: the sender may write this much in one go (several write() calls)
    void setBlock(uint32_t frames) { block_ = frames; }
    // publish a block of the track (mono)
    void write(const float* mono, uint32_t n, uint32_t rate) {
        Shared* sh = shared();
        if (!sh || slot_ < 0) return;
        Slot& s = sh->slots[slot_];
        if (s.owner.load(std::memory_order_relaxed) != id_) { slot_ = -1; return; }   // taken over
        uint64_t w = s.writePos.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < n; ++i) s.ring[(w + i) & (kRing - 1)] = mono[i];
        s.rate.store(rate, std::memory_order_relaxed);
        s.block.store(block_ > n ? block_ : n, std::memory_order_relaxed);
        s.writePos.store(w + n, std::memory_order_release);
        s.heartbeatMs.store(nowMs(), std::memory_order_relaxed);
    }
    bool claimed() const { return slot_ >= 0; }
    // is an SI Harmony reading us right now?
    bool heard() const {
        Shared* sh = shared();
        if (!sh || slot_ < 0) return false;
        return nowMs() - sh->slots[slot_].readerMs.load(std::memory_order_relaxed) < kAliveMs;
    }
    int slot() const { return slot_; }
private:
    uint64_t id_ = 1;
    int slot_ = -1;
    uint32_t block_ = 0;
};

// ---------------------------------------------------------------- the listening side
struct SenderInfo { int slot; int label; bool alive; uint32_t rate; };

// the senders on the bus right now (claimed slots)
inline int list(SenderInfo* out, int maxOut) {
    Shared* sh = shared();
    if (!sh) return 0;
    const int64_t now = nowMs();
    int n = 0;
    for (int i = 0; i < kSlots && n < maxOut; ++i) {
        const Slot& s = sh->slots[i];
        if (s.state.load() != 1u) continue;
        const int64_t hb = s.heartbeatMs.load();
        if (now - hb > kStaleMs) continue;
        out[n++] = { i, (int)s.label.load() % kLabels, now - hb < kAliveMs, s.rate.load() };
    }
    return n;
}

class Reader {
public:
    enum Status { kOff = 0, kLive = 1, kNotFound = 2 };

    // read the newest n samples of the sender with this label into out (mono). Returns the status;
    // out is silence unless it is kLive.
    Status read(int label, float* out, uint32_t n) {
        std::memset(out, 0, n * sizeof(float));
        Shared* sh = shared();
        if (label < 0 || !sh) { slot_ = -1; return label < 0 ? kOff : kNotFound; }
        const int64_t now = nowMs();
        // keep our slot while it still carries this label and is live, else look again
        if (slot_ >= 0) {
            const Slot& s = sh->slots[slot_];
            if (s.state.load(std::memory_order_relaxed) != 1u || (int)s.label.load(std::memory_order_relaxed) != label
                || s.owner.load(std::memory_order_relaxed) != owner_) slot_ = -1;
        }
        if (slot_ < 0) {
            for (int i = 0; i < kSlots; ++i) {
                const Slot& s = sh->slots[i];
                if (s.state.load() == 1u && (int)s.label.load() == label && now - s.heartbeatMs.load() < kAliveMs) {
                    slot_ = i; owner_ = s.owner.load(); readPos_ = 0; fresh_ = true; break;
                }
            }
            if (slot_ < 0) return kNotFound;
        }
        Slot& s = sh->slots[slot_];
        if (now - s.heartbeatMs.load(std::memory_order_relaxed) > kAliveMs) return kNotFound;
        s.readerMs.store(now, std::memory_order_relaxed);
        const uint64_t w = s.writePos.load(std::memory_order_acquire);
        // the sender writes in its host's blocks, which can be bigger than ours and land just before
        // or just after us: stay a steady distance behind (its block plus ours), so there is always
        // fresh audio to read and the stream stays continuous
        const uint64_t blk = std::min<uint64_t>(std::max<uint64_t>(s.block.load(std::memory_order_relaxed), n), kRing / 4);
        const uint64_t lag = blk + n;
        if (w < lag) return kLive;
        if (fresh_ || readPos_ > w || w - readPos_ < n || w - readPos_ > lag + blk + 4ull * n) { readPos_ = w - lag; fresh_ = false; }
        for (uint32_t i = 0; i < n; ++i) out[i] = s.ring[(readPos_ + i) & (kRing - 1)];
        readPos_ += n;
        return kLive;
    }
private:
    int slot_ = -1;
    uint64_t owner_ = 0, readPos_ = 0;
    bool fresh_ = true;
};

} // namespace bus
} // namespace afx
