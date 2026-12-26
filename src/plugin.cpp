#include "plugin.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/main/pluginfactory.h"
#include <xmmintrin.h>
#include <string>

using namespace Steinberg;
using namespace Steinberg::Vst;

Exciting::Exciting()
{
    for (int i = 0; i < kNumParams; ++i) values[i] = toNorm(i, paramInfo(i).def);
}

tresult PLUGIN_API Exciting::initialize(FUnknown* context)
{
    const tresult res = SingleComponentEffect::initialize(context);
    if (res != kResultOk) return res;
    addAudioInput(STR16("Entrada"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Salida"), SpeakerArr::kStereo);

    static const char* globals[] = {"Bypass", "Entrada", "Salida", "Mezcla", "Modo", "Sobremuestreo", "De-enfasis"};
    static const char* fields[] = {"On", "Frecuencia", "Ganancia", "Q", "Algoritmo", "Canal"};
    for (int i = 0; i < kNumParams; ++i) {
        const std::string name = i < kBandBase ? std::string(globals[i])
            : std::string(kBandNames[(i - kBandBase) / bCount]) + " " + fields[(i - kBandBase) % bCount];
        String128 title;
        UString(title, 128).fromAscii(name.c_str());
        int32 flags = ParameterInfo::kCanAutomate;
        if (i == kBypass) flags |= ParameterInfo::kIsBypass;
        parameters.addParameter(title, nullptr, paramInfo(i).steps, values[i].load(), flags, i);
    }
    return kResultOk;
}

tresult PLUGIN_API Exciting::setBusArrangements(SpeakerArrangement* in, int32 numIn, SpeakerArrangement* out, int32 numOut)
{
    if (numIn != 1 || numOut != 1 || in[0] != out[0] || (in[0] != SpeakerArr::kStereo && in[0] != SpeakerArr::kMono))
        return kResultFalse;
    return SingleComponentEffect::setBusArrangements(in, numIn, out, numOut);
}

tresult PLUGIN_API Exciting::setupProcessing(ProcessSetup& setup)
{
    rate = setup.sampleRate;
    engine.prepare(rate);
    return SingleComponentEffect::setupProcessing(setup);
}

tresult PLUGIN_API Exciting::setActive(TBool state)
{
    if (state) engine.reset();
    return SingleComponentEffect::setActive(state);
}

tresult PLUGIN_API Exciting::process(ProcessData& data)
{
    if (IParameterChanges* changes = data.inputParameterChanges) {
        for (int32 i = 0; i < changes->getParameterCount(); ++i) {
            IParamValueQueue* q = changes->getParameterData(i);
            if (!q || q->getPointCount() == 0 || q->getParameterId() >= (ParamID)kNumParams) continue;
            int32 offset; ParamValue v;
            if (q->getPoint(q->getPointCount() - 1, offset, v) == kResultTrue) values[q->getParameterId()] = v;
        }
    }
    if (data.numSamples <= 0 || data.numInputs == 0 || data.numOutputs == 0) return kResultOk;
    const int channels = std::min({data.inputs[0].numChannels, data.outputs[0].numChannels, (int32)2});
    float** in = data.inputs[0].channelBuffers32;
    float** out = data.outputs[0].channelBuffers32;
    if (channels < 1 || !in || !out) return kResultOk;

    double p[kNumParams];
    for (int i = 0; i < kNumParams; ++i) p[i] = values[i].load();
    const unsigned csr = _mm_getcsr();
    _mm_setcsr(csr | 0x8040); // evita números denormales
    engine.process(in, out, channels, data.numSamples, p);
    _mm_setcsr(csr);
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
}

uint32 PLUGIN_API Exciting::getLatencySamples()
{
    reportedLatency = Engine::latencyFor((int)toPlain(kOversampling, values[kOversampling]));
    return reportedLatency;
}

void Exciting::latencyMayHaveChanged()
{
    const int lat = Engine::latencyFor((int)toPlain(kOversampling, values[kOversampling]));
    if (reportedLatency >= 0 && lat != reportedLatency && componentHandler) {
        reportedLatency = lat;
        componentHandler->restartComponent(kLatencyChanged);
    }
}

tresult PLUGIN_API Exciting::setParamNormalized(ParamID id, ParamValue v)
{
    if (id >= (ParamID)kNumParams) return kInvalidArgument;
    values[id] = v;
    const tresult res = SingleComponentEffect::setParamNormalized(id, v);
    if (id == kOversampling) latencyMayHaveChanged();
    return res;
}

tresult PLUGIN_API Exciting::setState(IBStream* s)
{
    if (!s) return kInvalidArgument;
    IBStreamer st(s, kLittleEndian);
    int32 version = 0, count = 0;
    if (!st.readInt32(version) || version != 1 || !st.readInt32(count)) return kResultFalse;
    for (int i = 0; i < count && i < kNumParams; ++i) {
        double v;
        if (!st.readDouble(v)) return kResultFalse;
        if (v >= 0 && v <= 1) setParamNormalized(i, v);
    }
    return kResultOk;
}

tresult PLUGIN_API Exciting::getState(IBStream* s)
{
    if (!s) return kInvalidArgument;
    IBStreamer st(s, kLittleEndian);
    st.writeInt32(1);
    st.writeInt32(kNumParams);
    for (int i = 0; i < kNumParams; ++i) st.writeDouble(values[i].load());
    return kResultOk;
}

IPlugView* PLUGIN_API Exciting::createView(FIDString name)
{
    return name && std::string(name) == ViewType::kEditor ? makeEditor(this) : nullptr;
}

BEGIN_FACTORY_DEF("prodgreenfriendly", "https://github.com/prodgreenfriendly", "")
    DEF_CLASS2(INLINE_UID(0x9A41C7E2, 0x5B3D4F18, 0xA6D0E3B1, 0x7C25F904), PClassInfo::kManyInstances,
               kVstAudioEffectClass, "Exciting", 0, "Fx|Distortion", "1.0.0", kVstVersionString, Exciting::create)
END_FACTORY
