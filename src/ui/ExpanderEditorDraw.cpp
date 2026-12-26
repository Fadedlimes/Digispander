#include "ExpanderEditor.h"
#include "ExpanderEditorInternal.h"

#include "MidiClock.h"
#include "PdCurveShape.h"
#include "TrackInsert.h"
#include "Delay.h"
#include "viz/VizRegistry.h"
#include "strata/StrataModule.h"
#include "strata/WavetableBank.h"
#include "granular/GranularModule.h"
#include "SessionRecorder.h"
#include "PopupLayout.h"
#include "ParameterMap.h"

using namespace expander::detail;

namespace expander {

void ExpanderEditor::clear() { std::fill(fb_.begin(), fb_.end(), false); }

void ExpanderEditor::px(int x, int y) {
    if (x < 0 || y < 0 || x >= kVW || y >= kVH) return;
    fb_[static_cast<size_t>(y) * kVW + static_cast<size_t>(x)] = true;
}

void ExpanderEditor::rect(int x, int y, int w, int h) {
    hline(x, y, w); hline(x, y + h - 1, w); vline(x, y, h); vline(x + w - 1, y, h);
}

void ExpanderEditor::hline(int x, int y, int w) {
    for (int i = 0; i < w; ++i) px(x + i, y);
}

void ExpanderEditor::vline(int x, int y, int h) {
    for (int j = 0; j < h; ++j) px(x, y + j);
}

void ExpanderEditor::bar(int x, int y, int w, int h, float value01) {
    value01 = std::clamp(value01, 0.0f, 1.0f);
    chamfer(x, y, w, h);
    dither(x + 1, y + 1, w - 2, h - 2, 25);  // subtle 25% track
    const int fill = static_cast<int>(value01 * (w - 2));
    for (int i = 0; i < fill; ++i) { hline(x + 1 + i, y + 1, 1); vline(x + 1 + i, y + 1, h - 2); }
}

void ExpanderEditor::chamfer(int x, int y, int w, int h) {
    // 1px-clipped corners (rounded 1-bit frame).
    hline(x + 1, y, w - 2); hline(x + 1, y + h - 1, w - 2);
    vline(x, y + 1, h - 2); vline(x + w - 1, y + 1, h - 2);
    px(x, y); px(x + w - 1, y); px(x, y + h - 1); px(x + w - 1, y + h - 1);
}

void ExpanderEditor::dither(int x, int y, int w, int h, int level) {
    static const int kBayer[4][4] = {
        {0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}
    };
    const int thr = (level == 50) ? 8 : 4;  // 50% or 25%
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            if (kBayer[yy & 3][xx & 3] < thr) px(xx, yy);
}

void ExpanderEditor::shadow(int x, int y, int w, int h) {
    // 2px offset dithered drop-shadow behind modals.
    dither(x + 2, y + 2, w, h, 50);
}

void ExpanderEditor::clearBox(int x, int y, int w, int h) {
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            if (xx >= 0 && xx < kVW && yy >= 0 && yy < kVH)
                fb_[static_cast<size_t>(yy) * kVW + static_cast<size_t>(xx)] = false;
}

void ExpanderEditor::icon(int x, int y, const unsigned char* d) {
    for (int r = 0; r < 16; ++r) {
        const unsigned char b0 = d[r * 2], b1 = d[r * 2 + 1];
        for (int gx = 0; gx < 16; ++gx)
            if (gx < 8 ? (b0 & (1 << (7 - gx))) : (b1 & (1 << (15 - gx))))
                px(x + gx, y + r);
    }
}

void ExpanderEditor::text(int x, int y, const juce::String& s, int scale) {
    int cx = x;
    for (int i = 0; i < s.length(); ++i) {
        const unsigned char* g = findGlyph(s[i]);
        for (int r = 0; r < 8; ++r)
            for (int cbit = 0; cbit < 6; ++cbit)
                if (g[r] & (1 << (5 - cbit)))
                    for (int sy = 0; sy < scale; ++sy)
                        for (int sx = 0; sx < scale; ++sx)
                            px(cx + cbit * scale + sx, y + r * scale + sy);
        cx += 6 * scale;
    }
}

void ExpanderEditor::textInv(int x, int y, const juce::String& s, int scale) {
    int cx = x;
    for (int i = 0; i < s.length(); ++i) {
        const unsigned char* g = findGlyph(s[i]);
        for (int r = 0; r < 8; ++r)
            for (int cbit = 0; cbit < 6; ++cbit)
                if (g[r] & (1 << (5 - cbit)))
                    for (int sy = 0; sy < scale; ++sy)
                        for (int sx = 0; sx < scale; ++sx) {
                            const int xx = cx + cbit * scale + sx;
                            const int yy = y + r * scale + sy;
                            if (xx >= 0 && yy >= 0 && xx < kVW && yy < kVH)
                                fb_[static_cast<size_t>(yy) * kVW + static_cast<size_t>(xx)] = false;
                        }
        cx += 6 * scale;
    }
}

void ExpanderEditor::drawWidget(WidgetHint hint, int x, int y, int w, int h, float v, int paramIndex) {
    v = std::clamp(v, 0.0f, 1.0f);
    const int cx = x + w / 2;
    const int cy = y + h / 2;
    switch (hint) {
        case WidgetHint::Choice: {
            rect(x, y, w, h);
            const int cells = 4;
            const int cw = (w - 2) / cells;
            const int sel = std::min(cells - 1, static_cast<int>(v * cells));
            for (int i = 1; i < cells; ++i) vline(x + 1 + i * cw, y + 1, h - 2);
            rect(x + 2 + sel * cw, y + 2, cw - 2, h - 4);
            break;
        }
        case WidgetHint::Dial: {
            const int r = std::min(w, h) / 2 - 2;
            int dx = r, dy = 0, err = 1 - r;
            while (dx >= dy) {
                px(cx + dx, cy + dy); px(cx + dy, cy + dx);
                px(cx - dy, cy + dx); px(cx - dx, cy + dy);
                px(cx - dx, cy - dy); px(cx - dy, cy - dx);
                px(cx + dy, cy - dx); px(cx + dx, cy - dy);
                ++dy;
                if (err < 0) err += 2 * dy + 1;
                else { --dx; err += 2 * (dy - dx) + 1; }
            }
            const double tickAngles[3] = {-225.0, -90.0, 45.0};
            for (double deg : tickAngles) {
                const double a = deg * M_PI / 180.0;
                px(cx + static_cast<int>((r + 1) * std::cos(a)), cy + static_cast<int>((r + 1) * std::sin(a)));
            }
            const double ang = (-225.0 + v * 270.0) * M_PI / 180.0;
            const int nx = cx + static_cast<int>((r - 2) * std::cos(ang));
            const int ny = cy + static_cast<int>((r - 2) * std::sin(ang));
            int steps = std::max(1, r - 2);
            for (int i = 0; i <= steps; ++i) {
                px(cx + (nx - cx) * i / steps, cy + (ny - cy) * i / steps);
            }
            px(cx, cy);
            break;
        }
        case WidgetHint::Waveform: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int amp = h / 2 - 3;
            auto shapeAt = [&](double t) -> double {
                const double sine = std::sin(6.283185307179586 * t);
                const double tri  = (t < 0.5) ? (4.0 * t - 1.0) : (3.0 - 4.0 * t);
                const double saw  = 2.0 * t - 1.0;
                const double sqr  = (t < 0.5) ? 1.0 : -1.0;
                if (v < 1.0 / 3.0) return sine * (1.0 - v * 3.0) + tri * (v * 3.0);
                if (v < 2.0 / 3.0) { const double f = (v - 1.0 / 3.0) * 3.0; return tri * (1.0 - f) + saw * f; }
                const double f = (v - 2.0 / 3.0) * 3.0;
                return saw * (1.0 - f) + sqr * f;
            };
            int prevY = cy - static_cast<int>(shapeAt(0.0) * amp);
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n * 2.0;
                const int xx = x + 1 + i;
                const int py = cy - static_cast<int>(shapeAt(t - std::floor(t)) * amp);
                px(xx, py);
                if (std::abs(py - prevY) > 2) vline(xx, std::min(py, prevY), std::abs(py - prevY));
                prevY = py;
            }
            break;
        }
        case WidgetHint::Waveform2: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int amp = h / 2 - 3;
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n;
                const double saw = 2.0 * t - 1.0;
                const double sqr = (t < 0.5) ? 1.0 : -1.0;
                const double tri = (t < 0.5) ? (4.0 * t - 1.0) : (3.0 - 4.0 * t);
                double s = saw * (1.0 - v) + sqr * v;
                (void)tri;
                const int py = cy - static_cast<int>(s * amp);
                px(x + 1 + i, py);
            }
            break;
        }
        case WidgetHint::Filter: {
            rect(x, y, w, h);
            const int n = w - 2;
            const double cutoff = 0.1 + v * 0.8;
            const double reso = 0.5 + (1.0 - v) * 4.0;
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n;
                double resp;
                if (t < cutoff) resp = 1.0;
                else resp = std::exp(-(t - cutoff) * 8.0);
                const double d = (t - cutoff) / 0.08;
                resp += 0.5 * std::exp(-d * d) * (reso - 0.5) * 0.5;
                resp = std::clamp(resp, 0.0, 1.0);
                const int py = y + h - 2 - static_cast<int>(resp * (h - 3));
                px(x + 1 + i, py);
                for (int yy = py; yy < y + h - 1; ++yy)
                    if (((x + 1 + i) & 1) == 0 && (yy & 1) == 0) px(x + 1 + i, yy);
            }
            break;
        }
        case WidgetHint::AlgoDiagram: {
            rect(x, y, w, h);
            const int idx = choiceIndex(8, v);
            const bool four = idx >= 4;
            const int algo = idx % 4;
            const int cols = four ? 4 : 3;
            const int boxW = 18, boxH = 16, gap = 6;
            const int totalW = cols * boxW + (cols - 1) * gap;
            const int totalH = 2 * boxH + gap;
            const int sx = x + (w - totalW) / 2;
            const int sy = y + (h - totalH) / 2;
            auto tb = [&](int tx, int ty, const juce::String& str) {
                int cx = tx;
                for (int i = 0; i < str.length(); ++i) {
                    const unsigned char* g = findGlyph(str[i]);
                    for (int r = 0; r < 8; ++r)
                        for (int cb = 0; cb < 6; ++cb)
                            if (g[r] & (1 << (5 - cb))) {
                                const int fx = cx + cb, fy = ty + r;
                                if (fx >= 0 && fx < kVW && fy >= 0 && fy < kVH)
                                    fb_[static_cast<size_t>(fy) * kVW + static_cast<size_t>(fx)] = false;
                            }
                    cx += 6;
                }
            };
            auto box = [&](int col, int row, int num, bool carrier) {
                const int bx = sx + col * (boxW + gap);
                const int by = sy + row * (boxH + gap);
                const int dx = bx + (boxW - 6) / 2;
                const int dy = by + (boxH - 8) / 2;
                if (carrier) {
                    for (int yy = by; yy < by + boxH; ++yy) hline(bx, yy, boxW);
                    tb(dx, dy, juce::String(num));
                } else {
                    rect(bx, by, boxW, boxH);
                    text(dx, dy, juce::String(num));
                }
            };
            auto line = [&](int x1, int y1, int x2, int y2) {
                if (x1 == x2) vline(x1, std::min(y1, y2), std::abs(y2 - y1));
                else hline(std::min(x1, x2), y1, std::abs(x2 - x1));
            };
            const int rowY[2] = {sy, sy + boxH + gap};
            const int colX[4] = {sx, sx+boxW+gap, sx+2*(boxW+gap), sx+3*(boxW+gap)};
            const int mid = boxH / 2;
            if (!four) {
                switch (algo) {
                    case 0: box(0,1,3,false); box(1,1,2,false); box(2,1,1,true);
                        line(colX[0]+boxW,rowY[1]+mid,colX[1],rowY[1]+mid); line(colX[1]+boxW,rowY[1]+mid,colX[2],rowY[1]+mid); break;
                    case 1: box(0,0,2,false); box(1,0,3,false); box(1,1,1,true);
                        line(colX[1]+mid,rowY[0]+boxH,colX[1]+mid,rowY[1]);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[1]+mid);
                        line(colX[0]+mid,rowY[1]+mid,colX[1],rowY[1]+mid); break;
                    case 2: box(0,0,2,false); box(0,1,1,true); box(2,1,3,true);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[1]); break;
                    default: box(0,1,1,true); box(1,1,2,true); box(2,1,3,true); break;
                }
            } else {
                switch (algo) {
                    case 0: box(0,1,4,false); box(1,1,3,false); box(2,1,2,false); box(3,1,1,true);
                        line(colX[0]+boxW,rowY[1]+mid,colX[1],rowY[1]+mid); line(colX[1]+boxW,rowY[1]+mid,colX[2],rowY[1]+mid); line(colX[2]+boxW,rowY[1]+mid,colX[3],rowY[1]+mid); break;
                    case 1: box(0,0,4,false); box(0,1,3,true); box(2,0,2,false); box(2,1,1,true);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[1]); line(colX[2]+mid,rowY[0]+boxH,colX[2]+mid,rowY[1]); break;
                    case 2: box(0,0,3,false); box(1,0,4,false); box(2,0,2,false); box(2,1,1,true);
                        line(colX[1]+boxW,rowY[0]+mid,colX[2],rowY[0]+mid);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[0]+boxH+3);
                        line(colX[0]+mid,rowY[0]+boxH+3,colX[2]+mid+3,rowY[0]+boxH+3);
                        line(colX[2]+mid+3,rowY[0]+boxH+3,colX[2]+mid+3,rowY[0]+boxH);
                        line(colX[2]+mid-3,rowY[0]+boxH,colX[2]+mid-3,rowY[1]); break;
                    default: box(0,1,1,true); box(1,1,2,true); box(2,1,3,true); box(3,1,4,true); break;
                }
            }
            break;
        }
        case WidgetHint::StackWave: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int amp = h / 2 - 3;
            auto shapeAt = [&](double t) -> double {
                const double saw = 2.0 * t - 1.0;
                const double sqr = (t < 0.5) ? 1.0 : -1.0;
                const double tri = (t < 0.5) ? (4.0 * t - 1.0) : (3.0 - 4.0 * t);
                if (v < 0.5) return saw * (1.0 - v * 2.0) + sqr * (v * 2.0);
                return sqr * (1.0 - (v - 0.5) * 2.0) + tri * ((v - 0.5) * 2.0);
            };
            auto drawCycle = [&](int off, bool stipple) {
                int prevY = cy - static_cast<int>(shapeAt(0.0) * amp);
                for (int i = 0; i < n; i += (stipple ? 2 : 1)) {
                    const double t = static_cast<double>(i) / n * 2.0;
                    const int xx = x + 1 + i;
                    if (xx + off >= x + w - 1) break;
                    const int py = cy - static_cast<int>(shapeAt(t - std::floor(t)) * amp);
                    if (stipple) px(xx + off, py);
                    else {
                        px(xx, py);
                        if (std::abs(py - prevY) > 2) vline(xx, std::min(py, prevY), std::abs(py - prevY));
                    }
                    prevY = py;
                }
            };
            drawCycle(0, false);
            for (int c = 1; c <= 3; ++c) drawCycle(c * 2, true);
            break;
        }
        case WidgetHint::Comp: {
            rect(x, y, w, h);
            const int n = w - 2;
            for (int i = 0; i < n; ++i) {
                const double in = static_cast<double>(i) / (n - 1);
                const double thr = 0.2 + v * 0.6;
                double out;
                if (in <= thr) out = in;
                else out = thr + (in - thr) * 0.3;
                const int py = y + h - 2 - static_cast<int>(out * (h - 3));
                px(x + 1 + i, py);
                for (int yy = py; yy < y + h - 1; ++yy)
                    if (((x + 1 + i) & 1) == 0 && (yy & 1) == 0) px(x + 1 + i, yy);
            }
            break;
        }
        case WidgetHint::Envelope: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int atk = static_cast<int>(n * 0.2);
            const int dec = static_cast<int>(n * 0.3);
            for (int i = 0; i < n; ++i) {
                double e;
                if (i < atk) e = static_cast<double>(i) / atk;
                else if (i < atk + dec) e = 1.0 - (1.0 - v) * (i - atk) / dec;
                else e = v;
                const int py = y + h - 2 - static_cast<int>(e * (h - 3));
                px(x + 1 + i, py);
                for (int yy = py; yy < y + h - 1; ++yy)
                    if (((x + 1 + i) & 1) == 0 && (yy & 1) == 0) px(x + 1 + i, yy);
            }
            break;
        }
        case WidgetHint::Drive: {
            rect(x, y, w, h);
            const int n = w - 2;
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n * 2.0 - 1.0;
                const double drive = 1.0 + v * 6.0;
                double s = std::tanh(t * drive);
                const int py = cy - static_cast<int>(s * (h / 2 - 2));
                px(x + 1 + i, py);
            }
            break;
        }
        case WidgetHint::Bipolar: {
            rect(x, y, w, h);
            const int mid = y + h / 2;
            hline(x + 1, mid, w - 2);
            const int fill = static_cast<int>((v - 0.5) * (w - 2));
            if (fill >= 0) { hline(cx, mid - 1, fill); hline(cx, mid + 1, fill); }
            else { hline(cx + fill, mid - 1, -fill); hline(cx + fill, mid + 1, -fill); }
            px(cx, y + 1); px(cx, y + h - 2);
            break;
        }
        case WidgetHint::Level:
        default: {
            rect(x, y, w, h);
            const int segs = 8;
            const int segH = (h - 2) / segs;
            const int lit = static_cast<int>(v * segs);
            for (int s = 0; s < segs; ++s) {
                if (s < lit) {
                    const int yy = y + h - 2 - (s + 1) * segH;
                    hline(x + 1, yy, w - 2);
                }
            }
            break;
        }
    }
    (void)paramIndex;
}

