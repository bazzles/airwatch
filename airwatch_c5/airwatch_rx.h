// 5 GHz board: what the driver says about a received frame, checked against the
// frame. In a header without Arduino, so tools/rx_test.cpp runs it on a PC.
//
// The driver announces some frames without their contents (WIFI_PKT_MISC: "the
// payload is zero length"; common with two-stream data on 5 GHz). Read as a
// frame, the buffer would show an earlier one again: a router long out of range
// "heard" with a new signal strength. rx_ctrl.dump_len says how many bytes are
// there, but neither it nor the driver's type has been checked on a real C5
// (the type is reported wrong at times), so a frame is left out only when BOTH
// say it is empty, and only once dump_len has been seen filled in. The rest is
// counted, for the bench.
#pragma once
#include <stdint.h>
#include <stddef.h>

struct FrameCheck {
  // written by the Wi-Fi task only; the summary reads them
  volatile uint32_t empty = 0;          // dump_len 0
  volatile uint32_t leftOut = 0;        // ... and the driver's type says no contents: not read
  volatile uint32_t shorter = 0;        // fewer bytes than the length on the air (without its 4-byte FCS)
  volatile uint32_t otherChannel = 0;   // the driver's channel is not the one the board tuned to
  volatile uint32_t otherType = 0;      // the driver's type is not the frame's own
  volatile bool lenWorks = false;       // dump_len is filled in on this chip / core

  bool hasContents(bool driverSaysEmpty, size_t dumpLen) {
    if (dumpLen > 0) { lenWorks = true; return true; }
    empty = empty + 1;
    if (!driverSaysEmpty || !lenWorks) return true;
    leftOut = leftOut + 1;
    return false;
  }

  void compare(uint8_t driverType, uint8_t frameType, size_t sigLen, size_t dumpLen, uint8_t driverCh, uint8_t tunedCh) {
    if (driverType != frameType) otherType = otherType + 1;
    if (dumpLen > 0 && sigLen > 4 && dumpLen < sigLen - 4) shorter = shorter + 1;
    if (driverCh != tunedCh) otherChannel = otherChannel + 1;
  }
};
