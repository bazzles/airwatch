// Compressed log blocks: how the board keeps marks, background samples and
// notes on flash (about a third of the plain size, so about three times as
// many fit before the next upload at home).
//
// The file is a run of blocks. Each block is one mark, sample or note:
//   8-byte frame: 'A' 'Z' version(1) 0  length (4 bytes, little-endian)
//   then `length` bytes: one zlib stream (deflate, adler-32 checked)
// The length lets a reader step over a damaged block to the next one, and
// never depends on where the decompressor stops reading.
//
// A block is compressed in memory first and appended in one write, so a
// file only ever holds whole blocks (LittleFS keeps an append that never
// reached close() out of the file).
//
// Needs tdefl_* / tinfl_* declared first: the chip's ROM <miniz.h> on the
// board, miniz.h on a PC (tools/zlog_test.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

constexpr uint8_t ZLOG_MAGIC0  = 'A';
constexpr uint8_t ZLOG_MAGIC1  = 'Z';
constexpr uint8_t ZLOG_VERSION = 1;
constexpr size_t  ZLOG_FRAME   = 8;
constexpr uint32_t ZLOG_MAX_BLOCK = 8UL * 1024UL * 1024UL;   // anything bigger is not a frame

// A growable byte buffer; grow(old, newCap) is realloc (PSRAM on the board).
struct ZlogBuf {
  uint8_t* p = nullptr;
  size_t   len = 0, cap = 0;
  void* (*grow)(void*, size_t) = nullptr;
  bool reserve(size_t need) {
    if (cap - len >= need) return true;
    if (!grow) return false;            // no allocator given: a fixed buffer, full
    if (need > ZLOG_MAX_BLOCK || len > ZLOG_MAX_BLOCK - need) return false;   // past any real block
    size_t n = cap ? cap : 65536;
    while (n - len < need) n *= 2;      // stops by 2 x ZLOG_MAX_BLOCK (16 MB): no overflow
    void* q = grow(p, n);
    if (!q) return false;
    p = static_cast<uint8_t*>(q);
    cap = n;
    return true;
  }
};

// Compresses one block into a ZlogBuf: begin(), write() any number of
// times, finish(). The frame comes first in the buffer, its length filled
// in by finish().
class ZlogEncoder {
 public:
  bool begin(tdefl_compressor* c, ZlogBuf* out, int probes) {
    c_ = c; out_ = out; failed_ = false; staged_ = 0; plain_ = 0;
    out_->len = 0;
    if (!c_ || !out_->reserve(ZLOG_FRAME)) return fail();
    out_->len = ZLOG_FRAME;
    if (tdefl_init(c_, nullptr, nullptr, TDEFL_WRITE_ZLIB_HEADER | (probes & 0xFFF)) != TDEFL_STATUS_OKAY)
      return fail();
    return true;
  }
  bool write(const uint8_t* p, size_t n) {
    if (failed_) return false;
    plain_ += n;
    while (n) {
      const size_t k = (n < sizeof(stage_) - staged_) ? n : sizeof(stage_) - staged_;
      memcpy(stage_ + staged_, p, k);
      staged_ += k; p += k; n -= k;
      if (staged_ == sizeof(stage_) && !drain(TDEFL_NO_FLUSH)) return false;
    }
    return true;
  }
  bool finish() {
    if (failed_ || !drain(TDEFL_FINISH)) return false;
    const uint32_t n = static_cast<uint32_t>(out_->len - ZLOG_FRAME);
    uint8_t* f = out_->p;
    f[0] = ZLOG_MAGIC0; f[1] = ZLOG_MAGIC1; f[2] = ZLOG_VERSION; f[3] = 0;
    f[4] = n & 0xFF; f[5] = (n >> 8) & 0xFF; f[6] = (n >> 16) & 0xFF; f[7] = (n >> 24) & 0xFF;
    return true;
  }
  bool   failed() const { return failed_; }
  size_t plainBytes() const { return plain_; }

 private:
  bool fail() { failed_ = true; return false; }
  // Hands the staged input to the compressor; with TDEFL_FINISH, until done.
  bool drain(tdefl_flush flush) {
    const uint8_t* p = stage_;
    size_t left = staged_;
    staged_ = 0;
    for (uint32_t spins = 0; spins < 100000; ++spins) {
      if (!out_->reserve(32768)) return fail();      // room for a whole output block
      size_t inBytes = left, outBytes = out_->cap - out_->len;
      const tdefl_status st = tdefl_compress(c_, p, &inBytes, out_->p + out_->len, &outBytes, flush);
      p += inBytes; left -= inBytes;
      out_->len += outBytes;
      if (st == TDEFL_STATUS_DONE) return true;
      if (st != TDEFL_STATUS_OKAY) return fail();
      if (left == 0 && flush == TDEFL_NO_FLUSH) return true;
    }
    return fail();                                   // never: no progress
  }
  tdefl_compressor* c_ = nullptr;
  ZlogBuf* out_ = nullptr;
  bool   failed_ = false;
  uint8_t stage_[2048];
  size_t staged_ = 0, plain_ = 0;
};

