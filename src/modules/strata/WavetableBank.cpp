#include "WavetableBank.h"
#include "StrataBuiltinTables.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <filesystem>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace expander {
namespace strata {

static WavetableBank makeBank(const std::string& name, int type) {
    WavetableBank b; b.name = name;
    for (int f = 0; f < WavetableBank::kFrames; ++f) {
        float t = (float)f / (float)(WavetableBank::kFrames - 1);
        // generate raw samples
        for (int i = 0; i < WavetableBank::kSamples; ++i) {
            float phase = 2.0f * (float)M_PI * (float)i / (float)WavetableBank::kSamples;
            float v = 0.0f;
            switch (type) {
                case 0: { // ANALOG: bandlimited additive morph triangle->saw->pulse
                    for (int h = 1; h <= 48; ++h) {
                        float triAmp = 0.0f, sawAmp = 0.0f, pulseAmp = 0.0f;
                        if (h % 2 == 1) {
                            triAmp = ((h % 4 == 1) ? 1.0f : -1.0f) / (float)(h * h);
                            pulseAmp = 1.0f / (float)h;
                        }
                        sawAmp = 1.0f / (float)h;
                        float a;
                        if (t < 0.5f) {
                            float u = t * 2.0f;
                            a = (1.0f - u) * triAmp + u * sawAmp;
                        } else {
                            float u = (t - 0.5f) * 2.0f;
                            a = (1.0f - u) * sawAmp + u * pulseAmp;
                        }
                        float x = (float)h / 48.0f;
                        float sigma = (x < 1.0f) ? (std::sin((float)M_PI * x) / ((float)M_PI * x)) : 0.0f;
                        a *= sigma;
                        v += a * std::sin((float)h * phase);
                    }
                    break;
                }
                case 1: { // HARMONIC: fundamental -> odd -> bright 32-harm organ
                    for (int h = 1; h <= 32; ++h) {
                        float a = 0.0f;
                        if (t < 0.5f) {
                            float u = t * 2.0f;
                            if (h == 1) a = 1.0f;
                            else if (h % 2 == 1 && h <= 9) a = u * (1.0f / (float)h);
                        } else {
                            float u = (t - 0.5f) * 2.0f;
                            float organ = 1.0f / (float)h * std::pow(0.92f, (float)(h - 1));
                            if (h % 2 == 1 && h <= 9) a = (1.0f - u) * (1.0f / (float)h) + u * organ;
                            else if (h <= 32) a = u * organ;
                        }
                        v += a * std::sin((float)h * phase);
                    }
                    break;
                }
                case 2: { // FORMANT
                    v = std::sin(phase);
                    float fc = 2.5f + 11.5f * t;
                    for (int h = 2; h <= 24; ++h) {
                        float gauss = std::exp(-0.5f * ((float)h - fc) * ((float)h - fc) / (2.5f * 2.5f));
                        v += gauss * (1.0f / (float)h) * std::sin((float)h * phase);
                    }
                    break;
                }
                case 3: { // FM SWEEP
                    float idx = 0.2f + 4.5f * t;
                    v = std::sin(phase + idx * std::sin(2.0f * phase) + 0.35f * idx * std::sin(3.0f * phase));
                    break;
                }
                case 4: { // BELL
                    int partials[8] = {1, 3, 4, 7, 11, 14, 19, 23};
                    for (int pi = 0; pi < 8; ++pi) {
                        int h = partials[pi];
                        float weight = (h == 1) ? 1.0f : (0.2f + 0.8f * t);
                        v += weight * (1.0f / (float)h) * std::sin((float)h * phase);
                    }
                    break;
                }
                case 5: { // PPG BIT
                    float x = phase / (2.0f * (float)M_PI);
                    float saw = 2.0f * x - 1.0f;
                    float levels;
                    if (t < 0.333f) levels = 1e9f;
                    else if (t < 0.666f) levels = 16.0f;
                    else if (t < 0.833f) levels = 8.0f;
                    else levels = 4.0f;
                    float q;
                    if (levels > 1e8f) q = saw;
                    else q = std::round(saw * (levels * 0.5f)) / (levels * 0.5f);
                    v = (1.0f - 0.3f * t) * q + 0.3f * t * std::sin(phase + t * 1.5f);
                    break;
                }
                case 6: { // SYNC
                    float r = 1.0f + 5.0f * t;
                    float x = (float)i / (float)WavetableBank::kSamples;
                    float p = std::fmod(x * r, 1.0f);
                    float saw = 2.0f * p - 1.0f;
                    float window = std::sin((float)M_PI * x);
                    if (window < 0.0f) window = 0.0f;
                    v = saw * window;
                    break;
                }
                case 7: { // CHORD
                    static const float stages[4][10] = {
                        {1.0f, 0.5f, 0,0,0,0,0,0,0,0},
                        {0, 0.5f, 0.5f, 0.4f, 0,0,0,0,0,0},
                        {0.8f, 0,0, 0.6f, 0.5f, 0.4f, 0,0,0,0},
                        {0.8f, 0,0, 0.6f, 0.5f, 0.4f, 0.3f, 0, 0.25f, 0}
                    };
                    int si = (int)(t * 3.0f);
                    if (si > 2) si = 2;
                    float u = t * 3.0f - (float)si;
                    for (int h = 1; h <= 9; ++h) {
                        float a0 = stages[si][h - 1];
                        float a1 = stages[si + 1][h - 1];
                        float a = (1.0f - u) * a0 + u * a1;
                        v += a * std::sin((float)h * phase);
                    }
                    break;
                }
                default: v = std::sin(phase); break;
            }
            b.data[f][i] = v;
        }
        // DC remove
        float mean = 0.0f;
        for (int i = 0; i < WavetableBank::kSamples; ++i) mean += b.data[f][i];
        mean /= (float)WavetableBank::kSamples;
        for (int i = 0; i < WavetableBank::kSamples; ++i) b.data[f][i] -= mean;
        // peak normalize ~0.95
        float peak = 0.0f;
        for (int i = 0; i < WavetableBank::kSamples; ++i) peak = std::max(peak, std::fabs(b.data[f][i]));
        if (peak > 1e-9f) {
            float scale = 0.95f / peak;
            for (int i = 0; i < WavetableBank::kSamples; ++i) b.data[f][i] *= scale;
        }
    }
    return b;
}

std::shared_ptr<const WavetableLibrary> makeBuiltinLibrary() {
    auto lib = std::make_shared<WavetableLibrary>();
    const char* names[8] = {"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD"};
    for (int i = 0; i < 8; ++i) lib->banks.push_back(makeBank(names[i], i));
    // curated open-source banks
    for (int b = 0; b < strata::kNumCuratedBanks; ++b) {
        WavetableBank bank;
        bank.name = strata::kCuratedBanks[b].name;
        bank.data.assign(WavetableBank::kFrames, std::array<float, WavetableBank::kSamples>{});
        for (int f = 0; f < WavetableBank::kFrames; ++f)
            for (int i = 0; i < WavetableBank::kSamples; ++i)
                bank.data[f][i] = strata::kCuratedBanks[b].data[f][i] / 32767.0f;
        lib->banks.push_back(bank);
    }
    return lib;
}

static bool parseWav(const std::string& path, std::vector<float>& samples, int& sampleRate) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char riff[4]; f.read(riff,4); if (std::strncmp(riff,"RIFF",4)!=0) return false;
    uint32_t size; f.read((char*)&size,4);
    char wave[4]; f.read(wave,4); if (std::strncmp(wave,"WAVE",4)!=0) return false;
    bool fmtFound=false, dataFound=false;
    uint16_t audioFormat=0, numChannels=0, bitsPerSample=0;
    uint32_t dataBytes=0;
    std::streampos dataStart=0;
    while (f && !dataFound) {
        char chunkId[4]; f.read(chunkId,4);
        if (!f) break;
        uint32_t chunkSize; f.read((char*)&chunkSize,4);
        if (std::strncmp(chunkId,"fmt ",4)==0) {
            f.read((char*)&audioFormat,2);
            f.read((char*)&numChannels,2);
            uint32_t sr; f.read((char*)&sr,4); sampleRate=(int)sr;
            uint32_t byteRate; f.read((char*)&byteRate,4);
            uint16_t blockAlign; f.read((char*)&blockAlign,2);
            f.read((char*)&bitsPerSample,2);
            if (chunkSize > 16) f.seekg(chunkSize-16, std::ios::cur);
            fmtFound=true;
        } else if (std::strncmp(chunkId,"data",4)==0) {
            dataBytes=chunkSize;
            dataStart=f.tellg();
            dataFound=true;
        } else {
            f.seekg(chunkSize, std::ios::cur);
        }
    }
    if (!fmtFound || !dataFound) return false;
    f.seekg(dataStart);
    int bytesPerSample = bitsPerSample/8;
    int numSamples = dataBytes / (bytesPerSample * numChannels);
    samples.resize(numSamples);
    if (audioFormat == 1 && bitsPerSample == 16) {
        for (int i=0;i<numSamples;++i) {
            float sum=0;
            for (int c=0;c<numChannels;++c) { int16_t s; f.read((char*)&s,2); sum += s/32768.0f; }
            samples[i] = sum / numChannels;
        }
    } else if (audioFormat == 1 && bitsPerSample == 24) {
        for (int i=0;i<numSamples;++i) {
            float sum=0;
            for (int c=0;c<numChannels;++c) {
                unsigned char b[3]; f.read((char*)b,3);
                int32_t v = (b[2]<<16)|(b[1]<<8)|b[0];
                if (v & 0x800000) v |= 0xFF000000;
                sum += v / 8388608.0f;
            }
            samples[i] = sum / numChannels;
        }
    } else if (audioFormat == 3 && bitsPerSample == 32) {
        for (int i=0;i<numSamples;++i) {
            float sum=0;
            for (int c=0;c<numChannels;++c) { float s; f.read((char*)&s,4); sum += s; }
            samples[i] = sum / numChannels;
        }
    } else {
        return false;
    }
    return true;
}

