#pragma once

// Pure splash layout math — deliberately free of Arduino, LVGL, and the
// generated animation catalog so it can be unit-tested on the host
// (firmware/test/test_splash_geometry.cpp, run by `make test`). splash.cpp is
// the only firmware consumer; keep new dependencies out of this header or the
// host test stops compiling.

struct SplashFit {
    int cell;    // panel pixels per grid cell
    int cols;    // grid columns actually drawn (cropped if the grid overflows)
    int rows;    // grid rows actually drawn
    int draw_w;  // cols * cell
    int draw_h;  // rows * cell
};

// Largest integer cell size that fits a gw x gh grid inside a box x box square,
// plus the drawn extent. An animation too large for the box (cell floored to 1)
// is cropped to what fits rather than overflowing the caller's buffers.
static inline SplashFit splash_fit_grid(int gw, int gh, int box) {
    SplashFit f;
    f.cell = box / (gw > gh ? gw : gh);
    if (f.cell < 1) f.cell = 1;
    f.cols = gw;
    f.rows = gh;
    if (f.cols * f.cell > box) f.cols = box / f.cell;
    if (f.rows * f.cell > box) f.rows = box / f.cell;
    f.draw_w = f.cols * f.cell;
    f.draw_h = f.rows * f.cell;
    return f;
}

// Inclusive span of cells that differ between `row` and `prev` over the first
// `cols` entries. Returns false (leaving *x0/*x1 untouched) when the row is
// unchanged. Columns at or past `cols` are never inspected: they are cropped
// off-screen, so a difference there must not cause a push.
//
// Spans are per row rather than one bounding box over the whole grid: on the
// clawd-tank set a global box averages 2x the pushed cells of per-row spans and
// 3.1x on the worst frame, and it also repaints rows that never changed.
static inline bool splash_dirty_span(const unsigned char* row, const unsigned char* prev, int cols,
                                     int* x0, int* x1) {
    int lo = -1, hi = -1;
    for (int x = 0; x < cols; x++) {
        if (row[x] == prev[x]) continue;
        if (lo < 0) lo = x;
        hi = x;
    }
    if (lo < 0) return false;
    *x0 = lo;
    *x1 = hi;
    return true;
}
