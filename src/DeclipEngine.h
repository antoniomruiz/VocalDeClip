#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace vocal {
struct Settings {
    float thresholdDb = -1.0f;
    float recovery = 1.0f;
    float outputDb = -6.0f;
    bool automatic = true;
    bool highQuality = true;
    bool compare = false;
    bool delta = false;
};

struct Report {
    int samples = 0;
    float threshold = 0.0f;
    float inputPeak = 0.0f;
    float outputPeak = 0.0f;
};

// Independent plateau detection and constrained interpolation. No restored
// sample can cross to the opposite polarity. All allocation is in prepare().
class DeclipEngine {
public:
    void prepare(double rate) {
        frame = std::clamp(int(std::ceil(rate * 0.008)), 64, 4096);
        maxGap = std::clamp(int(std::ceil(rate * 0.0025)), 6, frame - 8);
        for (auto& ch : channels) {
            ch.window.assign(size_t(frame * 3), 0.0f);
            ch.repaired.assign(size_t(frame), 0.0f);
            ch.dry.assign(size_t(frame), 0.0f);
        }
        reset();
    }
    void reset() {
        for (auto& ch : channels) {
            std::fill(ch.window.begin(), ch.window.end(), 0.0f);
            std::fill(ch.repaired.begin(), ch.repaired.end(), 0.0f);
            std::fill(ch.dry.begin(), ch.dry.end(), 0.0f);
        }
        cursor = 0;
        completed = {};
        moving = {};
        framesSeen = 0;
        gainReady = false; modeReady = false;
    }
    int latency() const { return frame * 2; }
    Report lastReport() const { return completed; }

    void process(float* const* audio, int numChannels, int numSamples, const Settings& s,
                 bool hostBypass = false) {
        if (frame == 0) return;
        const int n = std::clamp(numChannels, 0, 2);
        // Output smoothing prevents automation clicks; compare uses the same gain.
        const float targetGain = hostBypass ? 1.0f : std::pow(10.0f, s.outputDb / 20.0f);
        if (!gainReady) { gain = targetGain; gainReady = true; }
        const float mix = std::clamp(s.recovery, 0.0f, 1.0f);
        const float modeTarget = (hostBypass || s.compare) ? 0.0f : 1.0f;
        const float deltaTarget = (!hostBypass && !s.compare && s.delta) ? 1.0f : 0.0f;
        if (!modeReady) { wetMode = modeTarget; deltaMode = deltaTarget; modeReady = true; }
        for (int i = 0; i < numSamples; ++i) {
            gain += (targetGain - gain) * 0.002f;
            wetMode += (modeTarget - wetMode) * 0.003f;
            deltaMode += (deltaTarget - deltaMode) * 0.003f;
            for (int c = 0; c < n; ++c) {
                auto& ch = channels[size_t(c)];
                float x = audio[c][i];
                if (!std::isfinite(x)) x = 0.0f;
                ch.window[size_t(2 * frame + cursor)] = x;
                const float dry = ch.dry[size_t(cursor)];
                const float difference = (ch.repaired[size_t(cursor)] - dry) * mix * wetMode;
                const float y = ((1.0f - deltaMode) * dry + difference) * gain;
                audio[c][i] = y;
                moving.inputPeak = std::max(moving.inputPeak, std::abs(x));
                moving.outputPeak = std::max(moving.outputPeak, std::abs(y));
            }
            if (++cursor == frame) {
                cursor = 0;
                // frame j-1 is ready after receiving frame j. The first
                // frame consists of zero padding and preserves declared latency.
                int count = 0;
                float highest = 0.0f;
                for (int c = 0; c < n; ++c) {
                    auto& ch = channels[size_t(c)];
                    std::copy_n(ch.window.begin() + frame, frame, ch.dry.begin());
                    std::copy(ch.dry.begin(), ch.dry.end(), ch.repaired.begin());
                    if (framesSeen > 0) repair(ch, s, count, highest);
                    std::move(ch.window.begin() + frame, ch.window.end(), ch.window.begin());
                }
                framesSeen = std::min(framesSeen + 1, 3);
                completed = {count, highest, moving.inputPeak, moving.outputPeak};
                moving = {};
            }
        }
    }

private:
    struct Channel {
        std::vector<float> window, repaired, dry;
    };
    std::array<Channel, 2> channels;
    int frame = 0, maxGap = 0, cursor = 0, framesSeen = 0;
    Report completed{}, moving{};
    float gain = 1.0f, wetMode = 1.0f, deltaMode = 0.0f;
    bool gainReady = false, modeReady = false;