void ExpanderEditor::drawPdCurve(int x, int y, int w, int h, int type, double amount) {
    rect(x, y, w, h);
    const int n = w - 2;
    const int midY = y + h / 2;
    const double amp = h * 0.42;
    int prevY = midY - static_cast<int>(pdCurveSample(type, 0.0, amount) * amp);
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / n * 2.0;
        const int xx = x + 1 + i;
        const int py = midY - static_cast<int>(pdCurveSample(type, t, amount) * amp);
        px(xx, py);
        if (std::abs(py - prevY) > 1) vline(xx, std::min(py, prevY), std::abs(py - prevY));
        prevY = py;
    }
}

void ExpanderEditor::drawChoiceLabel(int x, int y, int w, int h, const juce::String& label) {
    rect(x, y, w, h);
    const int tw = label.length() * 6 - 1;
    int tx = x + (w - tw) / 2;
    tx = std::max(x + 3, std::min(tx, x + w - tw - 3));
    const int ty = y + (h - 8) / 2;
    text(tx, ty, label);
    const int bx = x + w - 8, by = y + h - 6;
    hline(bx, by, 5); hline(bx + 1, by + 1, 3); px(bx + 2, by + 2);
}

void ExpanderEditor::drawLfoWave(int x, int y, int w, int h, int wave, double phaseNorm) {
    rect(x, y, w, h);
    const int n = w - 2;
    const int amp = h / 2 - 3;
    auto val = [](double t, int wv) -> double {
        t = t - std::floor(t);
        switch (wv) {
            case 1: return std::sin(6.283185307179586 * t);
            case 2: return t < 0.5 ? 1.0 : -1.0;
            case 3: return 1.0 - 2.0 * t;
            case 4: return 2.0 * t - 1.0;
            case 5: { const double e = (std::exp(4.0 * t) - 1.0) / (std::exp(4.0) - 1.0); return e * 2.0 - 1.0; }
            case 6: { static const double r[8] = {0.2, -0.5, 0.7, -0.2, 0.5, -0.8, 0.3, 0.0}; return r[static_cast<int>(t * 8.0) & 7]; }
            default: {
                double p = t;
                if (p < 0.25) return p * 4.0;
                if (p < 0.75) return 2.0 - p * 4.0;
                return p * 4.0 - 4.0;
            }
        }
    };
    int prevY = y + h / 2;
    const double cycles = (wave == 6) ? 4.0 : 2.0;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / n * cycles + phaseNorm;
        const int py = y + h / 2 - static_cast<int>(val(t, wave) * amp);
        px(x + 1 + i, py);
        if (std::abs(py - prevY) > 2) vline(x + 1 + i, std::min(py, prevY), std::abs(py - prevY));
        prevY = py;
    }
}

