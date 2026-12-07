#include "WavetableBank.h"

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

std::shared_ptr<const WavetableLibrary> makeBuiltinLibrary() {
    auto lib = std::make_shared<WavetableLibrary>();
    const char* names[8] = {"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD"};
    for (int i=0;i<8;++i) lib->banks.push_back(makeBank(names[i], i));
    return lib;
}

// Minimal WAV parser
static bool parseWav(const std::string& path, std::vector<float>& samples, int& sampleRate) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char riff[4]; f.read(riff,4); if (std::strncmp(riff,"RIFF",4)!=0) return false;
    uint32_t size; f.read((char*)&size,4);
    char wave[4]; f.read(wave,4); if (std::strncmp(wave,"WAVE",4)!=0) return false;
    // find fmt and data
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
            int16_t v=0;
            // sum channels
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
    // built-in 8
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
        // determine frame size
        int frameSize = 256;
        if (samples.size() >= 2048 && samples.size() % 2048 == 0) frameSize=2048;
        else if (samples.size() >= 1024 && samples.size() % 1024 == 0) frameSize=1024;
        else if (samples.size() >= 512 && samples.size() % 512 == 0) frameSize=512;
        else if (samples.size() >= 256 && samples.size() % 256 == 0) frameSize=256;
        int numFrames = (int)samples.size() / frameSize;
        if (numFrames < 1) numFrames = 1;
        if (numFrames > 64) numFrames = 64;
        // resample each frame to 256
        WavetableBank bank;
        // name from filename
        std::string name = fs::path(path).stem().string();
        // uppercase truncate 8
        std::string up;
        for (char c : name) { if (up.size()>=8) break; up.push_back((char)toupper((unsigned char)c)); }
        if (up.empty()) up = "USER";
        bank.name = up;
        bank.data.assign(64, std::array<float,256>{});
        for (int f=0; f<64; ++f) {
            int srcFrame = f * numFrames / 64;
            if (srcFrame >= numFrames) srcFrame = numFrames-1;
            for (int i=0; i<256; ++i) {
                float t = (float)i / 255.0f * (frameSize-1);
                int i0 = (int)t; int i1 = std::min(i0+1, frameSize-1);
                float frac = t - i0;
                float v0 = samples[srcFrame*frameSize + i0];
                float v1 = samples[srcFrame*frameSize + i1];
                bank.data[f][i] = v0*(1-frac)+v1*frac;
            }
        }
        lib->banks.push_back(bank);
        count++;
    }
    return lib;
}

}  // namespace strata
}  // namespace expander
