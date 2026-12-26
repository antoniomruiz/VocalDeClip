#include "../src/DeclipEngine.h"
#include <cassert>
#include <iostream>
#include <numeric>
#include <random>

static std::vector<float> run(const std::vector<float>& input, double sr, vocal::Settings s,
                              int expectedLatency, int block = 137) {
    vocal::DeclipEngine e;
    e.prepare(sr);
    assert(e.latency() == expectedLatency);
    auto result = input;
    result.resize(input.size() + size_t(e.latency()), 0);
    for(size_t i = 0; i < result.size(); i += size_t(block)) {
        float* p = result.data() + i;
        e.process(&p, 1, int(std::min<size_t>(block, result.size() - i)), s);
    }
    result.erase(result.begin(), result.begin() + e.latency());
    return result;
}
static double mse(const std::vector<float>& a, const std::vector<float>& b) {
    double sum = 0;
    for(size_t i = 0; i < a.size(); ++i) {
        assert(std::isfinite(a[i]));
        double e = a[i] - b[i];
        sum += e * e;
    }
    return sum / a.size();
}
int main() {
    vocal::Settings s;
    s.outputDb = 0;
    constexpr double pi = 3.141592653589793;
    for (double sr : {44100.0,48000.0,96000.0,192000.0}) {
        int lat = 2 * int(std::ceil(sr * 0.008));
        const int n = int(sr * 0.25);
        std::vector<float> clean(n), healthy(n), clipped(n);
        for (int i = 0; i < n; ++i) {
            double t = i / sr;
            clean[i] = float(0.82 * std::sin(2*pi*247.0*t)
                              + 0.19 * std::sin(2*pi*494.0*t+0.22));
            healthy[i] = clean[i]*0.55f;
            clipped[i] = std::clamp(clean[i], -0.62f, 0.62f);
        }
        const auto untouched = run(healthy, sr, s, lat);
        const auto repaired = run(clipped, sr, s, lat);
        const double before = mse(clipped, clean), after = mse(repaired, clean);
        std::cout << sr << " Hz: MSE clipping " << before << " -> " << after
                  << "; improvement " << 10*std::log10(before/after) << " dB\n";
        // Digital-perfect pass-through on this clean signal; useful improvement.
        assert(mse(untouched, healthy) < 1e-8);
        assert(after < before * 0.85);
        s.compare = true;
        assert(mse(run(clipped,sr,s,lat), clipped) < 1e-10);
        s.compare = false;
        s.recovery = 0.0f;
        assert(mse(run(clipped,sr,s,lat), clipped) < 1e-10);
        s.recovery = 1.0f;
        s.delta = true;
        auto delta = run(clipped,sr,s,lat);
        for (size_t i=0;i<delta.size();++i) assert(std::abs(delta[i] - (repaired[i]-clipped[i])) < 2e-6f);
        s.delta = false;
        s.automatic = false;
        s.thresholdDb = -5;
        assert(mse(run(clipped,sr,s,lat),clean)<before*0.85);
        s.automatic = true;
        // Exact preservation of amplitude and alignment with arbitrary buffer sizes.
        assert(mse(run(clipped,sr,s,lat,17),repaired)<1e-12);
    }
    // DC and a long clipped area are left alone, rather than inventing content.
    std::vector<float> flat(4000, 0.8f);
    assert(mse(run(flat,48000,s,768),flat)<1e-12);
    vocal::DeclipEngine stereo;
    stereo.prepare(48000);
    std::vector<float> left(6000), right(6000);
    for(size_t i=0;i<left.size();++i) { left[i]=std::clamp(float(std::sin(i*.042)), -.7f,.7f); right[i]=.2f*float(std::sin(i*.091)); }
    auto originalRight = right;
    float* channels[] = { left.data(),right.data() };
    stereo.process(channels,2,int(left.size()),s);
    for(size_t i=768;i<right.size();++i) assert(std::abs(right[i]-originalRight[i-768])<1e-5f);
    std::cout << "All DSP checks passed.\n";
}
