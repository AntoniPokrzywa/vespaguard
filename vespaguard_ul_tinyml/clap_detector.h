// clap_detector.h – wykrywanie klasniecia: cechy ramki (FFT 512) + maly MLP (TinyML).
// Liczy dokladnie to samo co clap_train.py. Bez zadnych bibliotek.
#pragma once
#include <math.h>
#include <string.h>
#include <stdint.h>
#include "clap_model.h"

namespace clap {

constexpr int FS = 16000, N = 512, NB = N / 2, NF = 12;
constexpr float GATE_DB = 10.0f;
static const int EDGES[7] = {0, 250, 500, 1000, 2000, 4000, 8001};

struct FrameF { float e, crest, cen, flat, bands[6]; };

// --- FFT radix-2 (zespolone, w miejscu) ---
static void fft(float* re, float* im) {
  for (int i = 1, j = 0; i < N; i++) {
    int bit = N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= N; len <<= 1) {
    double ang = -2 * M_PI / len;
    for (int i = 0; i < N; i += len)
      for (int k = 0; k < len / 2; k++) {
        float wr = cosf(ang * k), wi = sinf(ang * k);
        float ur = re[i + k], ui = im[i + k];
        float vr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
        float vi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
        re[i + k] = ur + vr; im[i + k] = ui + vi;
        re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
      }
  }
}

static FrameF frameFeatures(const int16_t* s) {
  static float re[N], im[N], P[NB];
  FrameF F;
  double mean = 0; for (int i = 0; i < N; i++) mean += s[i]; mean /= N;
  double ms = 0, peak = 0;
  for (int i = 0; i < N; i++) {
    double x = s[i] - mean; ms += x * x; if (fabs(x) > peak) peak = fabs(x);
    re[i] = (float)(x * (0.5 - 0.5 * cos(2 * M_PI * i / N))); im[i] = 0;
  }
  ms = ms / N + 1e-12;
  F.e = 10 * log10(ms);
  F.crest = 20 * log10((peak + 1e-9) / sqrt(ms));
  fft(re, im);
  double tot = 0, cen = 0, slog = 0;
  for (int k = 1; k < NB; k++) { P[k] = re[k] * re[k] + im[k] * im[k]; tot += P[k]; cen += (double)k * FS / N * P[k]; slog += log10(P[k] + 1e-12); }
  tot += 1e-12;
  F.cen = cen / tot / 1000.0;
  F.flat = slog / (NB - 1) - log10((tot - 1e-12) / (NB - 1) + 1e-12);
  for (int b = 0; b < 6; b++) {
    double e = 0;
    for (int k = 1; k < NB; k++) { double f = (double)k * FS / N; if (f >= EDGES[b] && f < EDGES[b + 1]) e += P[k]; }
    F.bands[b] = 10 * log10(e / tot + 1e-9);
  }
  return F;
}

static float mlp(const float* v) {
  float z[NF], h1[16], h2[8];
  for (int i = 0; i < NF; i++) z[i] = (v[i] - CLAP_MU[i]) / CLAP_SD[i];
  for (int j = 0; j < 16; j++) { float a = CLAP_B1[j]; for (int i = 0; i < NF; i++) a += z[i] * CLAP_W1[i * 16 + j]; h1[j] = a > 0 ? a : 0; }
  for (int j = 0; j < 8; j++) { float a = CLAP_B2[j]; for (int i = 0; i < 16; i++) a += h1[i] * CLAP_W2[i * 8 + j]; h2[j] = a > 0 ? a : 0; }
  float a = CLAP_B3[0]; for (int i = 0; i < 8; i++) a += h2[i] * CLAP_W3[i];
  return 1.0f / (1.0f + expf(-a));
}

// Detektor strumieniowy: podajesz kolejne ramki 512 probek (16 kHz, ok. 32 ms).
// Zwraca prawdopodobienstwo klasniecia dla ramki sprzed 2 ramek (opoznienie ~64 ms), -1 gdy brak kandydata.
struct Detector {
  FrameF fr[4]; float bg[4]; int n = 0; float b = 0;
  float lastOnset = 0;  // do podgladu: ile dB ponad tlo
  float lastV[NF] = {};  // cechy ostatniego kandydata (do logow i douczania)
  float push(const int16_t* s) {
    FrameF F = frameFeatures(s);
    if (n == 0) b = F.e;
    int i = n % 4; fr[i] = F; bg[i] = b;
    b += (F.e < b + 6 ? 0.05f : 0.005f) * (F.e - b);
    n++;
    if (n < 4) return -1;
    const FrameF &p = fr[(n - 4) % 4], &c = fr[(n - 3) % 4], &nx = fr[(n - 2) % 4], &n2 = fr[(n - 1) % 4];
    float onset = c.e - bg[(n - 3) % 4];
    lastOnset = onset;
    if (onset < GATE_DB || c.e < p.e || c.e < nx.e) return -1;
    float v[NF] = {onset < 60 ? onset : 60, c.e - p.e, c.e - n2.e, c.crest, c.cen, c.flat,
                   c.bands[0], c.bands[1], c.bands[2], c.bands[3], c.bands[4], c.bands[5]};
    memcpy(lastV, v, sizeof v);
    return mlp(v);
  }
  int candidateFrame() const { return n - 3; }
};

}  // namespace clap
