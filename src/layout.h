// Where everything goes. A window of any size gets the cover: beside the text, above it,
// or alone when there is room for nothing else.
#pragma once
#include "base.h"

struct Layout {
    Box cover, text;
    Box stage;        // for the large picture of the sound; empty in small windows
    int controls = 0; // the row of the buttons, or -1
    bool beside = false;

    /// `aspect` is the height of a cell measured in its width.
    static Layout fit(int cols, int rows, float aspect) {
        Layout l;
        const bool tall = rows >= 14, large = rows >= 30;
        const int marginX = cols >= 60 ? std::max(3, int(float(cols) * .045f)) : cols >= 30 ? 2 : 1;
        const int marginY = rows >= 24 ? int(float(rows) * .09f) : tall ? 1 : 0;
        const bool hasControls = rows >= 5 && cols >= 16;
        l.controls = !hasControls ? -1 : tall ? rows - 2 : rows - 1;
        const int floor = !hasControls ? rows : l.controls - (tall ? 2 : rows >= 9 ? 1 : 0); // the content ends here
        const int room = floor - marginY;
        auto widthOf = [&](int height) { return int(std::lround(float(height) * aspect)); };

        // The two ways to do it, and how large the cover would be
        const int gap = cols >= 96 ? std::max(5, cols / 28) : cols >= 50 ? 4 : 2;
        const int besideRows = std::min(large ? int(float(rows) * .56f) : room, int(float(cols) * .42f / aspect));
        const int besideText = cols - marginX - widthOf(besideRows) - gap - std::max(1, cols / 40);
        int aboveRows = std::min(int(float(cols - 2 * marginX) / aspect), room - (rows >= 20 ? 8 : 5));
        const bool landscape = float(cols) >= float(rows) * aspect * 1.15f;
        l.beside = besideRows >= 2 && ((besideText >= 24 && (landscape || besideRows >= aboveRows)) || (besideText >= 14 && besideRows > aboveRows) || (besideText >= 11 && aboveRows < 5));

        if (l.beside) {
            int top = large ? marginY : marginY + std::max(0, (room - besideRows) / 2);
            l.cover = {marginX, top, widthOf(besideRows), besideRows};
            l.text = {l.cover.right() + gap, large ? top : marginY, besideText, 0};
            if (large) l.stage = {0, l.cover.bottom() - 2, cols, floor - l.cover.bottom() + 2};
            l.text.h = (large ? l.stage.y - 1 : floor) - l.text.y;
        } else if (aboveRows >= 4) {
            if (rows >= 44) aboveRows = std::min(aboveRows, rows / 2);
            int w = widthOf(aboveRows);
            l.cover = {(cols - w) / 2, marginY, w, aboveRows};
            int x = float(w) > float(cols) * .6f ? l.cover.x : marginX, y = l.cover.bottom() + 1;
            if (floor - y > 22) l.stage = {0, floor - 9, cols, 9};
            l.text = {x, y, cols - 2 * x, (l.stage.empty() ? floor : l.stage.y - 1) - y};
        } else { // nothing but the cover
            int h = std::max(1, std::min(rows, int(float(cols) / aspect))), w = std::clamp(widthOf(h), 1, cols);
            l.cover = {(cols - w) / 2, (rows - h) / 2, w, h};
            l.controls = -1;
        }
        return l;
    }
};
