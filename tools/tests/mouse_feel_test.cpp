// Host test of src/gow2_mouse_feel.h.
#include <cmath>
#include <cstdio>

#include "gow2_mouse_feel.h"

using namespace rex::glue::mousefeel;

static int g_checks = 0, g_failures = 0;
static void Expect(bool ok, const char* what) {
  ++g_checks;
  if (!ok) {
    ++g_failures;
    std::printf("FAIL: %s\n", what);
  }
}
static bool Near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }

int main() {
  const double dt = 1.0 / 144;
  Params off;
  State s;
  Out o = Step(off, s, 12, -7, dt);
  Expect(Near(o.dx, 12) && Near(o.dy, -7), "neutral parameters pass the counts through");
  Expect(Neutral(off), "default parameters are neutral");

  // Smoothing conserves the movement and lags behind the hand.
  Params sm;
  sm.smoothing_ms = 80;
  State a;
  double total = 0, first = 0;
  o = Step(sm, a, 100, 0, dt);
  first = o.dx;
  total += o.dx;
  Expect(first > 0 && first < 100, "smoothing: the first step releases only part of a jerk");
  for (int i = 0; i < 400; ++i) total += Step(sm, a, 0, 0, dt).dx;
  Expect(Near(total, 100, 1e-6), "smoothing: the whole movement comes out in the end");
  Expect(Near(a.rx, 0) && Near(a.ry, 0), "smoothing: nothing is left in the reservoir");

  // The lag shrinks with the hand's speed: the same share of a steady movement is still in the reservoir far less when it is fast.
  State slow_s, fast_s;
  for (int i = 0; i < 20; ++i) {
    Step(sm, slow_s, 0.5, 0, 0.005);   // 100 counts/s
    Step(sm, fast_s, 25, 0, 0.005);    // 5000 counts/s
  }
  Expect(fast_s.rx / 25.0 < slow_s.rx / 0.5, "lag: a fast movement trails less than a slow one");

  // When the hand stops, nothing is left behind after 30 ms.
  State stop_s;
  Step(sm, stop_s, 100, 0, 0.005);
  for (int i = 0; i < 10; ++i) Step(sm, stop_s, 0, 0, 0.005);
  Expect(Near(stop_s.rx, 0) && Near(stop_s.ry, 0), "stop: the rest is released at once, no tail");

  // Curve: slow movements are damped, fast ones amplified, around curve_ref.
  Params cv;
  cv.curve = 1.5;
  cv.curve_ref = 1000;
  State c1, c2, c3;
  const double slow = Step(cv, c1, 1.0, 0, 0.01).dx;     // 100 counts/s
  const double mid = Step(cv, c2, 10.0, 0, 0.01).dx;     // 1000 counts/s
  const double fast = Step(cv, c3, 40.0, 0, 0.01).dx;    // 4000 counts/s
  Expect(slow < 1.0, "curve: slow movement is damped");
  Expect(Near(mid, 10.0, 1e-6), "curve: gain is 1 at the reference speed");
  Expect(fast > 40.0, "curve: fast movement is amplified");
  Expect(fast / 40.0 <= 4.0 + 1e-9 && slow / 1.0 >= 0.25 - 1e-9, "curve: the gain stays within 0.25 .. 4");

  // The direction of a diagonal movement survives the curve.
  State d;
  o = Step(cv, d, 30, 40, 0.01);
  Expect(Near(o.dx / o.dy, 0.75, 1e-9), "curve: direction is kept");

  // Vertical share.
  Params vy;
  vy.y_scale = 0.5;
  State e;
  o = Step(vy, e, 10, 10, dt);
  Expect(Near(o.dx, 10) && Near(o.dy, 5), "y_scale halves the vertical movement");

  // Speed cap: a big flick comes out at no more than the cap, the rest follows.
  Params cap;
  cap.max_speed = 2000;
  cap.max_backlog_ms = 1000;
  State f;
  o = Step(cap, f, 500, 0, 0.01);
  Expect(Near(o.dx, 20, 1e-9), "cap: at most max_speed * dt per step");
  double sum = o.dx;
  for (int i = 0; i < 100; ++i) sum += Step(cap, f, 0, 0, 0.01).dx;
  Expect(Near(sum, 500, 1e-6), "cap: the flick is delivered later, nothing is lost within the backlog limit");

  // The backlog limit cuts a huge flick instead of making the view chase it for ever.
  Params cut = cap;
  cut.max_backlog_ms = 100;  // 200 counts
  State g;
  Step(cut, g, 5000, 0, 0.01);
  Expect(std::hypot(g.rx, g.ry) <= 200.0 + 1e-9, "cap: the backlog is limited");

  // Presets.
  Params p;
  Expect(Preset("original", p) && p.smoothing_ms == 45 && p.curve > 1.0, "preset original");
  Expect(Preset("off", p) && Neutral(p), "preset off");
  Expect(!Preset("custom", p), "custom is not a preset");

  // Frame-rate independence: a steady 2000 counts/s for 100 ms comes out nearly the same at 60 and at 240 steps per second.
  double out60 = 0, out240 = 0;
  State h60, h240;
  for (int i = 0; i < 6; ++i) out60 += Step(sm, h60, 2000.0 / 60, 0, 1.0 / 60).dx;
  for (int i = 0; i < 24; ++i) out240 += Step(sm, h240, 2000.0 / 240, 0, 1.0 / 240).dx;
  Expect(std::fabs(out60 - out240) < 0.08 * std::fabs(out240), "smoothing follows time, not the step rate");

  std::printf("mouse_feel_test: %d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
