// Preferences.h — a stand-in kept in memory.
#pragma once
#include <cstdint>
#include "Arduino.h"
#include <map>
class Preferences {
public:
    bool begin(const char *ns, bool = false) { n = ns; return true; }
    void end() {}
    String getString(const char *k, const char *d) { auto it = store()[n + k]; return it.size() ? String(it) : String(d); }
    void putString(const char *k, const String &v) { store()[n + k] = v.s; }
    void remove(const char *k) { store().erase(n + k); }
    uint16_t getUShort(const char *k, uint16_t d) { auto it = store()[n + k]; return it.size() ? (uint16_t)std::stoi(it) : d; }
    void putUShort(const char *k, uint16_t v) { store()[n + k] = std::to_string(v); }
    bool getBool(const char *k, bool d) { auto it = store()[n + k]; return it.size() ? it == "1" : d; }
    void putBool(const char *k, bool v) { store()[n + k] = v ? "1" : "0"; }
    static std::map<std::string, std::string> &store() { static std::map<std::string, std::string> m; return m; }
    std::string n;
};
