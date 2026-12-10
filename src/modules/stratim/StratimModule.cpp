#include "StratimModule.h"
#include "ParameterMap.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace expander {

namespace {
double clampd(double x, double lo, double hi) { return std::max(lo, std::min(hi, x)); }
}

StratimModule::StratimModule() {
    // Page A
    specs_[0] = {"OSC CFG", 16, 0.0, 7.0, 0.0, false, WidgetHint::Choice, nullptr, 8};
    // 8 labels handled by choiceCount? We'll set choices? ParamSpec choices pointer. Need static labels.
    static const char* const kOscCfg[8] = {"SAW/SAW","SAW/SQR","SQR/SAW","SQR/SQR","SAW+SYN","S/Q+SYN","Q/S+SYN","SQR+SYN"};
    specs_[0].choices = kOscCfg;
    specs_[0].numChoices = 8;
    specs_[1] = {"VCO2 TUNE", 17, -24.0, 24.0, 0.0, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[2] = {"BEAT HZ", 18, -5.0, 5.0, 0.3, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[3] = {"VCO1 LVL", 19, 0.0, 1.0, 0.75, false, WidgetHint::Level, nullptr, 0};
    specs_[4] = {"VCO2 LVL", 20, 0.0, 1.0, 0.70, false, WidgetHint::Level, nullptr, 0};
    specs_[5] = {"CUTOFF", 21, 20.0, 18000.0, 1400.0, false, WidgetHint::Filter, nullptr, 0};
    specs_[6] = {"RESO", 22, 0.0, 1.0, 0.2, false, WidgetHint::Filter, nullptr, 0};
    specs_[7] = {"ENVMOD", 23, -1.0, 1.0, 0.45, true, WidgetHint::Bipolar, nullptr, 0};
    // Page B
    specs_[8] = {"ATK", 24, 0.0005, 3.0, 0.002, false, WidgetHint::Envelope, nullptr, 0};
    specs_[9] = {"DEC", 25, 0.005, 4.0, 0.45, false, WidgetHint::Envelope, nullptr, 0};
    specs_[10] = {"SUS", 26, 0.0, 1.0, 0.85, false, WidgetHint::Envelope, nullptr, 0};
    specs_[11] = {"REL", 27, 0.005, 4.0, 0.18, false, WidgetHint::Envelope, nullptr, 0};
    specs_[12] = {"F.ATK", 28, 0.0005, 3.0, 0.001, false, WidgetHint::Envelope, nullptr, 0};
    specs_[13] = {"F.D/R", 29, 0.005, 4.0, 0.35, false, WidgetHint::Envelope, nullptr, 0};
    specs_[14] = {"F.SUS", 30, 0.0, 1.0, 0.15, false, WidgetHint::Envelope, nullptr, 0};
    specs_[15] = {"VOL", 31, -60.0, 0.0, -3.0, false, WidgetHint::Level, nullptr, 0};
    // CFG
    static const char* const kGlideTyp[6] = {"EXP","LIN-TIM","LIN-RAT","LEG-EXP","LEG-LT","LEG-LR"};
    static const char* const kPrio[3] = {"LAST","LOW","HIGH"};
    static const char* const kTrig[4] = {"RTRG+0","RETRIG","LEG+0","LEGATO"};
    cfgSpecs_[0] = {"F.REL OFS", -1, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar, nullptr, 0};
    cfgSpecs_[1] = {"GLIDE", -1, 0.0, 1.0, 0.0, false, WidgetHint::Dial, nullptr, 0};
    cfgSpecs_[2] = {"GLIDE TYP", -1, 0.0, 5.0, 0.0, false, WidgetHint::Choice, kGlideTyp, 6};
    cfgSpecs_[3] = {"PRIORITY", -1, 0.0, 2.0, 0.0, false, WidgetHint::Choice, kPrio, 3};
    cfgSpecs_[4] = {"TRIG MODE", -1, 0.0, 3.0, 0.0, false, WidgetHint::Choice, kTrig, 4};
    cfgSpecs_[5] = {"KEY TRK", -1, 0.0, 1.0, 0.5, false, WidgetHint::Dial, nullptr, 0};
    cfgSpecs_[6] = {"FLT VEL", -1, 0.0, 1.0, 0.35, false, WidgetHint::Dial, nullptr, 0};
    cfgSpecs_[7] = {"AMP VEL", -1, 0.0, 1.0, 0.5, false, WidgetHint::Dial, nullptr, 0};

    for (int i = 0; i < 16; ++i) norm_[static_cast<size_t>(i)] = valueToNorm(specs_[i], specs_[i].def);
    for (int i = 0; i < 8; ++i) cnorm_[static_cast<size_t>(i)] = valueToNorm(cfgSpecs_[i], cfgSpecs_[i].def);

    smVol_ = std::pow(10.0, -3.0 / 20.0);
}

void StratimModule::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    reset();
    smCutoff_ = normToValue(specs_[5], norm_[5]);
    smFc_ = smCutoff_;
    smReso_ = norm_[6];
    smSemi_ = normToValue(specs_[1], norm_[1]);
    smBeat_ = normToValue(specs_[2], norm_[2]);
    smV1_ = norm_[3];
    smV2_ = norm_[4];
    smEnvMod_ = norm_[7];
    smVol_ = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0);
}

void StratimModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = clampd(norm, 0.0, 1.0);
}

void StratimModule::setConfigParam(int index, double norm) {
    if (index < 0 || index >= 8) return;
    cnorm_[static_cast<size_t>(index)] = clampd(norm, 0.0, 1.0);
}

void StratimModule::reset() {
    for (auto& h : held_) { h.active = false; h.note = -1; h.vel = 0.0f; }
    heldCount_ = 0;
    currentNote_ = -1;
    currentVel_ = 0.0f;
    gate_ = false;
    sounding_ = false;
    pitch_ = 60.0;
    targetPitch_ = 60.0;
    pitchBend_ = 0.0;
    glideRem_ = 0;
    fEnv_ = 0.0;
    aEnv_ = 0.0;
    fStage_ = 0;
    aStage_ = 0;
    s1_ = s2_ = s3_ = s4_ = 0.0;
    ph1_ = ph2_ = 0.0;
}

int StratimModule::winnerNote() const {
    int prio = (int)std::lround(cnorm_[3] * 2.0);
    int winner = -1;
    for (int i = 0; i < 16; ++i) {
        if (!held_[static_cast<size_t>(i)].active) continue;
        int n = held_[static_cast<size_t>(i)].note;
        if (winner < 0) { winner = n; continue; }
        if (prio == 1) { if (n < winner) winner = n; }      // LOW
        else if (prio == 2) { if (n > winner) winner = n; } // HIGH
        else { winner = n; } // LAST: later overwrites (we iterate in insertion order; last active wins)
    }
    // For LAST, ensure last inserted wins: recompute by scanning and picking last active
    if (prio == 0) {
        winner = -1;
        for (int i = 0; i < 16; ++i) {
            if (held_[static_cast<size_t>(i)].active) winner = held_[static_cast<size_t>(i)].note;
        }
    }
    return winner;
}

void StratimModule::addHeld(int note, float vel) {
    for (auto& h : held_) {
        if (h.active && h.note == note) { h.vel = vel; return; }
    }
    for (auto& h : held_) {
        if (!h.active) { h.active = true; h.note = note; h.vel = vel; ++heldCount_; return; }
    }
}

void StratimModule::removeHeld(int note) {
    for (auto& h : held_) {
        if (h.active && h.note == note) { h.active = false; h.note = -1; if (heldCount_ > 0) --heldCount_; return; }
    }
}

void StratimModule::triggerEnvelopes(bool resetToZero, bool doTrigger) {
    if (!doTrigger) return;
    if (resetToZero) { fEnv_ = 0.0; aEnv_ = 0.0; }
    fStage_ = 1;
    aStage_ = 1;
}

void StratimModule::setupGlide(bool legatoTransition, bool wasSounding) {
    int type = (int)std::lround(cnorm_[2] * 5.0);
    type = (int)clampd(type, 0, 5);
    bool legMode = (type >= 3);
    bool doGlide = true;
    if (!wasSounding) doGlide = false;
    if (legMode && !legatoTransition) doGlide = false;
    double glideSec = 1.5 * cnorm_[1] * cnorm_[1];
    int interval = (int)std::lround(std::fabs(targetPitch_ - pitch_));
    if (doGlide && glideSec > 1e-6) {
        glideStart_ = pitch_;
        glideTarget_ = targetPitch_;
        if (type % 3 == 0) {
            glideMode_ = 0;
            glideTau_ = glideSec * sr_;
            glideTotal_ = (int)(glideSec * sr_ * 4.0);
            if (glideTotal_ < 1) glideTotal_ = 1;
        } else if (type % 3 == 1) {
            glideMode_ = 1;
            glideTotal_ = (int)(glideSec * sr_);
            if (glideTotal_ < 1) glideTotal_ = 1;
        } else {
            glideMode_ = 2;
            glideTotal_ = (int)(glideSec * sr_ * std::max(1, interval));
            if (glideTotal_ < 1) glideTotal_ = 1;
        }
        glideRem_ = glideTotal_;
    } else {
        pitch_ = targetPitch_;
        glideRem_ = 0;
    }
}

