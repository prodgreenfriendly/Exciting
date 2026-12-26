#pragma once
#include <cmath>
#include <algorithm>
#include <atomic>

enum { kBypass, kInput, kOutput, kMix, kMode, kOversampling, kDeEmphasis, kBandBase };
enum { bOn, bFreq, bGain, bQ, bAlgo, bChan, bCount };
constexpr int kNumBands = 5;
constexpr int kNumParams = kBandBase + kNumBands * bCount;
constexpr int bandParam(int band, int f) { return kBandBase + band * bCount + f; }

static const char* const kBandNames[] = {"Grave", "Cuerpo", "Medio", "Presencia", "Aire"};
static const char* const kAlgoNames[] = {"Tube", "Warm Tube", "Solid", "Tape", "Diode", "Class B",
                                         "Bit", "Digital", "Rectify", "Half Rectify", "Clean"};
static const char* const kChanNames[] = {"Stereo", "Left", "Right", "Mid", "Side"};
static const char* const kModeNames[] = {"Sutil", "Medio", "Agresivo"};
static const char* const kOsNames[] = {"Off", "4x", "16x"};

struct ParamInfo { double min, max, def; int steps; bool log; };

inline ParamInfo paramInfo(int id)
{
    switch (id) {
    case kBypass: return {0, 1, 0, 1, false};
    case kInput: case kOutput: return {-12, 12, 0, 0, false};
    case kMix: return {0, 100, 100, 0, false};
    case kMode: return {0, 2, 1, 2, false};
    case kOversampling: return {0, 2, 1, 2, false};
    case kDeEmphasis: return {0, 1, 0, 1, false};
    }
    const int band = (id - kBandBase) / bCount;
    static const double freqs[] = {90, 300, 1200, 4500, 11000};
    switch ((id - kBandBase) % bCount) {
    case bOn: return {0, 1, 1, 1, false};
    case bFreq: return {20, 20000, freqs[band], 0, true};
    case bGain: return {0, 15, 0, 0, false};
    case bQ: return {0.2, 8, 0.7, 0, true};
    case bAlgo: return {0, 10, band == 4 ? 0.0 : 3.0, 10, false};
    default: return {0, 4, 0, 4, false};
    }
}

inline double toPlain(int id, double n)
{
    const ParamInfo p = paramInfo(id);
    n = std::clamp(n, 0.0, 1.0);
    if (p.steps) return p.min + std::floor(std::min<double>(p.steps, n * (p.steps + 1)));
    return p.log ? p.min * std::pow(p.max / p.min, n) : p.min + n * (p.max - p.min);
}

inline double toNorm(int id, double v)
{
    const ParamInfo p = paramInfo(id);
    const double n = p.log ? std::log(v / p.min) / std::log(p.max / p.min) : (v - p.min) / (p.max - p.min);
    return std::clamp(n, 0.0, 1.0);
}

// Presets de fábrica: {parámetro, valor}. Lo que no aparece queda en su valor inicial.
struct PresetValue { int id; double v; };
struct Preset { const char* name; PresetValue values[12]; int count; };
#define B(b, f, v) {bandParam(b, f), v}
static const Preset kPresets[] = {
    {"Inicio (plano)", {}, 0},
    {"Voz con brillo", {B(3, bGain, 4), B(3, bAlgo, 3), B(4, bGain, 6), B(4, bAlgo, 0)}, 4},
    {"Bajo en altavoces pequeños", {B(0, bGain, 5), B(0, bAlgo, 1), B(1, bGain, 6), B(1, bAlgo, 4), B(1, bFreq, 180)}, 5},
    {"Bombo y 808", {B(0, bGain, 7), B(0, bFreq, 65), B(0, bAlgo, 3), B(2, bGain, 3), B(2, bAlgo, 2)}, 5},
    {"Caja con pegada", {B(1, bGain, 4), B(1, bFreq, 200), B(3, bGain, 5), B(3, bAlgo, 2)}, 4},
    {"Máster suave", {B(0, bGain, 2), B(0, bAlgo, 3), B(4, bGain, 3), B(4, bAlgo, 0), {kMode, 0}}, 5},
    {"Anchura de agudos", {B(4, bGain, 6), B(4, bChan, 4), B(3, bGain, 3), B(3, bChan, 4)}, 4},
    {"Lo-fi", {B(2, bGain, 8), B(2, bAlgo, 6), B(3, bGain, 6), B(3, bAlgo, 7), {kMode, 2}}, 5},
};
#undef B
constexpr int kNumPresets = int(sizeof(kPresets) / sizeof(kPresets[0]));
