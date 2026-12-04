#include "MidiInputRouter.h"

#include <chrono>
#include <cstdio>

#include "MidiClock.h"

namespace expander {

std::atomic<bool> MidiInputRouter::verbose_{false};

MidiInputRouter::MidiInputRouter() = default;
MidiInputRouter::~MidiInputRouter() {
    stop();
}

void MidiInputRouter::setVerbose(bool v) { verbose_.store(v, std::memory_order_relaxed); }
bool MidiInputRouter::verbose() { return verbose_.load(std::memory_order_relaxed); }

juce::Array<juce::MidiDeviceInfo> MidiInputRouter::availableDevices() {
    return juce::MidiInput::getAvailableDevices();
}

bool MidiInputRouter::start(MidiRingBuffer& ring, const juce::String& identifier) {
    stop();
    ring_ = &ring;
    input_ = juce::MidiInput::openDevice(identifier, this);
    if (input_ == nullptr) {
        std::fprintf(stderr, "[midi] openDevice FAILED for '%s'\n", identifier.toRawUTF8());
        ring_ = nullptr;
        return false;
    }
    openedId_ = identifier;
    input_->start();
    std::fprintf(stderr, "[midi] opened '%s' (id='%s') and started\n",
                 identifier.toRawUTF8(), identifier.toRawUTF8());
    return true;
}

void MidiInputRouter::stop() {
    if (input_ != nullptr) {
        input_.reset();
        std::fprintf(stderr, "[midi] stopped '%s'\n", openedId_.toRawUTF8());
    }
    openedId_ = juce::String();
    ring_ = nullptr;
}

void MidiInputRouter::handleIncomingMidiMessage(juce::MidiInput* source,
                                                const juce::MidiMessage& m) {
    (void)source;
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    dispatchAt(m, std::chrono::duration<double>(now).count());
}

void MidiInputRouter::dispatch(const juce::MidiMessage& m) {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    dispatchAt(m, std::chrono::duration<double>(now).count());
}

void MidiInputRouter::dispatchAt(const juce::MidiMessage& m, double nowSeconds) {
    // MIDI Clock (0xF8, 24 PPQN): feed the shared lock-free state with an explicit
    // timestamp (deterministic in tests) and never flood the ring. Start (0xFA)
    // resets arp phase; Stop (0xFC) clears active.
    if (m.isMidiClock()) { g_midiClock.onTickAt(nowSeconds); return; }
    if (m.isMidiStart()) { g_midiClock.start(); return; }
    if (m.isMidiStop()) { g_midiClock.stop(); return; }
    // Drop remaining realtime / active-sense / syssex so they never reach the ring.
    if (m.isActiveSense() || m.isSysEx() ||
        m.isSongPositionPointer() || m.isQuarterFrame() || m.isFullFrame() ||
        m.isMidiMachineControlMessage()) {
        return;
    }
    if (ring_ == nullptr) {
        return;
    }
    MidiEvent e{};
    e.channel = m.getChannel() - 1;
    if (e.channel < 0) {
        e.channel = 0;
    }

    if (m.isNoteOn()) {
        e.type = MidiEvent::NoteOn;
        e.a = m.getNoteNumber();
        e.b = m.getVelocity();
    } else if (m.isNoteOff()) {
        e.type = MidiEvent::NoteOff;
        e.a = m.getNoteNumber();
        e.b = 0;
    } else if (m.isController()) {
        e.type = MidiEvent::CC;
        e.a = m.getControllerNumber();
        e.b = m.getControllerValue();
    } else if (m.isPitchWheel()) {
        e.type = MidiEvent::PitchBend;
        e.value = (m.getPitchWheelValue() - 0x2000) / 8192.0;
    } else if (m.isAftertouch()) {
        e.type = MidiEvent::Aftertouch;
        e.value = m.getAfterTouchValue() / 127.0;
    } else {
        return;
    }
    const bool ok = ring_->push(e);
    if (verbose_) {
        const char* t = e.type == MidiEvent::NoteOn ? "NOTEON" :
                        e.type == MidiEvent::NoteOff ? "NOTEOFF" :
                        e.type == MidiEvent::CC ? "CC" :
                        e.type == MidiEvent::PitchBend ? "PITCH" : "AFTER";
        std::fprintf(stderr, "[midi] %s ch=%d a=%d b=%d val=%.3f pushed=%d\n",
                     t, e.channel + 1, e.a, e.b, e.value, ok ? 1 : 0);
    }
}

}  // namespace expander