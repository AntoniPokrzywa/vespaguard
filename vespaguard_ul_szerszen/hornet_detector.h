// hornet_detector.h - wykrywanie szerszenia po dzwieku (TinyML na ESP32-S3, bez bibliotek).
// Liczy dokladnie to samo co train/feat.py:
//   ramki 2048 probek (16 kHz) co 1024 probki -> okno Hanna -> FFT -> widmo mocy,
//   co 16 ramek (~1 s): usrednione widmo -> 40 cech (profil harmonicznosci dla f0 85-320 Hz,
//   ksztalt widma w 12 pasmach, udzial pasma 60-2000 Hz, zmiennosc glosnosci) -> MLP 40-64-32-3.
// Klasy: 0 = inne, 1 = pszczola, 2 = szerszen.
#pragma once
#include <math.h>
#include <string.h>
#include <stdint.h>
#include "hornet_model.h"

namespace hornet {

constexpr int FS = 16000, N = 2048, HOP = 1024, NFR = 16, KMAX = 256, NF0 = 24, NB = 12;
constexpr int NFEAT = NF0 + 2 + NB + 2;   // 40: profil harmonicznosci (24) + 2 maksima + 12 pasm + 2 (wynik ablacji cech)
constexpr int FB = NF0 + 2;               // poczatek cech pasmowych
constexpr float DF = (float)FS / N;
constexpr float COMB_FMAX = 1400.0f;
static_assert(NFEAT == HM_IN, "liczba cech musi zgadzac sie z modelem");

static const char* const CLASS_NAME[3] = {"inne", "pszczola", "szerszen"};

struct Tables {
  float hann[N], cs[N / 2], sn[N / 2], f0[NF0], edges[NB + 1];
  void init() {
    for (int i = 0; i < N; i++) hann[i] = (float)(0.5 - 0.5 * cos(2 * M_PI * i / N));
    for (int k = 0; k < N / 2; k++) { cs[k] = (float)cos(2 * M_PI * k / N); sn[k] = (float)-sin(2 * M_PI * k / N); }
    for (int i = 0; i < NF0; i++) f0[i] = (float)(85.0 * pow(320.0 / 85.0, i / (double)(NF0 - 1)));
    for (int b = 0; b <= NB; b++) edges[b] = (float)(62.5 * pow(32.0, b / 12.0));
  }
};

// FFT radix-2 w miejscu, wspolczynniki z tablicy (szybko na ESP32)
static void fft(float* re, float* im, const Tables& T) {
  for (int i = 1, j = 0; i < N; i++) {
    int bit = N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= N; len <<= 1) {
    int step = N / len, half = len / 2;
    for (int i = 0; i < N; i += len)
      for (int k = 0; k < half; k++) {
        float wr = T.cs[k * step], wi = T.sn[k * step];
        int a = i + k, b = a + half;
        float vr = re[b] * wr - im[b] * wi, vi = re[b] * wi + im[b] * wr;
        re[b] = re[a] - vr; im[b] = im[a] - vi;
        re[a] += vr; im[a] += vi;
      }
  }
}

static inline float lint(const float* L, float f) {
  float pos = f / DF;
  int i = (int)floorf(pos);
  if (i >= KMAX) return L[KMAX];
  if (i < 0) return L[0];
  float fr = pos - i;
  return L[i] * (1 - fr) + L[i + 1] * fr;
}

// "harmonicznosc" dla f0: o ile dB prazki k*f0 wystaja ponad doliny miedzy nimi
static float comb(const float* L, float f0, int mstart) {
  float s = 0; int c = 0;
  for (int m = mstart; m * f0 <= COMB_FMAX; m++) {
    float f = m * f0, d = fminf(0.02f * f, 0.2f * f0);
    float pk = fmaxf(fmaxf(lint(L, f - d), lint(L, f)), lint(L, f + d));
    float v = 0.5f * (lint(L, (m - 0.5f) * f0) + lint(L, (m + 0.5f) * f0));
    s += pk - v; c++;
  }
  return c ? s / c : 0;
}

static float median24(const float* v) {
  float t[NF0]; memcpy(t, v, sizeof t);
  for (int i = 1; i < NF0; i++) { float x = t[i]; int j = i - 1; while (j >= 0 && t[j] > x) { t[j + 1] = t[j]; j--; } t[j + 1] = x; }
  return 0.5f * (t[NF0 / 2 - 1] + t[NF0 / 2]);
}

static void mlp(const float* v, float* out) {
  float z[HM_IN], h1[HM_H1], h2[HM_H2], o[HM_OUT];
  for (int i = 0; i < HM_IN; i++) z[i] = (v[i] - HM_MU[i]) / HM_SD[i];
  for (int j = 0; j < HM_H1; j++) { float a = HM_B1[j]; for (int i = 0; i < HM_IN; i++) a += z[i] * HM_W1[i * HM_H1 + j]; h1[j] = a > 0 ? a : 0; }
  for (int j = 0; j < HM_H2; j++) { float a = HM_B2[j]; for (int i = 0; i < HM_H1; i++) a += h1[i] * HM_W2[i * HM_H2 + j]; h2[j] = a > 0 ? a : 0; }
  float mx = -1e30f;
  for (int j = 0; j < HM_OUT; j++) { float a = HM_B3[j]; for (int i = 0; i < HM_H2; i++) a += h2[i] * HM_W3[i * HM_OUT + j]; o[j] = a; if (a > mx) mx = a; }
  float s = 0; for (int j = 0; j < HM_OUT; j++) { o[j] = expf(o[j] - mx); s += o[j]; }   // softmax
  for (int j = 0; j < HM_OUT; j++) out[j] = o[j] / s;
}

struct Detector {
  Tables T;
  float buf[N]; int fill = 0;       // ostatnie 2048 probek
  float re[N], im[N];
  double Pacc[N / 2]; float E[NFR]; int nfr = 0;
  float feat[NFEAT];
  float p[3] = {0, 0, 0};           // wynik ostatniego okna: inne / pszczola / szerszen
  float level = 0;                  // poziom 62-2000 Hz [dB] (do podgladu)
  uint32_t us_last = 0;             // czas liczenia cech+MLP [us] (ustawia wywolujacy)

