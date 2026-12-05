// SD.h — a stand-in backed by a folder on the PC (UI_SD_ROOT).
#pragma once
#include "Arduino.h"
#include <dirent.h>
#include <vector>
#define FILE_WRITE "w"
#define FILE_APPEND "a"
class File {
public:
    File() {}
    explicit operator bool() const { return ok; }
    bool isDirectory() const { return dir; }
    File openNextFile();
    const char *name() const { return nm.c_str(); }
    int available();
    String readStringUntil(char c);
    void println(const String &s);
    void print(const String &s);
    void print(char c);
    size_t write(const uint8_t *b, size_t n) { return f ? fwrite(b, 1, n, f) : 0; }
    void close();
    bool ok = false, dir = false;
    std::string path, nm;
    std::vector<std::string> entries;
    size_t next = 0;
    FILE *f = nullptr;
};
struct SD_t {
    File open(const String &p, const char *mode = "r");
    bool mkdir(const String &p);
    bool exists(const String &p);
    bool remove(const String &p);
    bool rename(const String &a, const String &b);
};
extern SD_t SD;
