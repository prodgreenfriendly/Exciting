#pragma once
// Motor de Exciting: EQ paralela -> diferencia (EQ - seco) -> saturación -> suma al seco.
#include "params.h"
#include <vector>
#include <cstring>

struct Coeffs {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    // type: 0 low shelf, 1 campana, 2 high shelf (fórmulas RBJ)
    static Coeffs make(int type, double fs, double f, double q, double dB)
    {
        const double pi = 3.14159265358979323846;
        const double A = std::pow(10.0, dB / 40.0), w = 2 * pi * std::min(f, fs * 0.45) / fs;
        const double c = std::cos(w), al = std::sin(w) / (2 * q);
        double b0, b1, b2, a0, a1, a2;
        if (type == 1) {
            b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A;
            a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A;
        } else {
            // En los shelf se limita Q para evitar resonancias grandes.
            const double k = 2 * std::sqrt(A) * std::sin(w) / (2 * std::min(q, 1.5));
            const double s = type == 0 ? 1.0 : -1.0;
            b0 = A * ((A + 1) - s * (A - 1) * c + k);
            b1 = s * 2 * A * ((A - 1) - s * (A + 1) * c);
            b2 = A * ((A + 1) - s * (A - 1) * c - k);
            a0 = (A + 1) + s * (A - 1) * c + k;
            a1 = s * -2 * ((A - 1) + s * (A + 1) * c);
            a2 = (A + 1) + s * (A - 1) * c - k;
        }
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }
    double magnitude(double f, double fs) const
    {
        const double w = 2 * 3.14159265358979323846 * f / fs;
        const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
    }
};

struct State {
    double s1 = 0, s2 = 0;
    double run(const Coeffs& c, double x)
    {
        const double y = c.b0 * x + s1;
        s1 = c.b1 * x - c.a1 * y + s2;
        s2 = c.b2 * x - c.a2 * y;
        return y;
    }
};

inline int bandType(int b) { return b == 0 ? 0 : (b == kNumBands - 1 ? 2 : 1); }

inline double shape(int algo, int mode, double x)
{
    static const double drives[] = {1.5, 3.0, 8.0};
    const double d = drives[mode], u = d * x;
    switch (algo) {
    case 0: case 1: { // válvula: tanh asimétrica
        const double bias = algo == 0 ? 0.3 : 0.65, t = std::tanh(bias);
        return (std::tanh(u + bias) - t) / (d * (1 - t * t));
    }
    case 2: { const double v = std::clamp(u, -1.5, 1.5); return (v - 4.0 / 27.0 * v * v * v) / d; }
    case 3: return x / std::sqrt(1 + u * u);
    case 4: return (u >= 0 ? 1 - std::exp(-u) : (std::exp(0.6 * u) - 1) / 0.6) / d;
    case 5: return std::tanh(u - 0.07 * std::tanh(u * 10)) / d;
    case 6: {
        static const double levels[] = {256, 64, 16};
        return std::round(x * levels[mode]) / levels[mode];
    }
    case 7: return std::clamp(u, -0.7, 0.7) / d;
    case 8: case 9: {
        static const double amounts[] = {0.35, 0.65, 1.0};
        const double r = algo == 8 ? std::fabs(x) : std::max(x, 0.0);
        return x + amounts[mode] * (r - x);
    }
    default: return x;
    }
}