// Reads a run of blocks fed in any size of chunk and hands the plain text to
// sink(user, bytes, n). A damaged block is skipped (its frame says how long it
// is) and counted; damage in a frame itself stops the reading there.
class ZlogDecoder {
 public:
  typedef bool (*Sink)(void* user, const uint8_t* p, size_t n);
  // dict: TINFL_LZ_DICT_SIZE bytes
  void begin(tinfl_decompressor* d, uint8_t* dict, Sink sink, void* user) {
    d_ = d; dict_ = dict; sink_ = sink; user_ = user;
    hdrHave_ = 0; left_ = 0; inBlock_ = false; blocks_ = 0; damaged_ = 0; lost_ = false; stopped_ = false;
  }
  // false once the reading has stopped (a bad frame, or the sink refused)
  bool feed(const uint8_t* p, size_t n) {
    while (n && !stopped_) {
      if (!inBlock_) {                                // collecting a frame
        const size_t k = (n < ZLOG_FRAME - hdrHave_) ? n : ZLOG_FRAME - hdrHave_;
        memcpy(hdr_ + hdrHave_, p, k);
        hdrHave_ += k; p += k; n -= k;
        if (hdrHave_ < ZLOG_FRAME) break;
        hdrHave_ = 0;
        const uint32_t len = static_cast<uint32_t>(hdr_[4]) | (static_cast<uint32_t>(hdr_[5]) << 8) |
                             (static_cast<uint32_t>(hdr_[6]) << 16) | (static_cast<uint32_t>(hdr_[7]) << 24);
        if (hdr_[0] != ZLOG_MAGIC0 || hdr_[1] != ZLOG_MAGIC1 || hdr_[2] != ZLOG_VERSION ||
            len == 0 || len > ZLOG_MAX_BLOCK) {
          lost_ = true; stopped_ = true;              // not a frame: nothing after it can be trusted
          break;
        }
        inBlock_ = true; left_ = len; bad_ = false; done_ = false; dictOfs_ = 0;
        tinfl_init(d_);
        continue;
      }
      const size_t take = (n < left_) ? n : left_;
      if (!bad_ && !done_) inflate(p, take, left_ - take > 0);
      p += take; n -= take; left_ -= take;
      if (left_ == 0) {                              // end of this block
        if (!bad_ && !done_) bad_ = true;            // the stream had not ended
        if (bad_) ++damaged_; else ++blocks_;
        inBlock_ = false;
      }
    }
    return !stopped_;
  }
  // true when everything fed ended on a block boundary with nothing damaged
  bool clean() const { return !inBlock_ && hdrHave_ == 0 && !lost_ && damaged_ == 0; }
  bool partial() const { return inBlock_ || hdrHave_ != 0; }   // cut off mid-block
  bool lost() const { return lost_; }
  uint32_t blocks() const { return blocks_; }
  uint32_t damaged() const { return damaged_; }

 private:
  void inflate(const uint8_t* p, size_t n, bool more) {
    const mz_uint32 flags = TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_COMPUTE_ADLER32 |
                            (more ? TINFL_FLAG_HAS_MORE_INPUT : 0);
    for (uint32_t spins = 0; spins < 1000000; ++spins) {
      size_t inBytes = n, outBytes = TINFL_LZ_DICT_SIZE - dictOfs_;
      const tinfl_status st = tinfl_decompress(d_, p, &inBytes, dict_, dict_ + dictOfs_, &outBytes, flags);
      p += inBytes; n -= inBytes;
      if (outBytes && !sink_(user_, dict_ + dictOfs_, outBytes)) { stopped_ = true; return; }
      dictOfs_ = (dictOfs_ + outBytes) & (TINFL_LZ_DICT_SIZE - 1);
      if (st == TINFL_STATUS_DONE) { done_ = true; return; }
      if (st == TINFL_STATUS_HAS_MORE_OUTPUT) continue;
      if (st == TINFL_STATUS_NEEDS_MORE_INPUT && more && n == 0) return;   // the next chunk carries on
      if (st < 0 || n == 0) { bad_ = true; return; }
    }
    bad_ = true;
  }
  tinfl_decompressor* d_ = nullptr;
  uint8_t* dict_ = nullptr;
  Sink sink_ = nullptr;
  void* user_ = nullptr;
  uint8_t hdr_[ZLOG_FRAME];
  size_t hdrHave_ = 0, dictOfs_ = 0;
  uint32_t left_ = 0, blocks_ = 0, damaged_ = 0;
  bool inBlock_ = false, bad_ = false, done_ = false, lost_ = false, stopped_ = false;
};
