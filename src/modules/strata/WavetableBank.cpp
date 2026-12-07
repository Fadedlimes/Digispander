#include "WavetableBank.h"
#include <cmath>

namespace expander {
namespace strata {

static WavetableBank makeBank(const std::string& name, int type) {
    WavetableBank b; b.name = name;
    for (int f=0; f<WavetableBank::kFrames; ++f) {
        float t = (float)f / (WavetableBank::kFrames-1);
        for (int i=0; i<WavetableBank::kSamples; ++i) {
            float x = (float)i / WavetableBank::kSamples;
            float v = 0.0f;
            switch (type) {
                case 0: v = sinf(6.2831853f * x * (1.0f + 3.0f*t)); break;
                case 1: for (int h=1; h<=8; ++h) v += sinf(6.2831853f * x * h) / h; break;
                case 2: v = sinf(6.2831853f * x * (2.0f + t)); break;
                case 3: v = sinf(6.2831853f * x * 3.0f * (1.0f+t)); break;
                case 4: v = sinf(6.2831853f * x * 5.0f) * (1.0f - t); break;
                case 5: v = (x < 0.5f ? 1.0f : -1.0f) * (1.0f - 0.5f*t); break;
                case 6: v = sinf(6.2831853f * x * (1.0f + 5.0f*t)); break;
                case 7: v = sinf(6.2831853f * x * 4.0f) + 0.5f*sinf(6.2831853f * x * 6.0f); break;
            }
            b.data[f][i] = v;
        }
    }
    return b;
}

WavetableLibrary makeBuiltinLibrary() {
    WavetableLibrary lib;
    const char* names[8] = {"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD"};
    for (int i=0;i<8;++i) lib.banks.push_back(makeBank(names[i], i));
    return lib;
}

}  // namespace strata
}  // namespace expander