// Sobremuestreo FIR de fase lineal (sinc + ventana Kaiser). Latencia total: kTaps muestras.
class Resampler {
public:
    static constexpr int kTaps = 48;
    void prepare(int factor)
    {
        L = factor;
        const int n = kTaps * L + 1;
        h.assign(n, 0.0);
        const double pi = 3.14159265358979323846, beta = 8.0, fc = 0.47 / L;
        auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        double sum = 0;
        for (int i = 0; i < n; ++i) {
            const double m = i - (n - 1) / 2.0, r = 2.0 * i / (n - 1) - 1;
            const double sinc = m == 0 ? 2 * fc : std::sin(2 * pi * fc * m) / (pi * m);
            h[i] = sinc * i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta);
            sum += h[i];
        }
        for (double& v : h) v /= sum;
        reset();
    }
    void reset()
    {
        std::memset(upHist, 0, sizeof(upHist));
        downHist.assign(h.size() * 2, 0.0);
        upPos = downPos = 0;
    }
    void up(double x, double* out)
    {
        upPos = upPos == 0 ? kTaps : upPos - 1;
        upHist[upPos] = upHist[upPos + kTaps + 1] = x;
        const double* z = upHist + upPos;
        for (int p = 0; p < L; ++p) {
            double acc = 0;
            for (int k = 0, i = p; i < (int)h.size(); ++k, i += L) acc += h[i] * z[k];
            out[p] = acc * L;
        }
    }
    double down(const double* in)
    {
        const int n = (int)h.size();
        double out = 0;
        for (int p = 0; p < L; ++p) {
            downPos = downPos == 0 ? n - 1 : downPos - 1;
            downHist[downPos] = downHist[downPos + n] = in[p];
            if (p == 0) // diezmado: solo se calcula una de cada L salidas
                for (int i = 0; i < n; ++i) out += h[i] * downHist[downPos + i];
        }
        return out;
    }
private:
    int L = 1, upPos = 0, downPos = 0;
    std::vector<double> h, downHist;
    double upHist[2 * (kTaps + 1)] = {};
};

class Engine {
public:
    std::atomic<float> peakIn{0}, peakOut{0};

    static int latencyFor(int os) { return os == 0 ? 0 : Resampler::kTaps; }

