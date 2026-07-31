// Host unit tests for firmware/src/splash_geometry.h — the pure layout math
// behind the splash renderer. Built and run by `make test` with plain g++; the
// header pulls in no Arduino/LVGL, so there is no toolchain to install.
//
// This is the only automated check on the PSRAM-less direct-draw path: that
// board (ESP32-C6) cannot produce a screenshot, so its output is otherwise
// verifiable only by eye on real hardware.

#include <cstdio>
#include <cstring>

#include "../src/splash_geometry.h"

static int failures = 0;

static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        failures++;
    }
}

static void check_fit(int gw, int gh, int box, int cell, int cols, int rows, const char* what) {
    SplashFit f = splash_fit_grid(gw, gh, box);
    bool ok = f.cell == cell && f.cols == cols && f.rows == rows && f.draw_w == cols * cell &&
              f.draw_h == rows * cell;
    if (!ok) {
        std::printf(
            "FAIL: %s — got cell=%d cols=%d rows=%d draw=%dx%d, want cell=%d cols=%d "
            "rows=%d draw=%dx%d\n",
            what, f.cell, f.cols, f.rows, f.draw_w, f.draw_h, cell, cols, rows, cols * cell,
            rows * cell);
        failures++;
    }
}

static void test_fit_real_boards(void) {
    // The clawd-tank set is 128x128. These are the shipping panels; the cell
    // sizes below are what the splash actually renders at.
    check_fit(128, 128, 480, 3, 128, 128, "128 grid on a 480 panel (2.16 / C6)");
    check_fit(128, 128, 368, 2, 128, 128, "128 grid on a 368-wide panel (1.8)");
}

static void test_fit_crops_oversized_grids(void) {
    // A grid bigger than the box floors the cell at 1 and must crop to the box
    // rather than returning an extent that would overflow the caller's buffers.
    check_fit(600, 600, 480, 1, 480, 480, "600 grid cropped to a 480 box");
    check_fit(128, 128, 64, 1, 64, 64, "128 grid cropped to a 64 box");
    SplashFit f = splash_fit_grid(600, 600, 480);
    check(f.draw_w <= 480 && f.draw_h <= 480, "cropped extent never exceeds the box");
}

static void test_fit_non_square_grids(void) {
    // Cell size is driven by the longer grid axis so the whole grid fits.
    check_fit(20, 10, 480, 24, 20, 10, "wide grid fits on its long axis");
    check_fit(10, 20, 480, 24, 10, 20, "tall grid fits on its long axis");
}

static void test_dirty_span(void) {
    unsigned char prev[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    unsigned char row[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    int x0 = -99, x1 = -99;

    check(!splash_dirty_span(row, prev, 8, &x0, &x1), "identical rows report no change");
    check(x0 == -99 && x1 == -99, "unchanged row leaves the span outputs alone");

    row[3] = 1;
    check(splash_dirty_span(row, prev, 8, &x0, &x1), "single changed cell is reported");
    check(x0 == 3 && x1 == 3, "single change spans just that cell");

    row[6] = 1;
    check(splash_dirty_span(row, prev, 8, &x0, &x1), "two changes are reported");
    check(x0 == 3 && x1 == 6, "span covers first..last change inclusive");

    std::memset(row, 0, sizeof(row));
    row[0] = 1;
    row[7] = 1;
    check(splash_dirty_span(row, prev, 8, &x0, &x1), "edge changes are reported");
    check(x0 == 0 && x1 == 7, "span reaches both row edges");
}

static void test_dirty_span_ignores_cropped_columns(void) {
    // Rows are indexed with the animation's full grid width, but only `cols`
    // are on screen. A difference in a cropped-off column must not schedule a
    // push — the pixels are not visible and blitting them would draw outside
    // the art rect.
    unsigned char prev[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    unsigned char row[8] = {0, 0, 0, 0, 0, 0, 0, 1};
    int x0 = -99, x1 = -99;
    check(!splash_dirty_span(row, prev, 4, &x0, &x1), "change past `cols` is ignored");

    row[2] = 1;
    check(splash_dirty_span(row, prev, 4, &x0, &x1), "change within `cols` is still seen");
    check(x0 == 2 && x1 == 2, "span is clipped to the visible columns");
}

int main(void) {
    test_fit_real_boards();
    test_fit_crops_oversized_grids();
    test_fit_non_square_grids();
    test_dirty_span();
    test_dirty_span_ignores_cropped_columns();

    if (failures) {
        std::printf("%d splash geometry check(s) failed\n", failures);
        return 1;
    }
    std::printf("splash geometry: all checks passed\n");
    return 0;
}
