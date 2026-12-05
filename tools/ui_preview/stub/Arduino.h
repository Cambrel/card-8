// Arduino.h — just enough Arduino for the menus to run on a PC (tools/ui_preview).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using std::max;
using std::min;

uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
#define MALLOC_CAP_DMA 1
#define MALLOC_CAP_INTERNAL 2
#define heap_caps_malloc(n, caps) malloc(n)
#define heap_caps_free(p) free(p)
#define pdMS_TO_TICKS(x) (x)
inline void vTaskDelay(uint32_t) {}
// a task runs to its end at once (the preview has one thread: a page read in the background is simply there)
typedef void *TaskHandle_t;
typedef int BaseType_t;
#define pdPASS 1
inline BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *), const char *, uint32_t, void *arg, int, TaskHandle_t *, int) { fn(arg); return pdPASS; }
inline void vTaskDelete(TaskHandle_t) {}
template <class T, class L, class H> T constrain(T v, L lo, H hi) { return v < lo ? (T)lo : v > hi ? (T)hi : v; }

class String {
public:
    std::string s;
    String() {}
    String(const char *c) : s(c ? c : "") {}
    String(const std::string &x) : s(x) {}
    String(char c) : s(1, c) {}
    String(int v) : s(std::to_string(v)) {}
    String(unsigned v) : s(std::to_string(v)) {}
    String(long v) : s(std::to_string(v)) {}
    String(unsigned long v) : s(std::to_string(v)) {}
    const char *c_str() const { return s.c_str(); }
    unsigned length() const { return (unsigned)s.size(); }
    String substring(unsigned a) const { return a >= s.size() ? String() : String(s.substr(a)); }
    String substring(unsigned a, unsigned b) const { if (a >= s.size() || b <= a) return String(); return String(s.substr(a, b - a)); }
    int indexOf(const char *t) const { auto p = s.find(t); return p == std::string::npos ? -1 : (int)p; }
    int indexOf(char c) const { auto p = s.find(c); return p == std::string::npos ? -1 : (int)p; }
    int indexOf(char c, int from) const { auto p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
    int lastIndexOf(char c) const { auto p = s.rfind(c); return p == std::string::npos ? -1 : (int)p; }
    int lastIndexOf(char c, unsigned from) const { auto p = s.rfind(c, from); return p == std::string::npos ? -1 : (int)p; }
    bool endsWith(const String &t) const { return s.size() >= t.s.size() && s.compare(s.size() - t.s.size(), t.s.size(), t.s) == 0; }
    bool startsWith(const char *t) const { return s.rfind(t, 0) == 0; }
    void toLowerCase() { for (auto &c : s) c = (char)tolower((unsigned char)c); }
    void replace(char a, char b) { for (auto &c : s) if (c == a) c = b; }
    void replace(const char *a, const char *b) { std::string A = a, B = b; size_t p = 0; while ((p = s.find(A, p)) != std::string::npos) { s.replace(p, A.size(), B); p += B.size(); } }
    void trim() { while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back(); size_t i = 0; while (i < s.size() && isspace((unsigned char)s[i])) i++; s.erase(0, i); }
    void remove(unsigned i) { if (i < s.size()) s.erase(i); }
    char operator[](unsigned i) const { return s[i]; }
    String &operator+=(const String &o) { s += o.s; return *this; }
    String &operator+=(const char *o) { s += o; return *this; }
    String &operator+=(char c) { s += c; return *this; }
    bool operator==(const String &o) const { return s == o.s; }
    bool operator!=(const String &o) const { return s != o.s; }
    bool operator<(const String &o) const { return s < o.s; }
};
inline String operator+(const String &a, const String &b) { return String(a.s + b.s); }
inline String operator+(const String &a, const char *b) { return String(a.s + b); }
inline String operator+(const char *a, const String &b) { return String(std::string(a) + b.s); }
inline String operator+(const String &a, char b) { return String(a.s + b); }
