#pragma once
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "dsp.h"

class Exciting : public Steinberg::Vst::SingleComponentEffect {
public:
    Exciting();
    static Steinberg::FUnknown* create(void*) { return (Steinberg::Vst::IAudioProcessor*)new Exciting; }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(Steinberg::Vst::SpeakerArrangement* in, Steinberg::int32 numIn,
                                                     Steinberg::Vst::SpeakerArrangement* out, Steinberg::int32 numOut) override;
    Steinberg::tresult PLUGIN_API setupProcessing(Steinberg::Vst::ProcessSetup& setup) override;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::uint32 PLUGIN_API getLatencySamples() override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* s) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* s) override;
    Steinberg::tresult PLUGIN_API setParamNormalized(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue v) override;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) override;

    // Usados por el editor (hilo de interfaz)
    double value(int id) const { return values[id].load(); }
    void edit(int id, double norm) { beginEdit(id); setParamNormalized(id, norm); performEdit(id, norm); endEdit(id); }
    Engine engine;
    double sampleRate() const { return rate; }

private:
    std::atomic<double> values[kNumParams];
    double rate = 44100;
    int reportedLatency = -1;
    void latencyMayHaveChanged();
};

Steinberg::IPlugView* makeEditor(Exciting* plugin);
