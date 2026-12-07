#pragma once
// Pure-C++ auto-grid geometry for the >4-item Choice dropdown popup.
// Shared by ExpanderEditor (UI) and tests (no JUCE). Message-thread only.
#include <algorithm>

namespace expander {

struct PopupLayout {
    int px = 0, py = 0, pw = 0, ph = 0;
    int cols = 1, colW = 0, rowH = 12;
};

inline PopupLayout computePopupLayout(int numItems, int maxLabelLen,
                                      int ax, int ay, int aw, int ah,
                                      int kVW, int kMainH) {
    PopupLayout L;
    const int N = std::max(1, numItems);
    L.cols = (N <= 12) ? 1 : (N <= 24) ? 2 : (N <= 36) ? 3 : 5;
    const int rows = (N + L.cols - 1) / L.cols;
    L.colW = std::max(aw / L.cols, maxLabelLen * 6 + 12);
    while (L.cols * L.colW + 8 > kVW - 8 && L.colW > 20) --L.colW;
    L.rowH = 12;
    L.pw = L.cols * L.colW;
    L.ph = rows * L.rowH;
    L.px = std::max(4, std::min(ax, kVW - 8 - L.pw));
    const int below = ay + ah + 2;
    if (below + L.ph <= kMainH - 24) {
        L.py = below;
    } else {
        const int above = ay - L.ph - 2;
        if (above >= 20) L.py = above;
        else L.py = std::max(20, std::min((kMainH - L.ph) / 2, kMainH - 24 - L.ph));
    }
    return L;
}

}  // namespace expander