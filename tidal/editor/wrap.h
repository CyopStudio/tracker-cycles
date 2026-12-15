// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// How a rendered block wraps on screen: at spaces, continuation rows
// indented by 4, a word longer than a row broken where the row ends; a line
// break ('\n', the renderer's "\n    ") starts a new row. The code view
// (layout.cpp) draws by it and cursor mode (cursor.cpp) moves Up / Down by
// it, so both see the same rows. Portable, no heap.
#pragma once

namespace tc {

// Walks the text character by character: row / col of each, in order.
// cols <= 0: no wrapping (rows only at line breaks).
class TextWrap {
public:
    TextWrap(const char* text, int n, int cols) : t_(text), n_(n), cols_(cols > 0 ? cols : 0x7FFF) {}
    // the position of character i (call with i = 0, 1, 2 ... in order)
    void at(int i, int& row, int& col) {
        while (i_ <= i) step();
        row = rowOf_;
        col = colOf_;
    }
    int rows() {  // rows of the whole text
        int r, c;
        if (n_ > 0) at(n_ - 1, r, c);
        return row_ + 1;
    }

private:
    void step() {
        const int i = i_++;
        const char ch = t_[i];
        if (ch == '\n') {  // drawn as a space at the row's end
            rowOf_ = row_;
            colOf_ = c_;
            row_++;
            c_ = 0;
            return;
        }
        if (ch == ' ') {
            rowOf_ = row_;
            colOf_ = c_++;
            return;
        }
        if (i == 0 || t_[i - 1] == ' ' || t_[i - 1] == '\n') {  // a word starts: does it fit?
            int j = i;
            while (j < n_ && t_[j] != ' ' && t_[j] != '\n') j++;
            if (c_ > 4 && c_ + (j - i) > cols_) {
                row_++;
                c_ = 4;
            }
        }
        if (c_ >= cols_) {
            row_++;
            c_ = 4;
        }
        rowOf_ = row_;
        colOf_ = c_++;
    }

    const char* t_;
    int n_, cols_;
    int i_ = 0, row_ = 0, c_ = 0;
    int rowOf_ = 0, colOf_ = 0;
};

}  // namespace tc