void ExpanderEditor::drawCcFlash(float flash, int x, int y) {
    if (flash <= 0.04f) return;
    hline(x - 2, y + 10, 4);       vline(x - 2, y + 10, 4);
    hline(x + 106, y + 10, 4);     vline(x + 109, y + 10, 4);
    hline(x - 2, y + 73, 4);       vline(x - 2, y + 70, 4);
    hline(x + 106, y + 73, 4);     vline(x + 109, y + 70, 4);
}

void ExpanderEditor::drawCcFlashStrata(float flash, int cx, int cy) {
    if (flash <= 0.04f) return;
    hline(cx - 2, cy + 8, 4);      vline(cx - 2, cy + 8, 4);
    hline(cx + 108, cy + 8, 4);    vline(cx + 111, cy + 8, 4);
    hline(cx - 2, cy + 43, 4);     vline(cx - 2, cy + 40, 4);
    hline(cx + 108, cy + 43, 4);   vline(cx + 111, cy + 40, 4);
}

void ExpanderEditor::present(juce::Graphics& g) {
    const int w = getWidth();
    const int h = getHeight();
    destW_ = std::min(w, h * kVW / kVH);
    destH_ = destW_ * kVH / kVW;
    ox_ = (w - destW_) / 2;
    oy_ = (h - destH_) / 2;

    juce::Image::BitmapData data(img_, juce::Image::BitmapData::writeOnly);
    static const juce::uint8 kPal[16][6] = {
        {7,13,23, 216,243,255},
        {18,11,4, 255,184,77},
        {8,20,14, 158,255,200},
        {31,36,23, 139,149,109},
        {18,2,4, 255,51,77},
        {11,11,14, 255,230,0},
        {18,8,30, 226,182,255},
        {26,32,44, 136,192,208},
        {0,43,54, 147,161,161},
        {29,32,33, 235,219,178},
        {20,0,22, 255,69,168},
        {2,18,26, 69,255,214},
        {27,21,16, 230,211,184},
        {239,236,226, 26,25,22},
        {0,0,0, 255,255,255},
        {10,14,20, 115,208,255},
    };
    int pal = session_.palette;
    if (pal < 0 || pal > 16) pal = 0;
    if (pal == 16) {
        juce::Colour cb = juce::Colour::fromString(juce::String(session_.customBg));
        juce::Colour cf = juce::Colour::fromString(juce::String(session_.customFg));
        auto luma=[&](juce::Colour c){ return 0.299f*c.getRed()+0.587f*c.getGreen()+0.114f*c.getBlue(); };
        if (cb == cf || std::fabs(luma(cb)-luma(cf)) < 24.0f) {
            session_.palette = 0; pal = 0;
            session_.customBg = "#0A0E14"; session_.customFg = "#73D0FF";
        }
    }
    if (pal > 15) pal = 15;
    juce::uint8 bgc[3] = {kPal[pal][0], kPal[pal][1], kPal[pal][2]};
    juce::uint8 fgc[3] = {kPal[pal][3], kPal[pal][4], kPal[pal][5]};
    if (session_.palette == 16) {
        juce::Colour cb = juce::Colour::fromString(juce::String(session_.customBg));
        juce::Colour cf = juce::Colour::fromString(juce::String(session_.customFg));
        bgc[0] = static_cast<juce::uint8>(cb.getRed()); bgc[1] = static_cast<juce::uint8>(cb.getGreen()); bgc[2] = static_cast<juce::uint8>(cb.getBlue());
        fgc[0] = static_cast<juce::uint8>(cf.getRed()); fgc[1] = static_cast<juce::uint8>(cf.getGreen()); fgc[2] = static_cast<juce::uint8>(cf.getBlue());
    }
    for (int y = 0; y < kVH; ++y) {
        juce::uint8* line = data.getLinePointer(y);
        for (int x = 0; x < kVW; ++x) {
            const juce::uint8* c = fb_[static_cast<size_t>(y) * kVW + x] ? fgc : bgc;
            line[x * data.pixelStride] = c[0];
            line[x * data.pixelStride + 1] = c[1];
            line[x * data.pixelStride + 2] = c[2];
        }
    }
    g.setColour(juce::Colours::black);
    g.fillRect(ox_, oy_, destW_, destH_);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(img_, ox_, oy_, destW_, destH_, 0, 0, kVW, kVH);
}

