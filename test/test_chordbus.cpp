// Tests for the chord bus (SI Chord Sender -> SI Harmony), including across two processes.
#include "../common/ChordBus.hpp"
#include "../common/HarmonyDSP.hpp"
#include <cstdio>
#include <vector>
#include <cmath>
#if !defined(_WIN32)
# include <sys/wait.h>
#endif

using namespace afx;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-62s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
static const double FS = 48000.0;

int main() {
#if !defined(_WIN32)
    shm_unlink("/si_chordbus_1");   // a clean bus for the test
#endif
    check(bus::shared() != nullptr, "The shared bus opens", 1);

    // ---- a sender appears in the list with its label, and is live while it writes
    {
        bus::Sender s; s.claim(2);   // Piano
        float blk[256]; for (int i = 0; i < 256; ++i) blk[i] = 0.1f;
        s.write(blk, 256, 48000);
        bus::SenderInfo info[16]; const int n = bus::list(info, 16);
        bool found = false; for (int i = 0; i < n; ++i) if (info[i].label == 2 && info[i].alive) found = true;
        check(n == 1 && found, "A sender shows up live under its label (senders listed)", n);
        s.claim(7);   // relabel to Strings
        bus::list(info, 16);
        check(info[0].label == 7, "Changing the sender's name is seen at once (label)", info[0].label);
        s.release();
        check(bus::list(info, 16) == 0, "Removing the sender frees its slot (senders left)", bus::list(info, 16));
    }

    // ---- the reader gets exactly the audio that was sent, block after block, in order
    {
        bus::Sender s; s.claim(0);
        bus::Reader r;
        std::vector<float> sent, got;
        float blk[256], out[256];
        int bad = 0;
        for (int b = 0; b < 400; ++b) {
            for (int i = 0; i < 256; ++i) { blk[i] = (float)(b * 256 + i); }
            s.write(blk, 256, 48000);
            const bus::Reader::Status st = r.read(0, out, 256);
            if (st != bus::Reader::kLive) ++bad;
            // a steady one block behind, sample for sample
            if (b >= 2) for (int i = 0; i < 256; ++i) if (out[i] != (float)((b - 1) * 256 + i)) { ++bad; break; }
        }
        check(bad == 0, "Reader receives the sender's audio sample for sample, one block behind (bad)", bad);
        // a reader that falls behind (e.g. a stall) catches up instead of lagging forever
        for (int b = 0; b < 20; ++b) { for (int i = 0; i < 256; ++i) blk[i] = (float)b; s.write(blk, 256, 48000); }
        r.read(0, out, 256);
        check(out[0] >= 18.f, "A reader that fell behind jumps to the newest audio (block read)", out[0]);
        // asking for a label nobody sends
        const bus::Reader::Status st = r.read(5, out, 256);
        check(st == bus::Reader::kNotFound, "Listening to a name with no sender reports not found (status)", st);
        // the sender can tell it is being heard
        r.read(0, out, 256);
        check(s.heard(), "The sender knows an SI Harmony is listening", s.heard());
    }

    // ---- the host's blocks differ: the sender writes 512 at a time, SI Harmony reads 32 at a time,
    //      and the sender may run before or after it in each cycle. The stream must stay continuous.
    for (int order = 0; order < 2; ++order) {
        bus::Sender s; s.claim(1);
        bus::Reader r;
        std::vector<float> got; float blk[512], out[32]; long k = 0;
        for (int cyc = 0; cyc < 80; ++cyc) {
            auto send = [&]() { for (int i = 0; i < 512; ++i) blk[i] = (float)(k++); s.setBlock(512); s.write(blk, 256, 48000); s.write(blk + 256, 256, 48000); };
            if (order == 0) send();
            for (int c = 0; c < 16; ++c) { r.read(1, out, 32); for (int i = 0; i < 32; ++i) got.push_back(out[i]); }
            if (order == 1) send();
        }
        int jumps = 0;
        for (size_t i = 2048; i < got.size(); ++i) if (got[i] != got[i - 1] + 1) ++jumps;
        check(jumps == 0, order == 0 ? "Big sender blocks, small reads: stream stays continuous (breaks)"
                                     : "...also when the sender runs after SI Harmony (breaks)", jumps);
    }

    // ---- two senders, the reader picks the right one
    {
        bus::Sender a, b; a.claim(2); b.claim(4);
        float pa[64], pb[64], out[64];
        for (int i = 0; i < 64; ++i) { pa[i] = 0.25f; pb[i] = -0.5f; }
        for (int k = 0; k < 4; ++k) { a.write(pa, 64, 48000); b.write(pb, 64, 48000); }
        bus::Reader r; r.read(4, out, 64);
        check(out[10] == -0.5f, "With two senders, the reader hears the one it chose (sample)", out[10]);
    }

#if !defined(_WIN32)
    // ---- across processes: a child process sends, this one listens (DAWs that sandbox plugins)
    {
        const pid_t pid = fork();
        if (pid == 0) {
            bus::Sender s; s.claim(9);   // Synth
            float blk[256];
            for (int b = 0; b < 200; ++b) { for (int i = 0; i < 256; ++i) blk[i] = 0.75f; s.write(blk, 256, 48000); usleep(5000); }
            s.release();
            _exit(0);
        }
        usleep(100000);
        bus::Reader r; float out[256]; int live = 0; float last = 0;
        for (int k = 0; k < 40; ++k) { if (r.read(9, out, 256) == bus::Reader::kLive) { ++live; last = out[100]; } usleep(5000); }
        int status = 0; waitpid(pid, &status, 0);
        check(live > 30 && last == 0.75f, "Another process's sender is heard (live reads of 40)", live);
    }
#endif

    // ---- end to end: chords from a sender instead of the sidechain
    {
        using namespace harm;
        const int prog[6][2] = { {60, qMaj}, {57, qMin}, {53, qMaj}, {55, qMaj}, {60, qMaj}, {57, qMin} };
        const double each = 2.0;
        const size_t n = (size_t)(FS * each * 6);
        std::vector<float> music(n, 0.f);
        for (int c = 0; c < 6; ++c) {
            std::vector<int> notes { prog[c][0] - 12 };
            for (int k = 0; k < 4; ++k) if (kQualIv[prog[c][1]][k] >= 0) notes.push_back(prog[c][0] + kQualIv[prog[c][1]][k]);
            const size_t a = (size_t)(c * each * FS), b = (size_t)((c + 1) * each * FS);
            for (int nn : notes) {
                const double f = midiToHz(nn);
                for (size_t i = a; i < b; ++i) {
                    const double t = (i - a) / FS; double s = 0;
                    for (int k = 1; k <= 6; ++k) s += std::sin(2 * M_PI * k * f * t) / (k * k);
                    music[i] += (float)(0.06 * s * std::exp(-t * 0.8) * std::min(1.0, t / 0.01));
                }
            }
        }
        bus::Sender s; s.claim(0);
        bus::Reader r;
        HarmonyEngine e; e.setSampleRate(FS);
        std::vector<float> quiet(256, 0.f), sc(256), ol(256), orr(256);
        for (size_t i = 0; i + 256 <= n; i += 256) {
            s.write(&music[i], 256, 48000);             // the music track's insert
            r.read(0, sc.data(), 256);                   // SI Harmony on the vocal track
            e.process(quiet.data(), quiet.data(), sc.data(), sc.data(), ol.data(), orr.data(), 256);
        }
        int ok = 0, tot = 0;
        for (int c = 1; c < 6; ++c)
            for (double off = 0.6; off < 1.9; off += 0.1) {
                const int64_t at = (int64_t)((c * each + off) * FS); ++tot;
                if (e.rootAt(at) == prog[c][0] % 12 && e.maskAt(at) == chordMask(prog[c][0] % 12, prog[c][1])) ++ok;
            }
        check(ok >= 0.85 * tot, "SI Harmony hears the chords through the bus (share correct)", ok * 1.0 / tot);
    }

#if !defined(_WIN32)
    shm_unlink("/si_chordbus_1");
#endif
    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
