#include "Channel.h"

#include <algorithm>
#include <cmath>

namespace expander {

Channel::Channel() = default;
Channel::~Channel() = default;

void Channel::setModule(std::unique_ptr<Module> module) {
    std::atomic_store(&module_, std::shared_ptr<Module>(std::move(module)));
}

void Channel::setParam(int index, double norm) {
    auto mod = modulePtr();
    if (mod) {
        mod->setParam(index, norm);
    }
}

void Channel::setConfigParam(int index, double norm) {
    auto mod = modulePtr();
    if (mod) {
        mod->setConfigParam(index, norm);
    }
}

void Channel::prepare(double sampleRate, int maxBlock) {
    tmpL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    tmpR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    arpEvents_.reserve(256);
    arp_.prepare(sampleRate);
    lfos_[0].prepare(sampleRate);
    lfos_[1].prepare(sampleRate);
    lfos_[2].prepare(sampleRate);
    auto mod = modulePtr();
    if (mod) {
        mod->prepare(sampleRate, maxBlock);
    }
}

void Channel::process(const MidiEvent* evts, int n,
                      const float* inL, const float* inR,
                      float* L, float* R, int frames) {
    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);
    auto mod = modulePtr();
    if (!mod) {
        return;
    }
    if (mod->supportsArp()) {
        const int m = arp_.process(evts, n, arpEvents_.data(), static_cast<int>(arpEvents_.capacity()), frames);
        mod->process(arpEvents_.data(), m, inL, inR, tmpL_.data(), tmpR_.data(), frames);
    } else {
        mod->process(evts, n, inL, inR, tmpL_.data(), tmpR_.data(), frames);
    }

    const double g = gain_;
    const double p = std::clamp(pan_, -1.0, 1.0);
    const double gl = g * std::sqrt(0.5 * (1.0 - p));
    const double gr = g * std::sqrt(0.5 * (1.0 + p));
    for (int i = 0; i < frames; ++i) {
        L[i] = static_cast<float>(tmpL_[static_cast<size_t>(i)] * gl);
        R[i] = static_cast<float>(tmpR_[static_cast<size_t>(i)] * gr);
    }
}

void Channel::panicNotes() {
    // Identical to reset() except the LFOs are deliberately NOT reset:
    // a MIDI panic must silence voices without disturbing LFO phase/hold.
    const int arpNote = arp_.currentNote();
    arp_.reset();
    auto mod = modulePtr();
    if (mod && arpNote >= 0) {
        MidiEvent off{};
        off.type = MidiEvent::NoteOff;
        off.channel = 0;
        off.a = arpNote;
        off.b = 0;
        mod->process(&off, 1, nullptr, nullptr, tmpL_.data(), tmpR_.data(), 1);
    }
    if (mod) {
        mod->reset();
    }
    std::fill(tmpL_.begin(), tmpL_.end(), 0.0f);
    std::fill(tmpR_.begin(), tmpR_.end(), 0.0f);
}

void Channel::reset() {
    // Silence a currently-sounding arp note so it can never stick.
    const int arpNote = arp_.currentNote();
    arp_.reset();
    lfos_[0].reset();
    lfos_[1].reset();
    lfos_[2].reset();
    auto mod = modulePtr();
    if (mod && arpNote >= 0) {
        MidiEvent off{};
        off.type = MidiEvent::NoteOff;
        off.channel = 0;
        off.a = arpNote;
        off.b = 0;
        mod->process(&off, 1, nullptr, nullptr, tmpL_.data(), tmpR_.data(), 1);
    }
    if (mod) {
        mod->reset();
    }
    std::fill(tmpL_.begin(), tmpL_.end(), 0.0f);
    std::fill(tmpR_.begin(), tmpR_.end(), 0.0f);
}

}  // namespace expander