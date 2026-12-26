#define _USE_MATH_DEFINES
#include "../src/dsp.h"
#include <cstdio>
#include <chrono>
static int fails = 0;
static void check(bool ok, const char* what, double v) { printf("%s %s (%g)\n", ok ? "OK  " : "FALLO", what, v); fails += !ok; }

static double run(double* p, double fs, double freq, std::vector<float>& L, std::vector<float>& R, double amp = 0.3, bool antiphase = false)
{
    const int N = (int)fs;
    std::vector<float> iL(N), iR(N); L.assign(N, 0); R.assign(N, 0);
    for (int i = 0; i < N; ++i) { iL[i] = float(amp * std::sin(2 * M_PI * freq * i / fs)); iR[i] = antiphase ? -iL[i] : iL[i]; }
    static Engine e; e.prepare(fs);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < N; i += 441) {
        const float* in[2] = {&iL[i], &iR[i]}; float* out[2] = {&L[i], &R[i]};
        e.process(in, out, 2, std::min(441, N - i), p);
    }
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}
// amplitud de una componente en la segunda mitad de la señal
static double tone(const std::vector<float>& x, double fs, double f)
{
    double re = 0, im = 0; const size_t a = x.size() / 2;
    for (size_t i = a; i < x.size(); ++i) { re += x[i] * std::cos(2 * M_PI * f * i / fs); im += x[i] * std::sin(2 * M_PI * f * i / fs); }
    return 2 * std::sqrt(re * re + im * im) / (x.size() - a);
}

int main()
{
    const double fs = 44100;
    std::vector<float> L, R;
    double p[kNumParams];
    auto init = [&] { for (int i = 0; i < kNumParams; ++i) p[i] = toNorm(i, paramInfo(i).def); };
    auto set = [&](int id, double v) { p[id] = toNorm(id, v); };

    for (int os = 0; os < 3; ++os) { // ganancia 0 = transparente (salvo la latencia)
        init(); set(kOversampling, os); run(p, fs, 1000, L, R);
        const int lat = Engine::latencyFor(os); double err = 0;
        for (size_t i = 200; i < L.size(); ++i) err = std::max(err, std::fabs(L[i] - 0.3 * std::sin(2 * M_PI * 1000 * (double(i) - lat) / fs)));
        check(err < 1e-6, "nulo con ganancia 0", err);
    }
    for (int a = 0; a < 11; ++a) { // cada algoritmo da salida finita y acotada
        init(); for (int b = 0; b < 5; ++b) { set(bandParam(b, bAlgo), a); set(bandParam(b, bGain), 15); } set(kMode, 2);
        run(p, fs, 1000, L, R, 0.9);
        double pk = 0; bool fin = true; for (float v : L) { fin &= std::isfinite(v); pk = std::max<double>(pk, std::fabs(v)); }
        check(fin && pk < 30 && pk > 0.3, kAlgoNames[a], pk);
    }
    init(); set(bandParam(2, bGain), 12); set(bandParam(2, bAlgo), 3); set(kMode, 2); run(p, fs, 1200, L, R);
    check(tone(L, fs, 3600) > 0.01, "Tape genera 3er armonico", tone(L, fs, 3600));
    set(bandParam(2, bAlgo), 10); run(p, fs, 1200, L, R);
    check(std::fabs(tone(L, fs, 1200) / 0.3 - std::pow(10, 12 / 20.0)) < 0.05, "Clean +12 dB = EQ exacta", tone(L, fs, 1200) / 0.3);
    check(tone(L, fs, 3600) < 1e-4, "Clean no distorsiona", tone(L, fs, 3600));

    init(); set(bandParam(2, bGain), 12); set(bandParam(2, bChan), 4); run(p, fs, 1200, L, R);
    check(std::fabs(tone(L, fs, 1200) - 0.3) < 1e-4, "Side no toca una señal mono", tone(L, fs, 1200));
    set(bandParam(2, bChan), 1); run(p, fs, 1200, L, R);
    check(tone(L, fs, 1200) > 0.4 && std::fabs(tone(R, fs, 1200) - 0.3) < 1e-4, "Left solo afecta al izquierdo", tone(R, fs, 1200));

    // aliasing: seno de 9 kHz saturado; el 3er armonico (27k) se pliega a 17.1k
    double alias[3];
    for (int os = 0; os < 3; ++os) {
        init(); set(kOversampling, os); set(kMode, 2); set(bandParam(3, bFreq), 9000); set(bandParam(3, bGain), 12);
        run(p, fs, 9000, L, R); alias[os] = tone(L, fs, 17100);
    }
    check(alias[1] < alias[0] * 0.05 && alias[2] < alias[0] * 0.05, "sobremuestreo reduce aliasing", 20 * std::log10((alias[1] + 1e-12) / alias[0]));

    init(); set(bandParam(2, bGain), 12); set(kBypass, 1); run(p, fs, 1200, L, R);
    check(std::fabs(tone(L, fs, 1200) - 0.3) < 1e-5, "bypass", tone(L, fs, 1200));
    for (int os = 0; os < 3; ++os) {
        init(); set(kOversampling, os); for (int b = 0; b < 5; ++b) set(bandParam(b, bGain), 6);
        const double s = run(p, fs, 1000, L, R);
        printf("     CPU %s: %.1f%% de un nucleo\n", kOsNames[os], s * 100);
    }
    return fails;
}