std::shared_ptr<const WavetableLibrary> loadWithUserDir(const std::string& dirPath) {
    auto lib = std::make_shared<WavetableLibrary>();
    auto builtin = makeBuiltinLibrary();
    for (auto& b : builtin->banks) lib->banks.push_back(b);
    if (dirPath.empty()) return lib;
    namespace fs = std::filesystem;
    std::vector<std::string> files;
    try {
        for (auto& e : fs::directory_iterator(dirPath)) {
            if (!e.is_regular_file()) continue;
            auto p = e.path();
            if (p.extension() == ".wav" || p.extension() == ".WAV") files.push_back(p.string());
        }
    } catch (...) { return lib; }
    std::sort(files.begin(), files.end());
    int count=0;
    for (auto& path : files) {
        if (count >= 24) break;
        std::vector<float> samples; int sr=44100;
        if (!parseWav(path, samples, sr)) continue;
        int frameSize = 256;
        if (samples.size() >= 2048 && samples.size() % 2048 == 0) frameSize=2048;
        else if (samples.size() >= 1024 && samples.size() % 1024 == 0) frameSize=1024;
        else if (samples.size() >= 512 && samples.size() % 512 == 0) frameSize=512;
        else if (samples.size() >= 256 && samples.size() % 256 == 0) frameSize=256;
        int numFrames = (int)samples.size() / frameSize;
        if (numFrames < 1) numFrames = 1;
        if (numFrames > 64) numFrames = 64;
        WavetableBank bank;
        std::string name = fs::path(path).stem().string();
        std::string up;
        for (char c : name) { if (up.size()>=8) break; up.push_back((char)toupper((unsigned char)c)); }
        if (up.empty()) up = "USER";
        bank.name = up;
        bank.data.assign(64, std::array<float,256>{});
        for (int f=0; f<64; ++f) {
            int srcFrame = (numFrames > 0) ? (f * numFrames / 64) : 0;
            if (srcFrame >= numFrames && numFrames > 0) srcFrame = numFrames - 1;
            float mean = 0.0f;
            for (int i=0; i<256; ++i) {
                float t = (float)i / 256.0f * (float)frameSize;
                int i0 = (int)t;
                int i1 = (i0 + 1) % frameSize;
                float frac = t - (float)i0;
                int base = (numFrames > 0) ? (srcFrame * frameSize) : 0;
                float v0 = (base + i0 < (int)samples.size()) ? samples[base + i0] : 0.0f;
                float v1 = (base + i1 < (int)samples.size()) ? samples[base + i1] : 0.0f;
                bank.data[f][i] = v0 * (1.0f - frac) + v1 * frac;
                mean += bank.data[f][i];
            }
            mean /= 256.0f;
            float peak = 0.0f;
            for (int i=0; i<256; ++i) { bank.data[f][i] -= mean; peak = std::max(peak, std::fabs(bank.data[f][i])); }
            if (peak > 1e-9f) {
                float scale = 0.95f / peak;
                for (int i=0; i<256; ++i) bank.data[f][i] *= scale;
            }
        }
        lib->banks.push_back(bank);
        count++;
    }
    return lib;
}

