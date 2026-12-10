// Prints SI Leveler's loudness reading for a raw stereo float32 file, and the integrated loudness of
// SI Leveler's output. Used by xcheck_loudness.py to compare against pyloudnorm (an independent
// ITU-R BS.1770-4 implementation).
//   kmeter_cli meter <file.f32> <rate>       -> loudness over the last 3 s (short-term), LUFS
//   kmeter_cli level <in.f32> <out.f32> <rate> <target>  -> writes SI Leveler's output
#include "../../common/FxLoudness.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace afx;
static std::vector<float> rd(const char* fn) {
    std::vector<float> v; FILE* f = std::fopen(fn, "rb"); if (!f) return v;
    float b[4096]; size_t n; while ((n = std::fread(b, 4, 4096, f)) > 0) v.insert(v.end(), b, b + n); std::fclose(f); return v;
}
int main(int argc, char** argv) {
    if (argc >= 4 && !std::strcmp(argv[1], "meter")) {
        const std::vector<float> x = rd(argv[2]); const double fs = std::atof(argv[3]);
        KMeter m; m.setSampleRate(fs);
        for (size_t i = 0; i + 1 < x.size(); i += 2) m.process(x[i], x[i + 1]);
        std::printf("%.4f\n", m.shortTerm());
        return 0;
    }
    if (argc >= 6 && !std::strcmp(argv[1], "level")) {
        const std::vector<float> x = rd(argv[2]); const double fs = std::atof(argv[4]);
        LevEngine e; e.setSampleRate(fs); e.setParam(lvTarget, (float)std::atof(argv[5])); e.reset();
        const size_t n = x.size() / 2;
        std::vector<float> l(n), r(n), ol(n), orr(n);
        for (size_t i = 0; i < n; ++i) { l[i] = x[2 * i]; r[i] = x[2 * i + 1]; }
        for (size_t i = 0; i < n; i += 256) { const uint32_t m = (uint32_t)std::min<size_t>(256, n - i); e.process(&l[i], &r[i], &ol[i], &orr[i], m); }
        FILE* f = std::fopen(argv[3], "wb");
        for (size_t i = 0; i < n; ++i) { const float s[2] = { ol[i], orr[i] }; std::fwrite(s, 4, 2, f); }
        std::fclose(f);
        return 0;
    }
    std::fprintf(stderr, "usage: kmeter_cli meter <f32> <rate> | level <in> <out> <rate> <target>\n");
    return 2;
}
