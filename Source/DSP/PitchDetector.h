#pragma once

#include <vector>
#include <cmath>
#include <atomic>
#include <algorithm>

namespace timbre
{
/** Buffer circular simples: a thread de audio escreve, a interface le uma copia dos ultimos N samples. */
class CaptureRing
{
public:
    static constexpr int kSize = 8192;

    void push (const float* data, int n) noexcept
    {
        int w = writePos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            buf[(size_t) w] = data[i];
            w = (w + 1) & (kSize - 1);
        }
        writePos.store (w, std::memory_order_release);
    }

    void copyLatest (float* dest, int n) const noexcept
    {
        const int w = writePos.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            dest[i] = buf[(size_t) ((w - n + i) & (kSize - 1))];
    }

private:
    std::vector<float> buf = std::vector<float> ((size_t) kSize, 0.0f);
    std::atomic<int> writePos { 0 };
};

/** Detector de afinacao YIN (de Cheveigne & Kawahara), adequado para guitarra (~55 Hz a 1.4 kHz). */
class PitchDetector
{
public:
    struct Result { float frequency = 0.0f; float confidence = 0.0f; float rms = 0.0f; };

    static constexpr int kWindow = 2048;

    Result detect (const float* x, double sampleRate)
    {
        Result r;
        double sumSq = 0;
        for (int i = 0; i < kWindow; ++i) sumSq += (double) x[i] * x[i];
        r.rms = (float) std::sqrt (sumSq / kWindow);
        if (r.rms < 0.002f) return r;

        const int W = kWindow / 2;
        const int tauMin = std::max (2, (int) (sampleRate / 1400.0));
        const int tauMax = std::min (W - 1, (int) (sampleRate / 55.0));

        diff.assign ((size_t) tauMax + 2, 0.0f);
        for (int tau = 1; tau <= tauMax + 1; ++tau)
        {
            float s = 0.0f;
            for (int j = 0; j < W; ++j)
            {
                const float d = x[j] - x[j + tau];
                s += d * d;
            }
            diff[(size_t) tau] = s;
        }

        // diferenca normalizada cumulativa
        cmnd.assign (diff.size(), 1.0f);
        float running = 0.0f;
        for (int tau = 1; tau <= tauMax + 1; ++tau)
        {
            running += diff[(size_t) tau];
            cmnd[(size_t) tau] = running > 0.0f ? diff[(size_t) tau] * (float) tau / running : 1.0f;
        }

        int best = -1;
        constexpr float threshold = 0.12f;
        for (int tau = tauMin; tau <= tauMax; ++tau)
        {
            if (cmnd[(size_t) tau] < threshold)
            {
                while (tau + 1 <= tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        }
        if (best < 0) return r;

        // interpolacao parabolica
        float t = (float) best;
        if (best > 1 && best < tauMax)
        {
            const float a = cmnd[(size_t) best - 1], b = cmnd[(size_t) best], c = cmnd[(size_t) best + 1];
            const float den = a - 2.0f * b + c;
            if (std::abs (den) > 1e-9f) t += 0.5f * (a - c) / den;
        }

        r.frequency = (float) (sampleRate / t);
        r.confidence = 1.0f - cmnd[(size_t) best];
        return r;
    }

private:
    std::vector<float> diff, cmnd;
};
} // namespace timbre
