#include <cstdio>
#include <vector>
#include <chrono>
#include "../vespaguard_ul_szerszen/hornet_detector.h"
static hornet::Detector det;
int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); std::vector<int16_t> x; int16_t b[512]; size_t n;
  while ((n = fread(b, 2, 512, f)) > 0) x.insert(x.end(), b, b + n);
  det.begin();
  for (size_t i = 0; i + 512 <= x.size(); i += 512)
    if (det.push(&x[i], 512)) printf("%.4f %.4f %.4f\n", det.p[0], det.p[1], det.p[2]);
}
