// Compat.cpp — see Compat.h.
#include "Compat.h"

#include <SD.h>
#include <vector>

#include "Board.h"
#include "Config.h"

extern "C" {
#include "bbs.h"
}

namespace compat {

namespace {

struct Failed {
    String path;
    String reason;
};
std::vector<Failed> s_failed;
std::vector<String> s_upper;      // carts seen reaching for RAM 0x8000-0xffff
bool s_showAll;

void readLines(const char *file, void (*each)(const String &line))
{
    File t = SD.open(file);
    if (!t) return;
    while (t.available()) {
        String line = t.readStringUntil('\n');
        line.trim();
        if (line.length()) each(line);
    }
    t.close();
}

}  // namespace

void load()
{
    s_failed.clear();
    s_upper.clear();
    if (!board::sdReady()) return;
    for (const char *old : cfg::OLD_LISTS)        // earlier versions' lists: forgotten
        if (SD.exists(old)) SD.remove(old);
    readLines(cfg::HIDDEN, [](const String &line) {
        int tab = line.indexOf('\t');
        if (tab > 0) s_failed.push_back({line.substring(0, tab), line.substring(tab + 1)});
    });
    readLines(cfg::UPPER, [](const String &line) { s_upper.push_back(line); });
}

Info forPath(const String &path)
{
    for (const auto &f : s_failed)
        if (f.path == path)
            return {true, f.reason == "memory" ? "Ran out of memory" : "Stops with an error"};
    return {false, ""};
}

Info forLid(const char *lid)
{
    char fn[96];
    bbs_file_name(fn, sizeof fn, lid);            // where Splore saves it
    return forPath(String(cfg::BBS) + "/" + fn);
}

void remember(const String &path, const char *reason)
{
    for (const auto &f : s_failed) if (f.path == path) return;
    s_failed.push_back({path, reason});
    if (!board::sdReady()) return;
    SD.mkdir(cfg::DIR);
    SD.mkdir(cfg::CACHE);
    File t = SD.open(cfg::HIDDEN, FILE_APPEND);
    if (t) { t.print(path); t.print('\t'); t.println(reason); t.close(); }
}

bool usesUpper(const String &path)
{
    for (const auto &p : s_upper) if (p == path) return true;
    return false;
}

void rememberUpper(const String &path)
{
    if (usesUpper(path)) return;
    s_upper.push_back(path);
    if (!board::sdReady()) return;
    SD.mkdir(cfg::DIR);
    SD.mkdir(cfg::CACHE);
    File u = SD.open(cfg::UPPER, FILE_APPEND);
    if (u) { u.println(path); u.close(); }
}

bool showAll() { return s_showAll; }
void toggleShowAll() { s_showAll = !s_showAll; }

}  // namespace compat