static double polyblep(double t, double dt) {
    if (dt <= 0.0) return 0.0;
    if (t < dt) {
        double x = t / dt;
        return x + x - x * x - 1.0;
    }
    if (t > 1.0 - dt) {
        double x = (t - 1.0) / dt;
        return x * x + x + x + 1.0;
    }
    return 0.0;
}

void StratimModule::process(const MidiEvent* evts, int n, const float* /*inL*/, const float* /*inR*/,
                            float* L, float* R, int frames) {
    // Apply events
    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        if (ev.type == MidiEvent::NoteOn) {
            float vel = (float)ev.b / 127.0f;
            if (ev.value > 0) vel = (float)ev.value;
            if (vel > 0.0f) {
                addHeld(ev.a, vel);
                bool wasSounding = sounding_;
                int prio = (int)std::lround(cnorm_[3] * 2.0);
                int w = winnerNote();
                bool legatoTransition = wasSounding && (cnorm_[4] >= 2.0/3.0); // LEG modes? trigMode 2 or 3
                // trig mode index
                int trigMode = (int)std::lround(cnorm_[4] * 3.0);
                legatoTransition = wasSounding && (trigMode >= 2);
                targetPitch_ = (double)w + pitchBend_;
                setupGlide(legatoTransition, wasSounding);
                currentNote_ = w;
                currentVel_ = vel;
                bool resetToZero = (trigMode == 0 || trigMode == 2); // +0 modes
                bool doTrigger = true;
                if (legatoTransition && (trigMode == 2 || trigMode == 3)) {
                    // LEG*: do not retrigger
                    doTrigger = false;
                }
                triggerEnvelopes(resetToZero, doTrigger);
                gate_ = true;
                sounding_ = true;
            } else {
                // vel 0 -> note off
                removeHeld(ev.a);
                if (currentNote_ == ev.a) {
                    int w = winnerNote();
                    if (w >= 0) {
                        currentNote_ = w;
                        targetPitch_ = (double)w + pitchBend_;
                        setupGlide(true, true);
                    } else {
                        gate_ = false;
                        fStage_ = 4;
                        aStage_ = 4;
                        sounding_ = false;
                    }
                }
            }
        } else if (ev.type == MidiEvent::NoteOff) {
            removeHeld(ev.a);
            if (currentNote_ == ev.a) {
                int w = winnerNote();
                if (w >= 0) {
                    currentNote_ = w;
                    targetPitch_ = (double)w + pitchBend_;
                    setupGlide(true, true);
                } else {
                    gate_ = false;
                    fStage_ = 4;
                    aStage_ = 4;
                    sounding_ = false;
                }
            }
        } else if (ev.type == MidiEvent::PitchBend) {
            double v = ev.value;
            if (v == 0.0 && ev.b != 0) v = (ev.b - 8192) / 8192.0;
            pitchBend_ = clampd(v * 2.0, -2.0, 2.0);
            if (currentNote_ >= 0) targetPitch_ = (double)currentNote_ + pitchBend_;
        }
    }

    // Read params
    double cutoffBase = normToValue(specs_[5], norm_[5]);
    double reso = norm_[6];
    double envMod = normToValue(specs_[7], norm_[7]);
    double semi = normToValue(specs_[1], norm_[1]);
    double beatHz = normToValue(specs_[2], norm_[2]);
    double v1lvl = norm_[3];
    double v2lvl = norm_[4];
    double aAtk = normToValue(specs_[8], norm_[8]);
    double aDec = normToValue(specs_[9], norm_[9]);
    double aSus = norm_[10];
    double aRel = normToValue(specs_[11], norm_[11]);
    double fAtk = normToValue(specs_[12], norm_[12]);
    double fDec = normToValue(specs_[13], norm_[13]);
    double fSus = norm_[14];
    double volDb = normToValue(specs_[15], norm_[15]);
    // F.D/R (slot 13) drives both filter decay and release; F.REL OFS (CFG 0)
    // offsets release only, as a x4^ofs multiplier (0.0 -> identical times).
    const double relOfs = normToValue(cfgSpecs_[0], cnorm_[0]);
    double fRel = clampd(fDec * std::pow(4.0, relOfs), 0.005, 8.0);
    double keyTrack = cnorm_[5];
    double fltVelAmt = cnorm_[6];
    double ampVelAmt = cnorm_[7];

    aAtk_ = aAtk; aDec_ = aDec; aSus_ = aSus; aRel_ = aRel;
    fAtk_ = fAtk; fDec_ = fDec; fSus_ = fSus; fRel_ = fRel;

    int oscBits = (int)std::lround(norm_[0] * 7.0);
    bool vco1Sq = (oscBits & 1) != 0;
    bool vco2Sq = (oscBits & 2) != 0;
    bool hardSync = (oscBits & 4) != 0;

    double sr = sr_;
    double tau = 0.005 * sr;
    double coeff = 1.0 - std::exp(-1.0 / tau);
    double volLin = std::pow(10.0, volDb / 20.0);

    for (int i = 0; i < frames; ++i) {
        // Smooth parameters per sample for instant 5ms response
        smCutoff_ += (cutoffBase - smCutoff_) * coeff;
        smReso_ += (reso - smReso_) * coeff;
        smSemi_ += (semi - smSemi_) * coeff;
        smBeat_ += (beatHz - smBeat_) * coeff;
        smV1_ += (v1lvl - smV1_) * coeff;
        smV2_ += (v2lvl - smV2_) * coeff;
        smEnvMod_ += (envMod - smEnvMod_) * coeff;
        smVol_ += (volLin - smVol_) * coeff;
        // glide update
        if (glideRem_ > 0) {
            if (glideMode_ == 0) {
                double a = 1.0 - std::exp(-1.0 / std::max(1.0, glideTau_));
                pitch_ += (glideTarget_ - pitch_) * a;
            } else {
                double progress = 1.0 - (double)glideRem_ / (double)std::max(1, glideTotal_);
                pitch_ = glideStart_ + (glideTarget_ - glideStart_) * progress;
            }
            --glideRem_;
            if (glideRem_ <= 0) pitch_ = glideTarget_;
        }

        // Dynamic cutoff target with key tracking and envelope modulation
        double fcTarget = smCutoff_;
        if (currentNote_ >= 0) {
            double keyDelta = ((double)currentNote_ - 60.0) / 12.0 * keyTrack;
            double velScale = (1.0 - fltVelAmt) + fltVelAmt * (double)currentVel_;
            double envDelta = smEnvMod_ * fEnv_ * 6.0 * velScale;
            fcTarget *= std::pow(2.0, keyDelta + envDelta);
        }
        fcTarget = clampd(fcTarget, 20.0, 0.43 * sr);
        smFc_ += (fcTarget - smFc_) * coeff;

        // envelopes update
        // filter env
        switch (fStage_) {
            case 1: // attack
                fEnv_ += (1.0 - fEnv_) * (1.0 - std::exp(-1.0 / std::max(1e-6, fAtk_ * sr)));
                if (fEnv_ >= 0.999) { fEnv_ = 1.0; fStage_ = 2; }
                break;
            case 2: // decay
                fEnv_ += (fSus_ - fEnv_) * (1.0 - std::exp(-1.0 / std::max(1e-6, fDec_ * sr)));
                if (std::fabs(fEnv_ - fSus_) < 1e-4) { fEnv_ = fSus_; fStage_ = 3; }
                break;
            case 3: // sustain
                fEnv_ = fSus_;
                break;
            case 4: // release
                fEnv_ += (0.0 - fEnv_) * (1.0 - std::exp(-1.0 / std::max(1e-6, fRel_ * sr)));
                if (fEnv_ <= 1e-4) { fEnv_ = 0.0; fStage_ = 0; }
                break;
            default:
                fEnv_ = 0.0;
                break;
        }
        // amp env
        switch (aStage_) {
            case 1:
                aEnv_ += (1.0 - aEnv_) * (1.0 - std::exp(-1.0 / std::max(1e-6, aAtk_ * sr)));
                if (aEnv_ >= 0.999) { aEnv_ = 1.0; aStage_ = 2; }
                break;
            case 2:
                aEnv_ += (aSus_ - aEnv_) * (1.0 - std::exp(-1.0 / std::max(1e-6, aDec_ * sr)));
                if (std::fabs(aEnv_ - aSus_) < 1e-4) { aEnv_ = aSus_; aStage_ = 3; }
                break;
            case 3:
                aEnv_ = aSus_;
                break;
            case 4:
                aEnv_ += (0.0 - aEnv_) * (1.0 - std::exp(-1.0 / std::max(1e-6, aRel_ * sr)));
                if (aEnv_ <= 1e-4) { aEnv_ = 0.0; aStage_ = 0; }
                break;
            default:
                aEnv_ = 0.0;
                break;
        }

        if (!gate_) {
            // keep release
        }

        // frequencies
        double f1 = 440.0 * std::pow(2.0, (pitch_ + pitchBend_ - 69.0) / 12.0);
        double f2 = std::max(0.1, f1 * std::pow(2.0, smSemi_ / 12.0) + smBeat_);

        // phases
        double inc1 = f1 / sr;
        double inc2 = f2 / sr;
        double dt1 = inc1;
        double dt2 = inc2;

        int oscBits2 = oscBits;
        bool sync = (oscBits2 & 4) != 0;

        double phase1Start = ph1_;
        ph1_ += inc1;
        bool wrapped = false;
        double frac = 0.0;
        if (ph1_ >= 1.0) {
            wrapped = true;
            frac = (ph1_ - 1.0) / inc1;
            ph1_ -= 1.0;
        }
        if (sync && wrapped) {
            ph2_ = frac * inc2;
        } else {
            ph2_ += inc2;
            if (ph2_ >= 1.0) ph2_ -= 1.0;
        }

        // PolyBLEP waveforms
        auto saw = [&](double phase, double dt, bool square) -> double {
            double t = phase;
            double s = (2.0 * t - 1.0) - polyblep(t, dt);
            if (square) {
                double sq = (t < 0.5) ? 1.0 : -1.0;
                sq += polyblep(t, dt);
                sq -= polyblep(std::fmod(t + 0.5, 1.0), dt);
                return sq;
            }
            return s;
        };

        double w1 = vco1Sq ? saw(ph1_, dt1, true) : saw(ph1_, dt1, false);
        // for vco2, use phase2 (already reset if sync)
        double w2 = vco2Sq ? saw(ph2_, dt2, true) : saw(ph2_, dt2, false);

        // If sync occurred, apply PolyBLEP discontinuity correction? We already use polyblep at wrap via phase near 0; okay.

        // mixer
        double scale1 = (smV1_ <= 0.55) ? (smV1_ / 0.55) : (1.0 + (smV1_ - 0.55) / 0.45);
        double scale2 = (smV2_ <= 0.55) ? (smV2_ / 0.55) : (1.0 + (smV2_ - 0.55) / 0.45);
        double mix = scale1 * w1 + scale2 * w2;
        double x = mix;
        double sat = std::tanh(x + 0.12 * x * x);

        // 2x oversampled closed-form TPT/ZDF 4-pole Moog ladder filter
        double srOs = 2.0 * sr;
        double g = std::tan(kPi * smFc_ / srOs);
        if (!std::isfinite(g) || g < 0.0) g = 0.0;
        double G = g / (1.0 + g);
        double G2 = G * G;
        double G3 = G2 * G;
        double G4 = G3 * G;
        double k = smReso_ * 4.15; // Clean self-oscillation at max resonance
        double in = sat;
        double out = 0.0;
        for (int os = 0; os < 2; ++os) {
            double S1 = s1_ / (1.0 + g);
            double S2 = s2_ / (1.0 + g);
            double S3 = s3_ / (1.0 + g);
            double S4 = s4_ / (1.0 + g);
            double Stot = G3 * S1 + G2 * S2 + G * S3 + S4;
            double v4 = (G4 * in + Stot) / (1.0 + k * G4);
            double u = std::tanh(in - k * v4);
            double v1 = G * u + S1;
            s1_ = 2.0 * v1 - s1_;
            double v2 = G * v1 + S2;
            s2_ = 2.0 * v2 - s2_;
            double v3 = G * v2 + S3;
            s3_ = 2.0 * v3 - s3_;
            v4 = G * v3 + S4;
            s4_ = 2.0 * v4 - s4_;
            // True resonance passband compensation (no raw dry input leakage!)
            out = v4 * (1.0 + 0.45 * smReso_);
        }
        if (!std::isfinite(out)) { out = 0.0; s1_ = s2_ = s3_ = s4_ = 0.0; }

        double vca = aEnv_ * ((1.0 - ampVelAmt) + ampVelAmt * (double)currentVel_);
        // Scaled to sit at standard -12..-9 dBFS nominal mix level
        constexpr double kSynthTrim = 0.38;
        double audio = out * vca * smVol_ * kSynthTrim;
        if (!std::isfinite(audio)) audio = 0.0;

        L[i] = (float)audio;
        R[i] = (float)audio;
    }
}

}  // namespace expander
