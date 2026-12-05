// HTTPClient.h — a stand-in that answers BBS addresses with files from UI_BBS_DIR.
#pragma once
#include "Arduino.h"
#include "SD.h"
#include "WiFiClientSecure.h"
enum { HTTPC_STRICT_FOLLOW_REDIRECTS = 1 };
class HTTPClient {
public:
    void setTimeout(int) {}
    void setFollowRedirects(int) {}
    void setUserAgent(const char *) {}
    bool begin(WiFiClientSecure &, const char *url) { u = url; return true; }
    int GET();
    int writeToStream(File *f);
    int getSize() { return -1; }                    // (as a chunked answer: writeToStream does it)
    struct Stream { int available() { return 0; } int readBytes(uint8_t *, int) { return 0; } };
    Stream *getStreamPtr() { return nullptr; }
    bool connected() { return false; }
    void end() {}
    static String errorToString(int c) { return String("error ") + String(c); }
    std::string u, file;
};
