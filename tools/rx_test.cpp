// The 5 GHz board's check of received frames (airwatch_c5/airwatch_rx.h) on a PC.
//   g++ -std=c++17 -O1 -fsanitize=address,undefined -o /tmp/rx_test tools/rx_test.cpp && /tmp/rx_test
#include <cstdio>
#include "../airwatch_c5/airwatch_rx.h"

static int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); ++bad; } } while (0)

int main() {
  {  // a core that never fills dump_len in: nothing may be left out, whatever the type says
    FrameCheck c;
    for (int i = 0; i < 100; ++i) CHECK(c.hasContents(i % 2, 0));
    CHECK(c.empty == 100 && c.leftOut == 0);
  }
  {  // it works: empty frames of the "no contents" type are left out ...
    FrameCheck c;
    CHECK(c.hasContents(false, 200));
    CHECK(!c.hasContents(true, 0));
    // ... a real frame labelled so is kept, and so is one of a normal type without a length
    CHECK(c.hasContents(true, 200));
    CHECK(c.hasContents(false, 0));
    CHECK(c.empty == 2 && c.leftOut == 1);
  }
  {  // counters
    FrameCheck c;
    c.compare(0, 0, 204, 200, 36, 36);
    CHECK(c.otherType == 0 && c.shorter == 0 && c.otherChannel == 0);
    c.compare(3, 0, 204, 100, 40, 36);
    CHECK(c.otherType == 1 && c.shorter == 1 && c.otherChannel == 1);
    c.compare(2, 2, 204, 0, 36, 36);      // no length: not "shorter" (counted as empty)
    CHECK(c.shorter == 1);
  }
  printf(bad ? "%d check(s) failed\n" : "rx_test: all checks passed\n", bad);
  return bad ? 1 : 0;
}