  void begin() { T.init(); reset(); }
  void reset() { fill = 0; nfr = 0; memset(Pacc, 0, sizeof Pacc); }

  void frame() {
    double mean = 0; for (int i = 0; i < N; i++) mean += buf[i]; mean /= N;
    for (int i = 0; i < N; i++) { re[i] = (float)(buf[i] - mean) * T.hann[i]; im[i] = 0; }
    fft(re, im, T);
    double e = 0;
    for (int k = 0; k < N / 2; k++) {
      double P = (double)re[k] * re[k] + (double)im[k] * im[k];
      Pacc[k] += P;
      if (k >= 8 && k <= KMAX) e += P;
    }
    E[nfr++] = (float)(10 * log10(e + 1e-9));
  }

  void features() {
    static float L[KMAX + 1];
    static double Pavg[N / 2];   // static: nie na stosie (stos loop() ma tylko 8 kB)
    for (int k = 0; k < N / 2; k++) Pavg[k] = Pacc[k] / NFR;
    for (int k = 0; k <= KMAX; k++) L[k] = (float)(10 * log10(Pavg[k] + 1e-6));
    float c1[NF0], c2[NF0];
    for (int i = 0; i < NF0; i++) { c1[i] = comb(L, T.f0[i], 1); c2[i] = comb(L, T.f0[i], 2); }
    float m2 = median24(c2), x1 = -1e30f, x2 = -1e30f;
    for (int i = 0; i < NF0; i++) { feat[i] = c2[i] - m2; x1 = fmaxf(x1, c1[i]); x2 = fmaxf(x2, c2[i]); }
    feat[NF0] = x1; feat[NF0 + 1] = x2;
    float Eb[NB], Em = 0;
    for (int b = 0; b < NB; b++) {
      double s = 0;
      for (int k = 1; k <= KMAX; k++) { float f = k * DF; if (f >= T.edges[b] && f < T.edges[b + 1]) s += Pavg[k]; }
      Eb[b] = (float)(10 * log10(s + 1e-6)); Em += Eb[b];
    }
    Em /= NB;
    for (int b = 0; b < NB; b++) feat[FB + b] = Eb[b] - Em;
    double low = 0, all = 0;
    for (int k = 1; k < N / 2; k++) { all += Pavg[k]; if (k >= 8 && k <= KMAX) low += Pavg[k]; }
    feat[FB + NB] = (float)(10 * log10((low + 1e-6) / (all + 1e-6)));
    float em = 0; for (int j = 0; j < NFR; j++) em += E[j]; em /= NFR;
    float sd = 0; for (int j = 0; j < NFR; j++) sd += (E[j] - em) * (E[j] - em);
    feat[FB + NB + 1] = sqrtf(sd / NFR);
    level = (float)(10 * log10(low + 1e-9));
  }

  // Podaj kolejne probki (dowolna liczba). Zwraca true, gdy jest nowa decyzja (co ~1 s) w p[].
  bool push(const int16_t* s, int n) {
    bool ready = false;
    for (int i = 0; i < n; i++) {
      buf[fill++] = s[i];
      if (fill == N) {
        frame();
        memmove(buf, buf + HOP, (N - HOP) * sizeof(float));
        fill = N - HOP;
        if (nfr == NFR) {
          features();
          mlp(feat, p);
          nfr = 0; memset(Pacc, 0, sizeof Pacc);
          ready = true;
        }
      }
    }
    return ready;
  }
  int best() const { int b = 0; for (int j = 1; j < 3; j++) if (p[j] > p[b]) b = j; return b; }
};

}  // namespace hornet