    void prepare(double sampleRate)
    {
        fs = sampleRate;
        for (int c = 0; c < 2; ++c) { up4[c].prepare(4); dn4[c].prepare(4); up16[c].prepare(16); dn16[c].prepare(16); }
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) {
            up4[c].reset(); dn4[c].reset(); up16[c].reset(); dn16[c].reset();
            std::memset(delayRaw[c], 0, sizeof(delayRaw[c]));
            std::memset(delayIn[c], 0, sizeof(delayIn[c]));
            dcX[c] = dcY[c] = 0;
        }
        std::memset(st, 0, sizeof(st));
        pos = 0; first = true; currentOs = -1;
    }

    // p = valores normalizados. in/out pueden ser el mismo búfer. channels = 1 o 2.
    void process(const float* const* in, float* const* out, int channels, int frames, const double* p)
    {
        float pkIn = 0, pkOut = 0;
        const int os = (int)toPlain(kOversampling, p[kOversampling]);
        const int mode = (int)toPlain(kMode, p[kMode]);
        const bool deEmph = p[kDeEmphasis] >= 0.5;
        if (os != currentOs) {
            for (int c = 0; c < 2; ++c) { up4[c].reset(); dn4[c].reset(); up16[c].reset(); dn16[c].reset(); }
            std::memset(st, 0, sizeof(st));
            currentOs = os;
        }
        const int L = os == 0 ? 1 : (os == 1 ? 4 : 16);
        const int lat = latencyFor(os);
        const double fsHi = fs * L, dcR = 1 - 2 * 3.14159265358979323846 * 8 / fsHi;

        for (int start = 0; start < frames; start += 32) {
            const int n = std::min(32, frames - start);
            const double k = first ? 1.0 : 1 - std::exp(-n / (0.015 * fs));
            auto smooth = [&](double& v, double target) { v += k * (target - v); if (std::fabs(target - v) < 1e-6) v = target; };
            smooth(inG, std::pow(10.0, toPlain(kInput, p[kInput]) / 20));
            smooth(outG, std::pow(10.0, toPlain(kOutput, p[kOutput]) / 20));
            smooth(mix, p[kMix]);
            smooth(byp, p[kBypass] >= 0.5 ? 1.0 : 0.0);
            Coeffs eq[kNumBands], de[kNumBands];
            int algo[kNumBands], chan[kNumBands];
            for (int b = 0; b < kNumBands; ++b) {
                auto v = [&](int f) { return toPlain(bandParam(b, f), p[bandParam(b, f)]); };
                smooth(sGain[b], v(bOn) >= 0.5 ? v(bGain) : 0.0);
                smooth(sFreq[b], p[bandParam(b, bFreq)]);
                smooth(sQ[b], p[bandParam(b, bQ)]);
                const double f = toPlain(bandParam(b, bFreq), sFreq[b]), q = toPlain(bandParam(b, bQ), sQ[b]);
                eq[b] = Coeffs::make(bandType(b), fsHi, f, q, sGain[b]);
                de[b] = Coeffs::make(bandType(b), fsHi, f, q, -sGain[b]);
                algo[b] = (int)v(bAlgo);
                chan[b] = (int)v(bChan);
            }
            first = false;

            for (int i = start; i < start + n; ++i) {
                double raw[2], x[2], hi[2][16], wet[2][16];
                for (int c = 0; c < 2; ++c) {
                    raw[c] = in[channels == 2 ? c : 0][i];
                    if (!std::isfinite(raw[c])) raw[c] = 0;
                    x[c] = raw[c] * inG;
                    if (os == 1) up4[c].up(x[c], hi[c]);
                    else if (os == 2) up16[c].up(x[c], hi[c]);
                    else hi[c][0] = x[c];
                }
                for (int j = 0; j < L; ++j) {
                    const double l = hi[0][j], r = hi[1][j];
                    double sat[2] = {0, 0}, clean[2] = {0, 0};
                    for (int b = 0; b < kNumBands; ++b) {
                        const int ch = chan[b];
                        const double src[2] = {ch == 3 ? 0.5 * (l + r) : ch == 4 ? 0.5 * (l - r) : ch == 2 ? r : l, r};
                        double d[2] = {0, 0};
                        for (int s = 0; s < (ch == 0 ? 2 : 1); ++s) {
                            d[s] = shape(algo[b], mode, st[b][s][0].run(eq[b], src[s]) - src[s]);
                            const double comp = st[b][s][1].run(de[b], d[s]);
                            if (deEmph) d[s] = comp;
                        }
                        double* dst = algo[b] == 10 ? clean : sat;
                        switch (ch) {
                        case 0: dst[0] += d[0]; dst[1] += d[1]; break;
                        case 1: dst[0] += d[0]; break;
                        case 2: dst[1] += d[0]; break;
                        case 3: dst[0] += d[0]; dst[1] += d[0]; break;
                        default: dst[0] += d[0]; dst[1] -= d[0]; break;
                        }
                    }
                    for (int c = 0; c < 2; ++c) { // filtro DC solo en la parte saturada
                        const double y = sat[c] - dcX[c] + dcR * dcY[c];
                        dcX[c] = sat[c]; dcY[c] = y;
                        wet[c][j] = y + clean[c];
                    }
                }
                const int rd = (pos - lat + kDelay) % kDelay;
                for (int c = 0; c < 2; ++c) {
                    delayRaw[c][pos] = raw[c]; delayIn[c][pos] = x[c];
                    const double w = os == 1 ? dn4[c].down(wet[c]) : os == 2 ? dn16[c].down(wet[c]) : wet[c][0];
                    const double processed = (delayIn[c][rd] + mix * w) * outG;
                    const double y = processed + byp * (delayRaw[c][rd] - processed);
                    if (c < channels) {
                        out[c][i] = (float)y;
                        pkIn = std::max(pkIn, (float)std::fabs(x[c]));
                        pkOut = std::max(pkOut, (float)std::fabs(y));
                    }
                }
                pos = (pos + 1) % kDelay;
            }
        }
        // El editor los pone a cero al leerlos.
        if (pkIn > peakIn.load()) peakIn = pkIn;
        if (pkOut > peakOut.load()) peakOut = pkOut;
    }

private:
    static constexpr int kDelay = 128;
    double fs = 44100, inG = 1, outG = 1, mix = 1, byp = 0;
    double sGain[kNumBands] = {}, sFreq[kNumBands] = {}, sQ[kNumBands] = {};
    double delayRaw[2][kDelay] = {}, delayIn[2][kDelay] = {}, dcX[2] = {}, dcY[2] = {};
    State st[kNumBands][2][2];
    Resampler up4[2], dn4[2], up16[2], dn16[2];
    int pos = 0, currentOs = -1;
    bool first = true;
};