void ExpanderEditor::paint(juce::Graphics& g) {
    clear();
    hits_.clear();
    const DeviceProfile& prof = session_.profile;
    const Module* mod = engine_.module(selectedChannel_);

    hline(0, 18, kVW);
    text(3, 3, prof.label());
    addHit(0, 0, 60, 16, H_DEVICE, 0);
    text(66, 3, audio_.active() ? "OW OK" : "OW--");
    const unsigned int nn = engine_.noteOnCount();
    const unsigned int cc = engine_.ccCount();
    if (nn != lastNoteOn_) { noteFlash_ = 1.0f; lastNoteOn_ = nn; }
    if (cc != lastCc_) lastCc_ = cc;
    text(114, 3, noteFlash_ > 0.4f ? "NOTE!" : "MIDI");
    text(158, 3, "CH" + juce::String(selectedChannel_ + 1)); addHit(156, 0, 40, 16, H_CH, 0);
    const char* mid = mod != nullptr ? mod->id() : "NONE";
    text(200, 3, "[" + juce::String(mid) + "]"); addHit(198, 0, 105, 16, H_MODULE, 0);
    text(308, 3, "PRS"); addHit(306, 0, 36, 16, H_PRS, 0);
    text(348, 3, "I/O"); addHit(346, 0, 36, 16, H_IO, 0);
    text(388, 3, (session_.ccBank == 0 ? "16 " : "70 ") +
                 juce::String(ccFocusScreen_ ? "SCR" : "SYN") +
                 (engine_.lfoCcLock() ? " LK" : ""));
    addHit(388, 0, 88, 16, H_OPT, -1);

    const char* tabs[6] = {"TRACKS", "SYNTH", "ARP", "LFO", "FX", "SEQ"};
    const int txs[6] = {3, 53, 95, 127, 159, 191};
    const int tws[6] = {48, 40, 30, 30, 30, 34};
    for (int i = 0; i < 6; ++i) {
        if (i == tab_ && !perfMode_) rect(txs[i], 19, tws[i], 17);
        else hline(txs[i], 35, tws[i]);
        text(txs[i] + 3, 24, tabs[i]);
        addHit(txs[i], 19, tws[i], 17, H_TAB, i);
    }
    text(344, 24, "PAL"); addHit(344, 19, 30, 17, H_PAL, 0);
    text(378, 24, "MAP"); addHit(378, 19, 30, 17, H_MAP, 0);
    if (projectBrowser_) rect(238, 19, 36, 17); else hline(238, 35, 36);
    text(245, 24, "PRJ"); addHit(238, 19, 36, 17, H_PRJ, 0);
    if (perfMode_) rect(278, 19, 44, 17); else hline(278, 35, 44);
    text(283, 24, "PERF"); addHit(278, 19, 44, 17, H_PERF, 0);
    text(412, 24, "OPT"); addHit(412, 19, 36, 17, H_OPT, -1);
    text(452, 24, "?");   addHit(452, 19, 18, 17, H_HELP, 0);
    hline(0, 37, kVW);

    const int bodyY = 40;
    auto slotHasLfo = [&](int ch, int slot) -> bool {
        for (int li = 0; li < 3; ++li) {
            const int dest = engine_.lfoTargetDest(ch, li);
            if ((dest == slot + 1 || dest == 17 + slot) && std::fabs(engine_.lfoDepth(ch, li)) > 0.001f) return true;
        }
        return false;
    };
    auto lfoBadge = [&](int ch, int slot) -> juce::String {
        const bool dep = std::fabs(engine_.lfoDepth(ch, 0)) > 0.001f || std::fabs(engine_.lfoDepth(ch, 1)) > 0.001f || std::fabs(engine_.lfoDepth(ch, 2)) > 0.001f;
        if (!dep) return juce::String();
        const int d0 = engine_.lfoTargetDest(ch, 0);
        const int d1 = engine_.lfoTargetDest(ch, 1);
        const int d2 = engine_.lfoTargetDest(ch, 2);
        juce::String s;
        if (d0 == slot + 1 || d0 == 17 + slot) s += engine_.lfoCcLock() ? "L1*" : "L1";
        if (d1 == slot + 1 || d1 == 17 + slot) s += engine_.lfoCcLock() ? "L2*" : "L2";
        if (d2 == slot + 1 || d2 == 17 + slot) s += engine_.lfoCcLock() ? "L3*" : "L3";
        return s;
    };
    if (perfMode_) {
        drawPerformanceView();
    } else if (tab_ == 5) {
        drawSequencerView();
    } else if (tab_ == 0) {
        const int cols = 4;
        const int tw = 114, th = 60, gx = 6, gy = bodyY;
        const int n = prof.activeChannels;
        for (int i = 0; i < n; ++i) {
            const int col = i % cols, row = i / cols;
            const int x = gx + col * (tw + 3);
            const int y = gy + row * (th + 3);
            chamfer(x, y, tw, th);
            if (i == tracksFocus_) rect(x + 1, y + 1, tw - 2, th - 2);
            const Module* tm = engine_.module(i);
            text(x + 3, y + 3, "CH" + juce::String(i + 1));
            text(x + 3, y + 15, tm ? tm->id() : "NONE");
            text(x + 3, y + 27, "RX:" + juce::String(i + 1));
            const uint32_t nc = engine_.channelNoteCount(i);
            if (nc != lastChNote_[i]) { lastChNote_[i] = nc; chNoteFlash_[i] = 1.0f; }
            if (chNoteFlash_[i] > 0.4f) text(x + 48, y + 3, "NOTE");
            bar(x + 3, y + 42, tw - 6, 10, engine_.trackPeak(i));
            addHit(x, y, tw, th, H_TRACKSELECT, i);
            {
                const int mx = x + tw - 35, sx = x + tw - 18;
                chamfer(mx, y + 3, 15, 11);
                if (engine_.trackUserMute(i)) { for (int yy = y + 4; yy < y + 13; ++yy) hline(mx + 1, yy, 13); textInv(mx + 4, y + 4, "M"); } else text(mx + 4, y + 4, "M");
                addHit(mx, y + 3, 15, 11, H_TRK_MUTE, i);
                chamfer(sx, y + 3, 15, 11);
                if (engine_.trackUserSolo(i)) { for (int yy = y + 4; yy < y + 13; ++yy) hline(sx + 1, yy, 13); textInv(sx + 4, y + 4, "S"); } else text(sx + 4, y + 4, "S");
                addHit(sx, y + 3, 15, 11, H_TRK_SOLO, i);
            }
        }
    } else if (tab_ == 1) {
        const int mSlot = (mod != nullptr) ? mod->machineChoiceParamIndex() : -1;
        const int mChoice = currentMachineChoice();
        const bool strataPageA = (page_ == 0 && mod != nullptr && std::string(mod->id()) == "strata");
        if (strataPageA) {
            for (int i = 0; i < 8; ++i) {
                const int col = i % 2, row = i / 2;
                const int cx = 6 + col * 116;
                const int cy = bodyY + row * 66;
                const int idx = i;
                const ParamSpec* ps = (mod != nullptr && idx < mod->numParams()) ? &mod->params()[idx] : nullptr;
                float v = 0.0f;
                if (mod != nullptr) {
                    v = engine_.paramMirror(selectedChannel_, idx);
                    if (v < 0.0f) v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(idx)]);
                }
                const char* nm = ps ? ps->name : "----";
                text(cx, cy, nm);
                juce::String ro = ps ? valueReadout(*ps, v) : juce::String("--");
                text(cx + 70, cy, ro);
                if (i == 0) {
                    std::string bankName = "ANALOG";
                    const auto* mod = engine_.module(selectedChannel_);
                    int bankCount = mod ? mod->dynamicChoiceCount(0) : 8;
                    if (bankCount < 1) bankCount = 8;
                    float v = 0.0f;
                    if (mod != nullptr) {
                        v = engine_.paramMirror(selectedChannel_, 0);
                        if (v < 0.0f) v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][0]);
                    }
                    int bankIdx = std::clamp(int(std::lround(v * float(bankCount - 1))), 0, bankCount - 1);
                    if (mod) {
                        const char* lbl = mod->dynamicChoiceLabel(0, bankIdx);
                        if (lbl) bankName = lbl;
                    }
                    drawChoiceLabel(cx, cy + 10, 110, 32, bankName.c_str());
                } else {
                    rect(cx, cy + 10, 110, 32);
                    bool unipolar = (i==1||i==3||i==4||i==5);
                    if (unipolar) {
                        int fill = (int)(v * 106);
                        for (int yy = cy+12; yy < cy+40; ++yy)
                            for (int xx = cx+2; xx < cx+2+fill; ++xx)
                                if (xx>=0&&yy>=0&&xx<kVW&&yy<kVH) fb_[(size_t)yy*kVW+xx] = true;
                    } else {
                        int center = cx + 55;
                        vline(center, cy+12, 28);
                        int barW = int(std::lround((v - 0.5f) * 2.0f * float(110/2 - 3)));
                        if (barW > 0) for (int yy = cy+12; yy < cy+40; ++yy) for (int xx = center; xx < center+barW; ++xx) if (xx>=0&&yy>=0&&xx<kVW&&yy<kVH) fb_[(size_t)yy*kVW+xx]=true;
                        if (barW < 0) for (int yy = cy+12; yy < cy+40; ++yy) for (int xx = center+barW; xx < center; ++xx) if (xx>=0&&yy>=0&&xx<kVW&&yy<kVH) fb_[(size_t)yy*kVW+xx]=true;
                    }
                }
                text(cx, cy + 45, "CC" + juce::String(ccForSlot(session_.ccBank, idx)));
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(cx + 49, cy + 55, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = cy + 55; yy < cy + 59; ++yy) hline(cx + 49, yy, 12);
                    px(cx + 46, cy + 55); px(cx + 45, cy + 56); px(cx + 46, cy + 57);
                    px(cx + 63, cy + 55); px(cx + 64, cy + 56); px(cx + 63, cy + 57);
                }
                drawCcFlashStrata(ccFlashSynth_[idx], cx, cy);
                addHit(cx, cy + 10, 110, 32, H_PARAM, idx);
            }
            rect(6, 322, 84, 14);
            text(10, 325, "[USER...]");
            addHit(6, 322, 84, 14, H_STRATA_USER_OPEN, 0);
        } else if (page_ != 2) {
        for (int i = 0; i < 8; ++i) {
            const int col = i % 4, row = i / 4;
            const int x = 6 + col * 118;
            const int y = bodyY + row * 126;
            const int idx = page_ * 8 + i;
            const ParamSpec* ps = (mod != nullptr && idx < mod->numParams()) ? &mod->params()[idx] : nullptr;
            const bool md = (mSlot >= 0);
            if (md && !mod->isParamSlotActive(idx, mChoice)) {
                rect(x, y + 12, 108, 60);
                continue;
            }
            const char* nm = md ? mod->dynamicParamName(idx, mChoice)
                                : (ps ? ps->name : "----");
            text(x, y, nm);
            float v = 0.0f;
            if (mod != nullptr) {
                v = engine_.paramMirror(selectedChannel_, idx);
                if (v < 0.0f)
                    v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(idx)]);
            }
            if (ps && ps->hint == WidgetHint::PdCurve) {
                float am = engine_.paramMirror(selectedChannel_, 0);
                if (am < 0.0f) am = 0.5f;
                drawPdCurve(x, y + 12, 108, 60, choiceIndex(ps->numChoices, v), am);
            }
            else if (ps && ps->hint == WidgetHint::Choice)
                drawChoiceLabel(x, y + 12, 108, 60, choiceLabel(*ps, v));
            else
                drawWidget(ps ? ps->hint : WidgetHint::Dial, x, y + 12, 108, 60, v, idx);
            if (mod != nullptr && slotHasLfo(selectedChannel_, idx)) {
                const float mv = engine_.modulatedParamMirror(selectedChannel_, idx);
                if (mv >= 0.0f && std::fabs(mv - v) > 0.003f) {
                    const int bx0 = x + 2 + static_cast<int>(std::clamp(v, 0.0f, 1.0f) * 104.0f);
                    const int mx0 = x + 2 + static_cast<int>(std::clamp(mv, 0.0f, 1.0f) * 104.0f);
                    vline(bx0, y + 72, 5);
                    for (int yy = y + 73; yy <= y + 75; ++yy)
                        hline(std::min(bx0, mx0), yy, std::max(1, std::abs(mx0 - bx0) + 1));
                    vline(mx0, y + 72, 5);
                }
            }
            const juce::String ro = (md && idx >= 8) ? (juce::String(static_cast<int>(std::lround(v * 127.0f))))
                                                     : (ps ? valueReadout(*ps, v) : juce::String("--"));
            text(x, y + 78, ro);
            text(x + 66, y + 78, "CC" + juce::String(ccForSlot(session_.ccBank, idx)));
            const juce::String sbd = lfoBadge(selectedChannel_, idx);
            if (sbd.isNotEmpty()) text(x + 90, y + 78, sbd);
            if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
            if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
            }
            drawCcFlash(ccFlashSynth_[idx], x, y);
            addHit(x, y + 12, 108, 60, H_PARAM, idx);
        }
} else {
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                if (mod == nullptr || i >= mod->numConfigParams()) {
                    rect(x, y + 12, 108, 60);
                    continue;
                }
                const ParamSpec& ps = mod->configParams()[static_cast<size_t>(i)];
                const int idx = i;
                float v = engine_.configMirror(selectedChannel_, idx);
                if (v < 0.0f) v = static_cast<float>(session_.channelConfigParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(idx)]);
                if (v < 0.0f) v = 0.5f;
                text(x, y, ps.name);
                if (ps.hint == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, choiceLabel(ps, v));
                else drawWidget(ps.hint, x, y + 12, 108, 60, v, idx);
                const juce::String ro = valueReadout(ps, v);
                text(x, y + 78, ro);
                text(x + 66, y + 78, "CFG");
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                addHit(x, y + 12, 108, 60, H_CFG, idx);
            }
        }
        if (strataPageA) {
            const int vx0=242, vy0=40, vw=232, vh=256;
            rect(vx0, vy0, vw, vh);
            float bankF = engine_.paramMirror(selectedChannel_, 0); if (bankF<0) bankF=0;
            float pos = engine_.modulatedParamMirror(selectedChannel_, 1); if (pos<0) pos = engine_.paramMirror(selectedChannel_, 1); if (pos<0) pos=0.25f;
            float warp = engine_.modulatedParamMirror(selectedChannel_, 2); if (warp<0) warp = engine_.paramMirror(selectedChannel_, 2); if (warp<0) warp=0; warp = warp*2.0f-1.0f;
            float fold = engine_.modulatedParamMirror(selectedChannel_, 3); if (fold<0) fold = engine_.paramMirror(selectedChannel_, 3); if (fold<0) fold=0;
            const auto* strataMod = dynamic_cast<const StrataModule*>(mod);
            auto lib = strataMod ? strataMod->library() : nullptr;
            int bankCount = lib ? (int)lib->banks.size() : 8;
            if (bankCount < 1) bankCount = 8;
            int bankIdx = std::clamp((int)std::lround(bankF * (float)(bankCount - 1)), 0, bankCount - 1);
            float peak = std::clamp(engine_.channelPeak(selectedChannel_), 0.0f, 1.0f);
            if (peak > strataAudioEnv_) strataAudioEnv_ = peak; else strataAudioEnv_ *= 0.80f;
            int activeSlice = std::clamp((int)std::lround(pos * 17.0f), 0, 17);
            int waveW = 194;
            std::array<int, 232> horizon;
            horizon.fill(vy0+vh-2);
            for (int s=0; s<18; ++s) {
                float t = (float)s / 17.0f;
                int x0 = 250 + (int)(t*24);
                int baseY = 274 - (int)(t*200);
                float amp = (11.0f + strataAudioEnv_ * 14.0f) * (1.0f - 0.2f*t);
                if (s == activeSlice) amp *= 1.15f;
                int prevY = -1;
                bool firstPt = true;
                for (int dx=0; dx<waveW; ++dx) {
                    float phase = (float)dx / (float)std::max(1, waveW-1);
                    if (warp != 0) {
                        if (warp > 0) phase = std::pow(phase, 1.0f + warp*2.0f);
                        else phase = 1.0f - std::pow(1.0f - phase, 1.0f - warp*2.0f);
                    }
                    phase = std::clamp(phase, 0.0f, 1.0f);
                    float sPos = phase * 255.0f;
                    float raw = 0.0f;
                    if (lib && bankIdx >= 0 && bankIdx < (int)lib->banks.size()) {
                        const auto& bank = lib->banks[bankIdx];
                        float fPos = t * (float)(strata::WavetableBank::kFrames - 1);
                        int f0 = (int)fPos; int f1 = std::min(strata::WavetableBank::kFrames-1, f0+1); float fFrac = fPos - (float)f0;
                        int i0 = (int)sPos; int i1 = (i0+1)&255; float frac = sPos - (float)i0;
                        float s0a = (1.0f-frac)*bank.data[f0][i0] + frac*bank.data[f0][i1];
                        float s1a = (1.0f-frac)*bank.data[f1][i0] + frac*bank.data[f1][i1];
                        raw = (1.0f-fFrac)*s0a + fFrac*s1a;
                        if (fold > 0.001f) raw = std::sin(raw * (1.0f + fold*3.5f));
                    } else {
                        raw = sinf((sPos)/255.0f * 6.2831853f * (1.0f + bankIdx*0.5f));
                        if (fold > 0.001f) raw = std::sin(raw * (1.0f + fold*3.5f));
                    }
                    int y = (int)(baseY - raw * amp);
                    y = std::clamp(y, vy0+2, vy0+vh-3);
                    int x = x0 + dx;
                    if (x < vx0+2 || x >= vx0+vw-2) { prevY = y; firstPt = false; continue; }
                    int& hz = horizon[x - (vx0+2)];
                    if (y < hz) {
                        if (!firstPt && prevY >= 0) {
                            int a=std::min(prevY,y), b=std::max(prevY,y);
                            for (int yy=a; yy<=b; ++yy) if (yy<hz && x>=0 && yy>=0 && x<kVW && yy<kVH) fb_[(size_t)yy*kVW+x]=true;
                        }
                        if (x>=0 && y>=0 && x<kVW && y<kVH) fb_[(size_t)y*kVW+x]=true;
                        hz = y;
                    }
                    prevY = y; firstPt = false;
                }
                if (s == activeSlice) {
                    int ax = x0 - 8, ay = baseY;
                    if (ax>=0 && ay>=0 && ax<kVW && ay<kVH) fb_[(size_t)ay*kVW+ax] = true;
                    if (ax+1>=0 && ay-1>=0 && ax+1<kVW && ay-1<kVH) fb_[(size_t)(ay-1)*kVW+(ax+1)] = true;
                    if (ax+1>=0 && ay+1>=0 && ax+1<kVW && ay+1<kVH) fb_[(size_t)(ay+1)*kVW+(ax+1)] = true;
                }
            }
            text(vx0+4, vy0+4, "STRATA");
            addHit(vx0, vy0, vw, vh, H_STRATA_3D, 0);
        }
        const int pc = pageCount();
        for (int p = 0; p < pc; ++p) {
            const int px0 = 222 + p * 18;
            const int py0 = 322;
            const char* lbl = (p == 0) ? "A" : (p == 1) ? "B" : "C";
            if (p == page_) { rect(px0, py0, 14, 14); text(px0 + 4, py0 + 3, lbl); }
            else rect(px0 + 1, py0 + 1, 11, 11);
            addHit(px0, py0, 15, 15, H_PAGE, p);
        }
    } else if (tab_ == 2) {
        if (mod == nullptr || !mod->supportsArp()) {
            text(60, 140, "ARP N/A FOR THIS MODULE");
        } else {
            static const char* arpNames[8] = {"ARP", "MODE", "RATE", "OCT", "GATE", "SWING", "VEL", "BPM"};
            static const char* arpChoices0[3] = {"OFF", "ON", "HOLD"};
            static const char* arpChoices1[6] = {"UP", "DOWN", "UP-DN", "DN-UP", "RAND", "ORDER"};
            static const char* arpChoices2[8] = {"1/1", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
            static const char* arpChoices3[4] = {"1", "2", "3", "4"};
            static const char* arpChoices6[3] = {"KEY", "FIX", "ACC"};
            const double arpDef[8] = {0.0, 0.0, 0.25, 0.0, 0.444, 0.0, 0.0, 0.4};
            auto arpChoice = [&](int i, float v) -> juce::String {
                const int idx = std::clamp(static_cast<int>(v * (i == 1 ? 6 : i == 2 ? 8 : i == 3 ? 4 : 3)), 0, 99);
                switch (i) {
                    case 0: return arpChoices0[std::min(2, idx)];
                    case 1: return arpChoices1[std::min(5, idx)];
                    case 2: return arpChoices2[std::min(7, idx)];
                    case 3: return arpChoices3[std::min(3, idx)];
                    case 6: return arpChoices6[std::min(2, idx)];
                    default: return juce::String();
                }
            };
            const bool clkActive = g_midiClock.isActiveNow();
            const double clkBpm = g_midiClock.bpm.load(std::memory_order_relaxed);
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                float v = engine_.arpMirror(selectedChannel_, i);
                if (v < 0.0f) v = static_cast<float>(arpDef[i]);
                juce::String readout;
                WidgetHint hw = WidgetHint::Dial;
                switch (i) {
                    case 0: case 1: case 2: case 3: case 6: hw = WidgetHint::Choice; readout = arpChoice(i, v); break;
                    case 4: readout = juce::String(0.10 + v * 0.90, 2); break;
                    case 5: readout = juce::String(0.50 + v * 0.25, 2); break;
                    default: {
                        const double intBpm = 40.0 + v * 200.0;
                        readout = (clkActive && clkBpm > 1.0) ? ("CLK " + juce::String(clkBpm, 0)) : ("INT " + juce::String(intBpm, 0));
                        break;
                    }
                }
                text(x, y, arpNames[i]);
                if (hw == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, readout);
                else drawWidget(hw, x, y + 12, 108, 60, v, i);
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashArp_[i], x, y);
                addHit(x, y + 12, 108, 60, H_PARAM, i);
            }
        }
    } else if (tab_ == 3) {
        static const char* lfoNames[8] = {"DEST", "WAVE", "SPD", "MULT", "FADE", "PHASE", "MODE", "DEPTH"};
        static const char* multCh[8] = {"FREE", "x0.25", "x0.5", "x1", "x2", "x4", "x8", "x16"};
        static const char* modeCh[4] = {"FREE", "TRIG", "HOLD", "ONE"};
        static const char* waveCh[7] = {"TRI", "SIN", "SQR", "SAW", "RMP", "EXP", "RND"};
        static const char* tnames[8] = {"GAIN", "LOW", "MID", "HIGH", "DRIVE", "DLY", "REV", "PAN"};
        const int base = lfoPage_ * 8;
        auto destName = [&](int d) -> juce::String {
            if (d <= 0) return "OFF";
            if (d <= 16) {
                const Module* m = engine_.module(selectedChannel_);
                const int s = d - 1;
                const char* nm = (m && s < m->numParams()) ? m->params()[s].name : "?";
                return juce::String("S:") + nm;
            }
            return juce::String("T:") + tnames[d - 17];
        };
        for (int i = 0; i < 8; ++i) {
            const int col = i % 4, row = i / 4;
            const int x = 6 + col * 118;
            const int y = bodyY + row * 126;
            text(x, y, lfoNames[i]);
            float v = engine_.lfoMirror(selectedChannel_, base + i);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(base + i)]);
            juce::String readout;
            if (i == 0) {
                const int di = engine_.lfoTargetDest(selectedChannel_, lfoPage_);
                const juce::String dn = destName(di);
                rect(x, y + 12, 108, 60);
                text(x + (108 - dn.length() * 6) / 2, y + 12 + 22, dn);
                hline(x + 1, y + 12 + 50, 106);
                hline(x + 1, y + 12 + 51, static_cast<int>(106.0 * (di / 24.0)));
                const int bx = x + 108 - 8, by = y + 12 + 60 - 6;
                hline(bx, by, 5); hline(bx + 1, by + 1, 3); px(bx + 2, by + 2);
                readout = dn;
            } else if (i == 1) {
                const int wi = std::min(6, static_cast<int>(v * 7.0));
                double phaseNorm = 0.0;
                float pv = engine_.lfoMirror(selectedChannel_, base + 5);
                if (pv < 0.0f) pv = static_cast<float>(session_.channelLfo[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(base + 5)]);
                phaseNorm = pv;
                drawLfoWave(x, y + 12, 108, 60, wi, phaseNorm);
                readout = waveCh[wi];
            } else if (i == 3) {
                rect(x, y + 12, 108, 60);
                const int mi = std::min(7, static_cast<int>(v * 8.0));
                for (int k = 0; k < 8; ++k) {
                    const int sx = x + 2 + k * 13;
                    rect(sx, y + 12 + 48, 11, 6);
                    if (k == mi) for (int yy = 1; yy < 5; ++yy) hline(sx, y + 12 + 48 + yy, 11);
                }
                const juce::String ml = multCh[mi];
                text(x + (108 - ml.length() * 6) / 2, y + 12 + 20, ml);
                readout = ml;
            } else if (i == 6) {
                drawWidget(WidgetHint::Choice, x, y + 12, 108, 60, v, i);
                readout = modeCh[std::min(3, static_cast<int>(v * 4.0))];
            } else {
                const WidgetHint hw = (i == 4 || i == 7) ? WidgetHint::Bipolar : WidgetHint::Dial;
                drawWidget(hw, x, y + 12, 108, 60, v, i);
                if (i == 2) readout = juce::String(v, 2);
                else if (i == 4) readout = juce::String((v - 0.5) * 2.0, 2);
                else if (i == 5) readout = juce::String(v * 360.0, 0);
                else { const int pct = static_cast<int>(std::lround((v - 0.5) * 200.0)); readout = (pct > 0 ? "+" + juce::String(pct) : juce::String(pct)) + "%"; }
            }
            text(x, y + 78, readout);
            if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
            if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
            }
            drawCcFlash(ccFlashLfo_[base + i], x, y);
            addHit(x, y + 12, 108, 60, H_LFO, base + i);
        }
        for (int p = 0; p < 3; ++p) {
            const int pipx = 222 + p * 18;
            const int py0 = 322;
            if (p == lfoPage_) { rect(pipx, py0, 14, 14); text(pipx + 4, py0 + 3, juce::String(p + 1)); }
            else rect(pipx + 1, py0 + 1, 11, 11);
            addHit(pipx, py0, 15, 15, H_PAGE, p);
        }
    } else if (tab_ == 4) {
        const char* subNames[4] = {"1:STRIP", "2:INSERT", "3:SEND", "4:COMP"};
        const int subX[4] = {6, 126, 246, 366};
        const int subW = 108;
        for (int p = 0; p < 4; ++p) {
            if (p == fxPage_) {
                for (int yy = 303; yy < 317; ++yy) hline(subX[p], yy, subW);
                textInv(subX[p] + 4, 306, subNames[p]);
            } else {
                rect(subX[p], 303, subW, 14);
                text(subX[p] + 4, 306, subNames[p]);
            }
            addHit(subX[p], 303, subW, 14, H_FX_PAGE, p);
        }

        auto fillBox = [&](int x, int y, int w, int h) {
            for (int yy = y; yy < y + h; ++yy)
                for (int xx = x; xx < x + w; ++xx)
                    if (xx >= 0 && xx < kVW && yy >= 0 && yy < kVH)
                        fb_[static_cast<size_t>(yy) * kVW + static_cast<size_t>(xx)] = true;
        };

        static const char* insSlotLabels[7] = {"SAT", "CRSH", "FOLD", "CHORUS", "PHASER", "FLANGE", "FILTER"};

        if (fxPage_ == 0) {
            const int insT = std::clamp(engine_.trackInsertType(selectedTrack_), 0, 6);
            const char* names[8] = {"LVL", "LOW", "MID", "HI", insSlotLabels[insT], "DLY", "REV", "PAN"};
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, names[i]);
                float v = 0.0f;
                const float mir = engine_.fxMirror(i);
                if (mir >= 0.0f) v = mir;
                else {
                    switch (i) {
                        case 0: v = session_.trackGain[static_cast<size_t>(selectedTrack_)] / 2.0f; break;
                        case 1: v = (session_.trackLow[static_cast<size_t>(selectedTrack_)] + 24.0) / 48.0; break;
                        case 2: v = (session_.trackMid[static_cast<size_t>(selectedTrack_)] + 24.0) / 48.0; break;
                        case 3: v = (session_.trackHigh[static_cast<size_t>(selectedTrack_)] + 24.0) / 48.0; break;
                        case 4: v = engine_.insertMirror(selectedTrack_, i); if (v < 0.0f) v = session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(i)]; break;
                        case 5: v = session_.trackSendDelay[static_cast<size_t>(selectedTrack_)]; break;
                        case 6: v = session_.trackSendReverb[static_cast<size_t>(selectedTrack_)]; break;
                        case 7: v = (session_.trackPan[static_cast<size_t>(selectedTrack_)] + 1.0) / 2.0; break;
                    }
                }
                drawWidget(i == 7 ? WidgetHint::Bipolar : WidgetHint::Level, x, y + 12, 108, 60, v, i);
                const double disp = (i == 7) ? session_.trackPan[static_cast<size_t>(selectedTrack_)] : v * (i == 0 ? 2.0 : 1.0);
                text(x, y + 78, juce::String(disp, 2));
                const juce::String bd = lfoBadge(selectedChannel_, i);
                if (bd.isNotEmpty()) text(x + 70, y + 78, bd);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashTrk_[i], x, y);
                addHit(x, y + 12, 108, 60, H_FX, i);
            }
            rect(6, 322, 100, 14);
            text(10, 325, juce::String("[INS:") + insSlotLabels[insT] + "]");
            addHit(6, 322, 100, 14, H_FX_INS_TYPE, 0);
            const int nTrk = std::max(1, session_.profile.activeChannels);
            rect(110, 322, 72, 14);
            text(114, 325, "[TRK:T" + juce::String(selectedTrack_ + 1) + "]");
            addHit(110, 322, 72, 14, H_FX_TRACK, (selectedTrack_ + 1) % nTrk);
            rect(186, 322, 84, 14);
            text(190, 325, "[EDIT INS ->]");
            addHit(186, 322, 84, 14, H_FX_PAGE, 1);
            const bool bypass = engine_.trackInsertBypass(selectedTrack_);
            if (bypass) { fillBox(274, 322, 56, 14); textInv(278, 325, "BYPASSED"); }
            else { rect(274, 322, 56, 14); text(278, 325, "[ACTIVE]"); }
            addHit(274, 322, 56, 14, H_FX_BYPASS, 0);
        } else if (fxPage_ == 1) {
            const int insT = std::clamp(engine_.trackInsertType(selectedTrack_), 0, 6);
            auto specs = TrackInsert::paramSpecs(insT);
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, specs[static_cast<size_t>(i)].name);
                float v = engine_.insertMirror(selectedTrack_, i);
                if (v < 0.0f) v = static_cast<float>(session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(i)]);
                if (v < 0.0f) v = 0.5f;
                WidgetHint hw = specs[static_cast<size_t>(i)].hint;
                juce::String readout;
                if (hw == WidgetHint::Choice) {
                    readout = choiceLabel(specs[static_cast<size_t>(i)], v);
                    drawChoiceLabel(x, y + 12, 108, 60, readout);
                } else {
                    drawWidget(hw, x, y + 12, 108, 60, v, i);
                    readout = valueReadout(specs[static_cast<size_t>(i)], v);
                }
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashTrk_[i], x, y);
                addHit(x, y + 12, 108, 60, H_FX, i);
            }
            rect(6, 322, 100, 14);
            text(10, 325, juce::String("[INS:") + insSlotLabels[insT] + "]");
            addHit(6, 322, 100, 14, H_FX_INS_TYPE, 0);
            const int nTrk = std::max(1, session_.profile.activeChannels);
            rect(110, 322, 72, 14);
            text(114, 325, "[TRK:T" + juce::String(selectedTrack_ + 1) + "]");
            addHit(110, 322, 72, 14, H_FX_TRACK, (selectedTrack_ + 1) % nTrk);
            const bool bypass = engine_.trackInsertBypass(selectedTrack_);
            if (bypass) { fillBox(186, 322, 56, 14); textInv(190, 325, "BYPASSED"); }
            else { rect(186, 322, 56, 14); text(190, 325, "[ACTIVE]"); }
            addHit(186, 322, 56, 14, H_FX_BYPASS, 0);
            rect(246, 322, 56, 14);
            text(250, 325, "[RST]");
            addHit(246, 322, 56, 14, H_FX_RESET, 0);
        } else if (fxPage_ == 2) {
            const char* names[8] = {"DLYTIME", "DLYFB", "DLYMIX", "REVSIZE", "REVMIX", "DLYDAMP", "REVDEC", "REVDAMP"};
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, names[i]);
                float v = 0.0f;
                const float mir = engine_.masterMirror(i);
                if (mir >= 0.0f) v = mir;
                else {
                    switch (i) {
                        case 0: v = session_.delayDivision / 2.0f; break;
                        case 1: v = session_.delayFeedback / 0.95f; break;
                        case 2: v = session_.delayMix; break;
                        case 3: v = session_.reverbSize; break;
                        case 4: v = session_.reverbMix; break;
                        case 5: v = session_.delayDamping; break;
                        case 6: v = session_.reverbDecay; break;
                        case 7: v = session_.reverbDamping; break;
                        default: v = 0.5f; break;
                    }
                }
                WidgetHint hw = WidgetHint::Level;
                juce::String readout = juce::String(v, 2);
                if (i == 0) {
                    hw = WidgetHint::Choice;
                    double dd = session_.delayDivision;
                    int di = 0; double best = 1e9;
                    for (int k = 0; k < 12; ++k) { double d = std::fabs(kDelayDivisions[k].beats - dd); if (d < best) { best = d; di = k; } }
                    readout = kDelayDivisions[di].label;
                }
                if (hw == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, readout);
                else drawWidget(hw, x, y + 12, 108, 60, v, i);
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashMaster_[i], x, y);
                addHit(x, y + 12, 108, 60, H_MASTER, i);
            }
            static const char* dlyLabels[3] = {"CLN", "TAPE", "BBD"};
            static const char* revLabels[3] = {"HALL", "SPRG", "PLAT"};
            const int dt = std::clamp(engine_.delayType(), 0, 2);
            const int rt = std::clamp(engine_.reverbType(), 0, 2);
            rect(6, 322, 92, 14);
            text(10, 325, juce::String("[DLY:") + dlyLabels[dt] + "]");
            addHit(6, 322, 92, 14, H_DLYTYPE, 0);
            rect(102, 322, 92, 14);
            text(106, 325, juce::String("[REV:") + revLabels[rt] + "]");
            addHit(102, 322, 92, 14, H_REVTYPE, 0);
            rect(198, 322, 64, 14);
            text(202, 325, session_.delayPingPong ? "DLY:PP" : "DLY:ST");
            addHit(198, 322, 64, 14, H_PP, 0);
            const int ch = selectedChannel_;
            const float dly = engine_.trackSendDelay(ch);
            const float rev = engine_.trackSendReverb(ch);
            if (dly <= 0.0f && rev <= 0.0f) {
                rect(266, 322, 144, 14);
                text(270, 325, "CH" + juce::String(ch + 1) + " [NO SND -> +35%]");
                addHit(266, 322, 144, 14, H_MASTERSND, 0);
            } else {
                juce::String label = "CH" + juce::String(ch + 1) + " [D" +
                                     juce::String((int)(dly * 100 + 0.5f)) + "% R" +
                                     juce::String((int)(rev * 100 + 0.5f)) + "%]";
                rect(266, 322, 144, 14);
                text(270, 325, label);
                addHit(266, 322, 144, 14, H_MASTERSND, 0);
            }
        } else {
            const char* names[8] = {"SCS", "C.ATK", "C.REL", "SC.HPF", "C.MIX", "THR", "RATIO", "GAIN"};
            const int maxSide = session_.profile.activeChannels;
            auto scsName = [&]() -> juce::String {
                int src = engine_.masterScSource();
                if (src <= 0) return "MAIN";
                if (src <= 16) { if (src > maxSide) src = maxSide; return "TRK" + juce::String(src); }
                int ch = src - 16; if (ch > maxSide) ch = maxSide; return "CH" + juce::String(ch);
            };
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, names[i]);
                float v = 0.0f;
                const float mir = engine_.masterMirror(8 + i);
                if (mir >= 0.0f) v = mir;
                else {
                    switch (i) {
                        case 0: v = engine_.masterScSource() / 32.0f; break;
                        case 1: v = std::log(std::max(0.5, session_.masterAttack) / 0.5) / std::log(200.0); break;
                        case 2: v = std::log(std::max(15.0, session_.masterRelease) / 15.0) / std::log(80.0); break;
                        case 3: v = session_.masterScHpf / 2000.0f; break;
                        case 4: v = session_.masterCompMix; break;
                        case 5: v = (session_.masterThreshold + 40.0f) / 40.0f; break;
                        case 6: v = (session_.masterRatio - 1.0f) / 19.0f; break;
                        case 7: v = (session_.masterGain + 24.0f) / 48.0f; break;
                        default: v = 0.5f; break;
                    }
                }
                WidgetHint hw = WidgetHint::Level;
                juce::String readout = juce::String(v, 2);
                switch (i) {
                    case 0: hw = WidgetHint::Choice; readout = scsName(); break;
                    case 1: hw = WidgetHint::Envelope; readout = juce::String(0.5 * std::pow(200.0, v), 1) + "ms"; break;
                    case 2: hw = WidgetHint::Envelope; readout = juce::String(15.0 * std::pow(80.0, v), 0) + "ms"; break;
                    case 3: hw = WidgetHint::Filter; readout = juce::String(v * 2000.0, 0); break;
                    case 4: hw = WidgetHint::Level; break;
                    case 5: case 6: hw = WidgetHint::Comp; break;
                    default: hw = WidgetHint::Level; break;
                }
                if (hw == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, readout);
                else drawWidget(hw, x, y + 12, 108, 60, v, 8 + i);
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashMaster_[8 + i], x, y);
                addHit(x, y + 12, 108, 60, H_MASTER, 8 + i);
            }
            rect(6, 322, 100, 14);
            text(10, 325, juce::String("[GR ") + juce::String(engine_.compGainReduction(), 0) + "%]");
            addHit(6, 322, 100, 14, H_NONE, 0);
        }
    }

    const int ty = kMainH - 20;
    hline(0, ty - 2, kVW);
    text(3, ty, "TRK" + juce::String(selectedTrack_ + 1));
    bar(29, ty, 54, 10, engine_.trackPeak(selectedTrack_));
    text(87, ty, "MST");
    bar(108, ty, 54, 10, engine_.masterPeak());
    text(166, ty, "GR");
    bar(181, ty, 38, 10, engine_.compGainReduction() / 100.0f);
    if (bpmEditing_) {
        chamfer(223, ty - 2, 56, 13);
        for (int yy = ty - 1; yy < ty + 10; ++yy) hline(224, yy, 54);
        textInv(227, ty + 1, "BPM:" + (bpmInput_.isEmpty() ? juce::String("_") : bpmInput_));
    } else {
        chamfer(223, ty - 2, 56, 13);
        text(227, ty + 1, g_midiClock.isActiveNow() ? ("CLK:" + juce::String(static_cast<int>(std::lround(g_midiClock.bpm.load(std::memory_order_relaxed))))) : ("BPM:" + juce::String(static_cast<int>(std::lround(session_.delayBpm)))));
    }
    addHit(223, ty - 2, 56, 13, H_BPM, 0);
    text(283, ty, noteFlash_ > 0.4f ? "NOTE" : "---");
    text(313, ty, "NT" + juce::String(nn));
    text(361, ty, "CC" + juce::String(cc));
    text(408, ty, prof.stereoTracks ? "ST" : "MO");
    text(435, ty, "<" + juce::String(selectedTrack_ + 1) + ">");
    addHit(432, ty - 1, 18, 13, H_TRACK, (selectedTrack_ + 15) % 16);
    addHit(459, ty - 1, 18, 13, H_TRACK, (selectedTrack_ + 1) % 16);

    hline(0, kMainH - 2, kVW);
    {
        const int pillY = kMainH, pillH = 13;
        auto button = [&](int x, int w, const juce::String& label, bool active, int action, int arg) {
            chamfer(x, pillY, w, pillH);
            if (active) {
                for (int yy = pillY + 1; yy < pillY + pillH - 1; ++yy) hline(x + 1, yy, w - 2);
                textInv(x + 4, pillY + 3, label);
            } else {
                text(x + 4, pillY + 3, label);
            }
            addHit(x, pillY, w, pillH, action, arg);
        };
        button(4, 94, "[VIZ:" + juce::String(viz_.activeName()) + "]", vizModal_, H_VIZ_BROWSE, 0);
        button(101, 14, "<", false, H_VIZ_PREV, 0);
        button(118, 14, ">", false, H_VIZ_NEXT, 0);
        button(136, 70,
               viz_.autoCycle() ? ("Q:" + juce::String(viz_.cycleIntervalSec()) + "s") : "Q:OFF",
               viz_.autoCycle(), H_VIZ_Q, 0);

        const bool rec = recorder_.isRecording();
        const double elapsed = recorder_.elapsedSeconds();
        const uint64_t drop = recorder_.droppedFrames();
        if (rec) text(214, kMainH + 3, drop > 0 ? "DROP!" : "REC");
        else if (recFeedback_ > 0) text(214, kMainH + 3, "SAVED WAV");
        else if (lfoLockToast_ > 0) text(214, kMainH + 3, "LFO LOCK");
        else if (pkpWait_ > 0 && engine_.ccPickup()) text(214, kMainH + 3, "PKP WAIT");
        const int bx = 340, by = kMainH + 1, bw = 136, bh = 15;
        chamfer(bx, by, bw, bh);
        if (rec) {
            for (int yy = by + 1; yy < by + bh - 1; ++yy) hline(bx + 1, yy, bw - 2);
            textInv(bx + 4, by + 4, "REC " + mmss(elapsed));
        } else {
            text(bx + 4, by + 4, "[REC]");
        }
        addHit(bx, by, bw, bh, H_REC, 0);
    }

    chamfer(2, 376, 476, 78);
    viz_.render(fb_, kVW, kVH, VizStageRect{4, 378, 472, 74});
    addHit(4, 378, 472, 74, H_VIZ_STAGE, 0);

    if (help_) {
        addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
        shadow(30, 40, 420, 280);
        chamfer(30, 40, 420, 280);
        clearBox(31, 41, 418, 278);
        text(42, 50, "KEYS");
        auto badge = [&](int x, int y, const juce::String& s) {
            const int bw = s.length() * 6 + 8;
            chamfer(x, y, bw, 12);
            text(x + 4, y + 2, s);
        };
        struct HRow { const char* key; const char* desc; };
        static const HRow rows[] = {
            {"[ F1-F6 ]", "TABS (TRACKS..SEQ)"},
            {"[ F7 ]", "PERFORMANCE MODE"},
            {"[ 1 - 8 ]", "SELECT TRACK (2x = 9-16)"},
            {"[ ARROWS ]", "NAVIGATE GRID / TABS"},
            {"[ TAB ]", "CYCLE TABS (Q / E)"},
            {"[ ENTER ]", "OPEN / ACTIVATE / CONFIRM"},
            {"[ ESC ]", "CLOSE MODAL / BACK"},
            {"[ P ]", "PRESET BROWSER"},
            {"[ I ]", "AUDIO & MIDI I/O"},
            {"[ G ]", "OPTIONS (LFO LOCK/PKP)"},
            {"[ O ]", "OLED PALETTE"},
            {"[ M ]", "CHANGE MODULE"},
            {"[ F/C ]", "AUTO-FOLLOW / CC FOCUS"},
            {"[ L ]", "CC MAP / MIDI LEARN"},
            {"[ R/V/K ]", "REC / VIZ / PKP"},
        };
        int ry = 66;
        for (const auto& r : rows) {
            badge(42, ry, r.key);
            text(180, ry + 2, r.desc);
            ry += 16;
        }
    }

    if (projectBrowser_) drawProjectBrowser();
    if (perfSetBrowser_) drawPerfSetBrowser();
    if (perfHelpModal_) drawPerfHelpModal();
    if (presetBrowser_) drawPresetBrowser();
    if (ioModal_) drawIoModal();
    if (mapModal_) drawMapModal();
    if (vizModal_) drawVizModal();
    if (optModal_) drawOptModal();
    if (palModal_) drawPalModal();
    if (strataUserModal_) drawStrataUserModal();
    if (choicePopup_.open) drawChoicePopup();

    present(g);
}

}  // namespace expander
