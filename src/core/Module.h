#pragma once

namespace expander {

enum class WidgetHint {
    Dial = 0,      // default: segmented pixel dial with rotating needle
    Envelope,      // ADSR / decay slope
    Waveform,      // waveform shape / PW preview (saw<->square<->tri)
    Waveform2,     // 2-wave morph (saw<->square) for tb303
    Filter,        // cutoff/resonance curve
    Drive,         // jagged drive circle
    Level,         // horizontal level bar
    Choice,        // boxed discrete mode label (SAW / SQR / TRI ...)
    Bipolar,       // bipolar bar with center detent
    Comp,          // compressor input-vs-output transfer curve
    AlgoDiagram,   // FM operator boxes + modulation arrows (live)
    StackWave,     // stacked unison waveform (center + fanned dotted copies)
    PdCurve,       // 2-cycle phase-distortion curve preview (PD module)
};

struct ParamSpec {
    const char* name;
    int cc;
    double min;
    double max;
    double def;
    bool bipolar;
    WidgetHint hint = WidgetHint::Dial;  // defaulted so external .so plugins stay source-compatible
    const char* const* choices = nullptr;  // optional Choice labels
    int numChoices = 0;
};

struct MidiEvent {
    enum Type { NoteOn, NoteOff, CC, PitchBend, Aftertouch, ProgramChange };
    Type type;
    int channel;
    int a;
    int b;
    double value;
    int sampleOffset = 0;  // offset within the block (0 = start)
};

class Module {
public:
    virtual ~Module() = default;
    virtual const char* id() const = 0;
    virtual int numParams() const = 0;
    virtual const ParamSpec* params() const = 0;
    virtual void prepare(double sampleRate, int maxBlock) = 0;
    virtual void setParam(int index, double norm) = 0;

    // inL/inR carry the Digitakt track audio (may be null). L/R are the output.
    virtual void process(const MidiEvent* evts, int n,
                         const float* inL, const float* inR,
                         float* L, float* R, int frames) = 0;

    // Extended context: all track buffers + ext/main. Default forwards to process
    // so existing .so plugins remain ABI-compatible.
    struct ProcessContext {
        float* const* tracks = nullptr;  // 2*16 L/R (stereo) or 16 mono
        int numTracks = 16;
        bool stereo = true;
        const float* extL = nullptr;
        const float* extR = nullptr;
        const float* mainL = nullptr;
        const float* mainR = nullptr;
    };
    virtual void processCtx(const ProcessContext& /*ctx*/, const MidiEvent* evts, int n,
                            float* L, float* R, int frames) {
        process(evts, n, nullptr, nullptr, L, R, frames);
    }

    virtual bool wantsAudioInput() const { return false; }
    // 1..16 = this module taps Digitakt track N's audio (engine mutes that track's dry mix).
    virtual int audioSourceTrack() const { return 0; }
    // Pitched synths host the Page-C arpeggiator; drums/granular opt out.
    virtual bool supportsArp() const { return true; }
    // Dynamic Page-A slots (MD machines): index of the MACHINE choice param, or -1.
    virtual int machineChoiceParamIndex() const { return -1; }
    virtual int dynamicChoiceCount(int /*slot*/) const { return 0; }
    virtual const char* dynamicChoiceLabel(int /*slot*/, int /*idx*/) const { return nullptr; }
    // Whether Page-A slot `index` is active for the given machine choice.
    virtual bool isParamSlotActive(int index, int /*machineChoice*/) const {
        return index >= 0 && index < numParams();
    }
    // Optional non-CC config parameters (up to 8), rendered on SYNTH Page C.
    virtual int numConfigParams() const { return 0; }
    virtual const ParamSpec* configParams() const { return nullptr; }
    virtual void setConfigParam(int index, double norm) { (void)index; (void)norm; }
    // Display name for a slot (dynamic for MD Page A), "" when inactive.
    virtual const char* dynamicParamName(int index, int /*machineChoice*/) const {
        return (index >= 0 && index < numParams()) ? params()[index].name : "";
    }
    virtual void reset() = 0;
};

}  // namespace expander