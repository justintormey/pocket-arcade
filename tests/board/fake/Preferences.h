// The board, faked: named values and flash that can lose power at any step. The real NVS keeps a value whole, so here one put is one step.
#pragma once
#include <algorithm>
#include <map>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
using std::min;
struct PowerCut {};
extern int stepsLeft;                                // -1: the power stays on
extern bool nvsBroken;
bool lastStep();                                     // counts one step; true: the power goes in the middle of it
extern std::map<std::string, std::string> nvs;
struct Preferences {
  bool begin(const char *, bool) { return true; }
  void end() {}
  size_t getBytesLength(const char *k) { return nvs.count(k) ? nvs[k].size() : 0; }
  size_t getBytes(const char *k, void *to, size_t n) { memcpy(to, nvs[k].data(), n); return n; }
  size_t putBytes(const char *k, const void *v, size_t n) { if (nvsBroken) return 0; if (lastStep()) throw PowerCut(); nvs[k] = std::string((const char *)v, n); return n; }
  int getInt(const char *, int d) { return d; }
  void putInt(const char *, int) {}
};
struct { template <class... T> void printf(const char *, T...) {} void println(const char *) {} } Serial;
inline void delay(int) {}
