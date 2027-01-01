#include <cassert>
#include <cstdint>
#include <cstring>

// Minimal host fakes for freertos primitives included by feifan_battery.h / feifan_body_state.h
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) (void)(x)
#define portEXIT_CRITICAL(x) (void)(x)

static constexpr uint8_t P4_BODY = 0;
static constexpr uint8_t P4_CHASSIS = 1;
static constexpr uint8_t P4_PARTY = 2;

#include "../src/lighting/lighting_reference_pure.h"

int main() {
  // 1. Stalkless gesture FSM: 1.5s latch, two-step 0.5s hold strobe, double-press fixed burst
  {
    LightingExtGesturePure g{};
    uint8_t dHold[8] = {};
    dHold[0] = 0x01; // mux 1
    dHold[5] = 0x80; // d5[7:6] == 2 (HIGH BEAM)
    assert(lightingVcleftHighBeamBtnPure(dHold, 8));

    // Long press >= 1500 ms toggles latch ON
    assert(lightingExtGestureFeedPure(g, true, true, 0u, 1000u) == 0u);
    assert(!g.latchedHighBeam);
    assert(lightingExtGestureStepPure(g, true, 0u, 2500u) == 0u);
    assert(g.latchedHighBeam);
    // Release does not clear latch
    assert(lightingExtGestureFeedPure(g, false, true, 0u, 2600u) == 0u);
    assert(g.latchedHighBeam);
    // Short press later clears latch
    assert(lightingExtGestureFeedPure(g, true, true, 0u, 3000u) == 0u);
    assert(!g.latchedHighBeam);
    assert(lightingExtGestureFeedPure(g, false, true, 0u, 3150u) == 0u);

    // Double press triggers fixed N-flash count (e.g. 3)
    assert(lightingExtGestureFeedPure(g, true, false, 3u, 5000u) == 0u);
    assert(lightingExtGestureFeedPure(g, false, false, 3u, 5120u) == 0u);
    assert(lightingExtGestureFeedPure(g, true, false, 3u, 5350u) == 3u);
    assert(lightingExtGestureFeedPure(g, false, false, 3u, 5450u) == 0u);

    // Two-step press-then-hold >= 500ms activates holdStrobeActive until release
    assert(lightingExtGestureFeedPure(g, true, true, 0u, 7000u) == 0u);
    assert(lightingExtGestureFeedPure(g, false, true, 0u, 7120u) == 0u);
    assert(lightingExtGestureFeedPure(g, true, true, 0u, 7350u) == 0u);
    assert(!g.holdStrobeActive);
    assert(lightingExtGestureStepPure(g, true, 0u, 7860u) == 0u);
    assert(g.holdStrobeActive);
    assert(lightingExtGestureFeedPure(g, false, true, 0u, 8500u) == 0u);
    assert(!g.holdStrobeActive);
  }

  // 4. Cornering fog & 0x3E9 low-beam follow helper
  {
    LightingCorneringPure c{};
    // Under 45 km/h (800 -> ~32 km/h), steer +360 (36.0 deg) -> turn fog ON
    assert(lightingCorneringWantPure(c, true, true, 800u, 4u, false, false, true, 360, 1000u));
    // Hysteresis at 25 deg stays ON
    assert(lightingCorneringWantPure(c, true, true, 800u, 4u, false, false, true, 250, 1500u));
    // Centered at 10 deg keeps tail-hold for 2500ms then drops
    assert(lightingCorneringWantPure(c, true, true, 800u, 4u, false, false, true, 100, 2000u));
    assert(!lightingCorneringWantPure(c, true, true, 800u, 4u, false, false, true, 100, 4600u));
    // High speed >= 45 km/h disables immediately
    assert(!lightingCorneringWantPure(c, true, true, 1200u, 4u, false, false, true, 400, 5000u));
  }

  return 0;
}
