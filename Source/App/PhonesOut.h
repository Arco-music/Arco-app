#pragma once
// ARCO 2.7: the headphone mix (click, CUE, PREVIEW, as much main mix as you want) on ANOTHER device than the sound card -
// the Mac's own headphone socket, a second interface, a USB headset. Its clock is not the card's: a small ring buffer
// and a reader that runs a hair faster or slower keep the two together (no clicks, a few ms of delay).
#include <JuceHeader.h>
#include <atomic>
#include <vector>

namespace arco {

class PhonesOut : public juce::AudioIODeviceCallback {
public:
    static constexpr int N = 1 << 15, MASK = N - 1;

    // ---- the card's audio thread
    void push(const float* l, const float* r, int n) {
        auto w = wr.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) { L[(size_t) ((w + i) & MASK)] = l[i]; R[(size_t) ((w + i) & MASK)] = r[i]; }
        block.store(n, std::memory_order_relaxed);
        wr.store(w + n, std::memory_order_release);
    }
    std::atomic<double> srcRate { 48000.0 };
    bool active() const { return running.load(); }

    // ---- opening and closing (message thread)
    juce::String open(juce::AudioIODeviceType* type, const juce::String& name, double rate, int buffer) {
        close();
        if (type == nullptr || name.isEmpty()) return "no device";
        dev.reset(type->createDevice(name, {}));
        if (dev == nullptr) return "could not find " + name;
        juce::BigInteger outs; outs.setRange(0, 2, true);
        auto rates = dev->getAvailableSampleRates();
        double r = rates.contains(rate) ? rate : (rates.isEmpty() ? rate : rates[rates.size() - 1]);
        for (auto x : rates) if (x == 48000.0 && !rates.contains(rate)) r = x;
        auto err = dev->open({}, outs, r, juce::jmax(64, buffer));
        if (err.isNotEmpty()) { dev = nullptr; return err; }
        dev->start(this);
        running.store(true);
        return {};
    }
    void close() {
        running.store(false);
        if (dev != nullptr) { dev->stop(); dev->close(); dev = nullptr; }
    }
    juce::String deviceName() const { return dev != nullptr ? dev->getName() : juce::String(); }
    double deviceRate() const { return dev != nullptr ? dev->getCurrentSampleRate() : 0.0; }
    ~PhonesOut() override { close(); }

    // ---- the other device's thread
    void audioDeviceAboutToStart(juce::AudioIODevice* d) override { dstRate = juce::jmax(8000.0, d->getCurrentSampleRate()); rd = -1; }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int numOut, int n,
                                          const juce::AudioIODeviceCallbackContext&) override {
        for (int c = 0; c < numOut; ++c) if (out[c]) juce::FloatVectorOperations::clear(out[c], n);
        if (numOut < 1 || out[0] == nullptr) return;
        auto w = wr.load(std::memory_order_acquire);
        double target = (double) block.load(std::memory_order_relaxed) + n + 256;
        if (rd < 0 || w - rd < 2 || w - rd > N / 2) rd = (double) w - target;      // the start, or after a long gap: settle again
        if (rd < 0) return;
        double fill = (double) w - rd;
        double ratio = srcRate.load() / dstRate * (1.0 + juce::jlimit(-1.0, 1.0, (fill - target) / target) * 0.003);
        float* oR = numOut > 1 && out[1] != nullptr ? out[1] : nullptr;
        for (int i = 0; i < n; ++i) {
            if (rd + 1 >= (double) w) break;                                          // nothing more yet: silence, not old sound
            auto k = (juce::int64) rd; float f = (float) (rd - (double) k);
            float l0 = L[(size_t) (k & MASK)], l1 = L[(size_t) ((k + 1) & MASK)];
            float r0 = R[(size_t) (k & MASK)], r1 = R[(size_t) ((k + 1) & MASK)];
            out[0][i] = l0 + (l1 - l0) * f;
            if (oR) oR[i] = r0 + (r1 - r0) * f; else out[0][i] = 0.5f * (out[0][i] + r0 + (r1 - r0) * f);
            rd += ratio;
        }
        pulled.fetch_add(1, std::memory_order_relaxed);
    }
    std::atomic<int> pulled { 0 };

private:
    std::vector<float> L = std::vector<float>((size_t) N, 0.0f), R = std::vector<float>((size_t) N, 0.0f);
    std::atomic<juce::int64> wr { 0 };
    std::atomic<int> block { 512 };
    std::atomic<bool> running { false };
    double rd = -1, dstRate = 48000.0;
    std::unique_ptr<juce::AudioIODevice> dev;
};

} // namespace arco
