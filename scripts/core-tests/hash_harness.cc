#include <cstdio>
#include <cmath>
#include <vector>
#include "third_party/blink/public/common/bb/bb_profile.h"
namespace blink::bb {
#include "pure.inc"
}
using namespace blink::bb;
static int PopCount(uint32_t x){int c=0;while(x){c+=x&1;x>>=1;}return c;}
int main() {
  int fail = 0;
  // 1. determinism
  for (uint64_t v = 0; v < 100000; ++v) {
    if (Hash32(42, kSaltCanvas, v) != Hash32(42, kSaltCanvas, v)) fail++;
  }
  // known-value pin (regression guard against accidental edits)
  std::printf("Hash32(0,0,0)=%08x Hash32(1,CANV,0)=%08x Hash32(1,CANV,1)=%08x Hash32(1,CANV,0x100000000)=%08x\n",
              Hash32(0,0,0), Hash32(1,kSaltCanvas,0), Hash32(1,kSaltCanvas,1), Hash32(1,kSaltCanvas,0x100000000ull));
  // 2. UnitNoise range, mean, chi-square on 16 buckets over 1M samples
  const int N = 1000000; const int B = 16;
  std::vector<int> bins(B, 0); double sum = 0, mn = 2, mx = -2;
  for (int i = 0; i < N; ++i) {
    double u = UnitNoise(3141592653u, kSaltRects, (uint64_t)i);
    if (u < -1.0 || u >= 1.0) fail++;
    sum += u; mn = std::fmin(mn, u); mx = std::fmax(mx, u);
    int b = (int)((u + 1.0) * 0.5 * B); if (b >= B) b = B - 1; bins[b]++;
  }
  double chi = 0, e = (double)N / B; for (int c : bins) chi += (c - e) * (c - e) / e;
  std::printf("mean=%.5f min=%.6f max=%.6f chi2(15 dof)=%.2f (p=0.001 limit 37.7)\n", sum / N, mn, mx, chi);
  if (chi > 37.7 || std::fabs(sum / N) > 0.01) fail++;
  // 3. different seeds differ; different salts differ
  int same_seed = 0, same_salt = 0;
  for (uint64_t v = 0; v < 100000; ++v) {
    same_seed += Hash32(1, kSaltCanvas, v) == Hash32(2, kSaltCanvas, v);
    same_salt += Hash32(1, kSaltCanvas, v) == Hash32(1, kSaltAudio, v);
  }
  std::printf("collisions across seeds=%d across salts=%d (expect ~0 of 100000)\n", same_seed, same_salt);
  if (same_seed > 3 || same_salt > 3) fail++;
  // 4. avalanche: flip one input bit -> ~16 output bits flip
  double tot = 0; int cnt = 0;
  for (uint64_t v = 0; v < 20000; ++v) for (int bit = 0; bit < 64; bit += 7) {
    uint32_t a = Hash32(7, kSaltFonts, v), b = Hash32(7, kSaltFonts, v ^ (1ull << bit));
    tot += PopCount(a ^ b); cnt++;
  }
  std::printf("avalanche mean flipped bits=%.3f (ideal 16)\n", tot / cnt);
  if (std::fabs(tot / cnt - 16.0) > 0.5) fail++;
  // 5. seed 0 / value 0 not a fixed point
  if (Hash32(0, 0, 0) == 0) fail++;
  // 6. distinct 64-bit values with equal low word differ
  if (Hash32(1, 1, 5) == Hash32(1, 1, 5 + (1ull << 32))) fail++;
  std::printf(fail ? "FAIL (%d)\n" : "PASS\n", fail);
  return fail != 0;
}