namespace {
void fillBankFromSamples(WavetableBank& bank, const std::vector<float>& samples) {
    bank.data.assign(64, std::array<float, 256>{});
    if (samples.empty()) return;
    int numFrames = (int)samples.size() / 256;
    if (numFrames < 1) numFrames = 1;
    if (numFrames > 64) numFrames = 64;
    for (int f = 0; f < 64; ++f) {
        int srcFrame = (numFrames > 0) ? (f * numFrames / 64) : 0;
        if (srcFrame >= numFrames && numFrames > 0) srcFrame = numFrames - 1;
        float mean = 0.0f;
        for (int i = 0; i < 256; ++i) {
            float t = (float)i / 256.0f * 256.0f;
            int i0 = (int)t;
            int i1 = (i0 + 1) % 256;
            float frac = t - (float)i0;
            int base = (numFrames > 0) ? (srcFrame * 256) : 0;
            float v0 = (base + i0 < (int)samples.size()) ? samples[base + i0] : 0.0f;
            float v1 = (base + i1 < (int)samples.size()) ? samples[base + i1] : 0.0f;
            bank.data[f][i] = v0 * (1.0f - frac) + v1 * frac;
            mean += bank.data[f][i];
        }
        mean /= 256.0f;
        float peak = 0.0f;
        for (int i = 0; i < 256; ++i) { bank.data[f][i] -= mean; peak = std::max(peak, std::fabs(bank.data[f][i])); }
        if (peak > 1e-9f) {
            float scale = 0.95f / peak;
            for (int i = 0; i < 256; ++i) bank.data[f][i] *= scale;
        }
    }
}
}  // namespace