    // Stable regularised autoregression on a clean flank. A prediction is
    // accepted only when consistent with the clipped polarity and local scale.
    static constexpr int order = 8, context = 64;
    static bool predict(const std::vector<float>& x, int first, int step, int len, int n,
                        float* values, float level) {
        if (len < order * 2) return false;
        // chronological sequence from far flank towards clipped region.
        float a[order][order + 1]{};
        for (int t = order; t < len; ++t) {
            const float target = x[size_t(first + t * step)] / level;
            for (int i = 0; i < order; ++i) {
                const float vi = x[size_t(first + (t - i - 1) * step)] / level;
                for (int j = 0; j < order; ++j)
                    a[i][j] += vi * x[size_t(first + (t - j - 1) * step)] / level;
                a[i][order] += vi * target;
            }
        }
        for (int i = 0; i < order; ++i) a[i][i] += 0.001f;
        for (int i = 0; i < order; ++i) {
            int p = i;
            for (int j = i + 1; j < order; ++j)
                if (std::abs(a[j][i]) > std::abs(a[p][i])) p = j;
            if (std::abs(a[p][i]) < 1e-8f) return false;
            for (int j = i; j <= order; ++j) std::swap(a[i][j], a[p][j]);
            const float pivot = a[i][i];
            for (int j = i; j <= order; ++j) a[i][j] /= pivot;
            for (int k = 0; k < order; ++k) if (k != i) {
                const float mult = a[k][i];
                for (int j = i; j <= order; ++j) a[k][j] -= mult * a[i][j];
            }
        }
        std::array<float, order> history{};
        for (int i = 0; i < order; ++i)
            history[size_t(i)] = x[size_t(first + (len - 1 - i) * step)];
        for (int k = 0; k < n; ++k) {
            float y = 0.0f;
            for (int i = 0; i < order; ++i) y += a[i][order] * history[size_t(i)];
            if (!std::isfinite(y) || std::abs(y) > level * 4.0f) return false;
            values[k] = y;
            for (int i = order - 1; i > 0; --i) history[size_t(i)] = history[size_t(i - 1)];
            history[0] = y;
        }
        return true;
    }

    void repair(Channel& c, const Settings& s, int& count, float& highest) const {
        const auto& x = c.window;
        const int total = frame * 3;
        const float threshold = s.automatic ? 0.035f : std::pow(10.0f, s.thresholdDb / 20.0f);
        // Scan actual flat tops, including lower-level plateaus caused by
        // subsequent attenuation. The threshold is a lower bound, not a gate
        // applied indiscriminately to healthy high-amplitude samples.
        for (int i = 3; i < total - 4;) {
            const float first = x[size_t(i)];
            const float level = std::abs(first);
            const float eps = std::max(0.000001f, level * (s.automatic ? 0.000008f : 0.00002f));
            if (level < threshold * 0.997f || std::abs(x[size_t(i + 1)] - first) > eps) {
                ++i; continue;
            }
            int j = i + 1;
            while (j + 1 < total && std::abs(x[size_t(j + 1)] - first) <= eps) ++j;
            const int start = i, end = j, len = end - start + 1;
            i = end + 1;
            if (start >= 2 * frame || end < frame || end + 3 >= total ||
                len > maxGap || start < 3) continue;
            const float sign = first >= 0.0f ? 1.0f : -1.0f;
            const float l = sign * x[size_t(start - 1)];
            const float r = sign * x[size_t(end + 1)];
            const float dl = std::max(level - l, l - sign * x[size_t(start - 2)]);
            const float dr = std::max(level - r, r - sign * x[size_t(end + 2)]);
            // Both sides must head towards/away from the plateau. Reject
            // gradual zero-slope peaks, DC, sustained notes and drop-outs.
            if (l > level + eps || r > level + eps || dl < eps * 2.0f ||
                dr < eps * 2.0f) continue;
            const float span = float(len + 1);
            const float m0 = std::clamp(dl, 0.0f, 3.0f * level / span);
            const float m1 = -std::clamp(dr, 0.0f, 3.0f * level / span);
            std::array<float, 192> p{}, q{};
            bool ar = false;
            if (s.highQuality && len <= 192) {
                const int leftN = std::min(context, start);
                const int rightN = std::min(context, total - end - 1);
                ar = predict(x, start - leftN, 1, leftN, len, p.data(), level) &&
                     predict(x, end + rightN, -1, rightN, len, q.data(), level);
            }
            for (int t = 0; t < len; ++t) {
                const int idx = start + t;
                if (idx < frame || idx >= 2 * frame) continue;
                const float a = float(t + 1) / span, a2 = a*a, a3 = a2*a;
                float h = (2*a3 - 3*a2 + 1)*l + (a3 - 2*a2 + a)*span*m0
                        + (-2*a3 + 3*a2)*r + (a3 - a2)*span*m1;
                // Only trust model predictions if two independent flanks
                // agree. Otherwise fall back to constrained Hermite.
                if (ar) {
                    const float u = sign * p[size_t(t)], v = sign * q[size_t(len-1-t)];
                    if (u >= level * 0.98f && v >= level * 0.98f &&
                        std::abs(u-v) < level * 0.35f) {
                        const float pred = (1.0f-a)*u + a*v;
                        h = h*0.25f + pred*0.75f;
                    }
                }
                h = std::clamp(h, level, level * 3.0f);
                const float restored = sign * h;
                c.repaired[size_t(idx - frame)] = restored;
                if (std::abs(restored - x[size_t(idx)]) > 1e-6f) {
                    ++count;
                    highest = std::max(highest, level);
                }
            }
        }
    }
};
}