std::shared_ptr<const WavetableLibrary> makeLibraryWithUserFile(const std::string& wavPath) {
    auto lib = std::make_shared<WavetableLibrary>();
    auto builtin = makeBuiltinLibrary();
    for (auto& b : builtin->banks) lib->banks.push_back(b);
    // Trailing "USER" bank: always present and always valid (never silent).
    WavetableBank userBank;
    userBank.name = "USER";
    bool loaded = false;
    if (!wavPath.empty()) {
        std::vector<float> samples;
        int sr = 44100;
        if (parseWav(wavPath, samples, sr)) {
            fillBankFromSamples(userBank, samples);
            loaded = true;
        }
    }
    // Fallback: clean sine wave so "USER" is never silent even with no/invalid file.
    if (!loaded) {
        userBank.data.assign(64, std::array<float, 256>{});
        for (int f = 0; f < 64; ++f) {
            float t = (float)f / (float)(WavetableBank::kFrames - 1);
            for (int i = 0; i < 256; ++i) {
                float phase = 2.0f * (float)M_PI * (float)i / (float)WavetableBank::kSamples;
                userBank.data[f][i] = std::sin(phase) * (0.95f + 0.05f * t);
            }
            float peak = 0.0f;
            for (int i = 0; i < 256; ++i) peak = std::max(peak, std::fabs(userBank.data[f][i]));
            if (peak > 1e-9f) {
                float scale = 0.95f / peak;
                for (int i = 0; i < 256; ++i) userBank.data[f][i] *= scale;
            }
        }
    }
    lib->banks.push_back(userBank);
    return lib;
}

bool readWavSamples(const std::string& path, std::vector<float>& samples) {
    int sr = 44100;
    return parseWav(path, samples, sr);
}

WavetableBank makeUserBankFromSamples(const std::vector<float>& samples) {
    WavetableBank bank;
    bank.name = "USER";
    bool loaded = false;
    if (!samples.empty()) {
        fillBankFromSamples(bank, samples);
        loaded = true;
    }
    // Fallback: clean sine wave so "USER" is never silent even with no samples.
    if (!loaded) {
        bank.data.assign(64, std::array<float, 256>{});
        for (int f = 0; f < 64; ++f) {
            float t = (float)f / (float)(WavetableBank::kFrames - 1);
            for (int i = 0; i < 256; ++i) {
                float phase = 2.0f * (float)M_PI * (float)i / (float)WavetableBank::kSamples;
                bank.data[f][i] = std::sin(phase) * (0.95f + 0.05f * t);
            }
        }
    }
    return bank;
}

}  // namespace strata
}  // namespace expander
