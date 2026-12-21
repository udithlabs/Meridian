// The files the setup carries inside itself (see pack.py for the format). Read straight from the program's own resources.
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include "resource.h"
#include "inflate.h"
#include "song_lock.h"          // the packed files are locked with a key made from the song inside the setup (see song_engine.h)

struct PayloadEntry {
    std::string path;            // 'themes/halloween/theme.json'
    uint8_t group = 0;           // 0 always, 1 retired, 2 Halloween pack, 3 New Year pack, 4 Christmas pack
    bool deflated = false;
    uint32_t size = 0, stored = 0, crc = 0, offset = 0;
    uint64_t seed = 0;           // the keystream this file was locked with: song key x its place in the blob
    const uint8_t* data = nullptr;
};

struct Payload {
    static constexpr uint32_t kMaxEntrySize = 256u * 1024u * 1024u;
    std::vector<PayloadEntry> e;

    static bool validUtf8(const std::string& s) {
        size_t i = 0;
        while (i < s.size()) {
            const unsigned char c = (unsigned char)s[i];
            if (c < 0x80u) { ++i; continue; }
            if (c >= 0xC2u && c <= 0xDFu) {
                if (i + 1 >= s.size() || (((unsigned char)s[i + 1]) & 0xC0u) != 0x80u) return false;
                i += 2; continue;
            }
            if (c >= 0xE0u && c <= 0xEFu) {
                if (i + 2 >= s.size()) return false;
                const unsigned char c1 = (unsigned char)s[i + 1], c2 = (unsigned char)s[i + 2];
                if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) return false;
                if (c == 0xE0u && c1 < 0xA0u) return false;     // overlong
                if (c == 0xEDu && c1 >= 0xA0u) return false;    // UTF-16 surrogate
                i += 3; continue;
            }
            if (c >= 0xF0u && c <= 0xF4u) {
                if (i + 3 >= s.size()) return false;
                const unsigned char c1 = (unsigned char)s[i + 1], c2 = (unsigned char)s[i + 2], c3 = (unsigned char)s[i + 3];
                if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u || (c3 & 0xC0u) != 0x80u) return false;
                if (c == 0xF0u && c1 < 0x90u) return false;     // overlong
                if (c == 0xF4u && c1 > 0x8Fu) return false;     // > U+10FFFF
                i += 4; continue;
            }
            return false;
        }
        return true;
    }

    static bool isDosDeviceSegment(const std::string& seg) {
        size_t dot = seg.find('.');
        std::string stem = (dot == std::string::npos) ? seg : seg.substr(0, dot);
        while (!stem.empty() && stem.back() == ' ') stem.pop_back();
        for (char& c : stem) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
            stem == "CONIN$" || stem == "CONOUT$") return true;
        if (stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0) {
            if (stem.size() == 4 && stem[3] >= '1' && stem[3] <= '9') return true;
            // Windows RtlIsDosDeviceName_U also treats superscript ¹/²/³ (U+00B9/B2/B3 = UTF-8 C2 B9/B2/B3) as DOS devices
            if (stem.size() == 5 && (unsigned char)stem[3] == 0xC2u &&
                ((unsigned char)stem[4] == 0xB9u || (unsigned char)stem[4] == 0xB2u || (unsigned char)stem[4] == 0xB3u)) return true;
        }
        return false;
    }

    static std::string lowerAscii(std::string s) {
        for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        return s;
    }

    static std::wstring foldPathKey(const std::string& utf8) {
        if (utf8.empty()) return L"";
        int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), (int)utf8.size(), nullptr, 0);
        if (wn <= 0) return L"";
        std::wstring ws((size_t)wn, L'\0');
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), (int)utf8.size(), &ws[0], wn) != wn) return L"";
        int un = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, ws.data(), (int)ws.size(), nullptr, 0, nullptr, nullptr, 0);
        if (un > 0) {
            std::wstring up((size_t)un, L'\0');
            if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, ws.data(), (int)ws.size(), &up[0], un, nullptr, nullptr, 0) == un) return up;
        }
        for (wchar_t& c : ws) if (c >= L'a' && c <= L'z') c = (wchar_t)(c - L'a' + L'A');
        return ws;
    }

    static bool isReservedSetupControl(const std::string& rel) {
        const std::string low = lowerAscii(rel);
        static const char* const kSidecar = ".meridian-new";
        if (low.size() >= 13 && low.compare(low.size() - 13, 13, kSidecar) == 0) return true;
        return low == "uninstall.exe" || low == "meridian.scr" ||
               low == "meridian.exe.old" || low == "meridian.scr.old" || low == "uninstall.exe.old" ||
               low == "meridian.exe.new" || low == "meridian.scr.new" || low == "uninstall.exe.new" ||
               low.rfind(".meridian-", 0) == 0 ||
               low.rfind(".m-s-", 0) == 0 || low.rfind(".m-b-", 0) == 0;
    }

    static bool validRelPath(const std::string& p) {
        if (p.empty() || p[0] == '/' || p[0] == '\\' || !validUtf8(p)) return false;
        size_t segStart = 0;
        for (size_t i = 0; i <= p.size(); ++i) {
            if (i < p.size()) {
                const unsigned char ch = (unsigned char)p[i];
                if (ch == 0 || ch == '\\' || ch == ':' || ch < 0x20u ||
                    ch == '<' || ch == '>' || ch == '"' || ch == '|' || ch == '?' || ch == '*') return false;
            }
            if (i == p.size() || p[i] == '/') {
                const size_t segLen = i - segStart;
                if (segLen == 0) return false;
                const std::string seg = p.substr(segStart, segLen);
                if (seg == "." || seg == ".." || seg.back() == ' ' || seg.back() == '.') return false;
                if (isDosDeviceSegment(seg)) return false;
                segStart = i + 1;
            }
        }
        return true;
    }

    bool loadFromBuffer(const uint8_t* p, size_t n, uint64_t key) {
        if (!key || !p || n < 8 || memcmp(p, "MPK1", 4) != 0) return false;
        uint32_t count = 0; memcpy(&count, p + 4, 4);
        if (count > (n - 8) / 20) return false;
        size_t pos = 8;
        std::vector<PayloadEntry> v;
        std::vector<std::wstring> foldedPaths;
        v.reserve(count);
        foldedPaths.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            if (pos > n || n - pos < 2) return false;
            uint16_t pl = 0; memcpy(&pl, p + pos, 2); pos += 2;
            if (n - pos < (size_t)pl + 18) return false;
            PayloadEntry en; en.path.assign((const char*)p + pos, pl); pos += pl;
            if (!validRelPath(en.path) || isReservedSetupControl(en.path)) return false;
            const std::wstring keyPath = foldPathKey(en.path);
            if (keyPath.empty()) return false;
            for (const std::wstring& prev : foldedPaths) {
                if (keyPath == prev) return false;
                if (keyPath.size() > prev.size() && keyPath.compare(0, prev.size(), prev) == 0 && keyPath[prev.size()] == L'/') return false;
                if (prev.size() > keyPath.size() && prev.compare(0, keyPath.size(), keyPath) == 0 && prev[keyPath.size()] == L'/') return false;
            }
            foldedPaths.push_back(keyPath);
            en.group = p[pos];
            const uint8_t flags = p[pos + 1];
            if (en.group > 4 || (flags & ~1u) != 0) return false;
            en.deflated = (flags & 1) != 0; pos += 2;
            uint32_t off = 0; memcpy(&en.size, p + pos, 4); memcpy(&en.stored, p + pos + 4, 4); memcpy(&en.crc, p + pos + 8, 4); memcpy(&off, p + pos + 12, 4);
            pos += 16;
            if (en.size > kMaxEntrySize || (!en.deflated && en.stored != en.size)) return false;
            en.offset = off; en.seed = key ^ ((uint64_t)off * 0x9E3779B97F4A7C15ULL);
            en.data = (const uint8_t*)(uintptr_t)off;                      // fixed up below, once the table's end is known
            v.push_back(en);
        }
        for (auto& en : v) {
            const size_t off = (size_t)(uintptr_t)en.data;
            if (pos > n || off > n - pos || (size_t)en.stored > n - pos - off) return false;
            en.data = p + pos + off;
        }
        e.swap(v);
        return true;
    }

    // key: song::key(), the hash of the song inside this setup. Without the right one nothing unpacks (so the song cannot be removed from a built setup).
    bool load(uint64_t key) {
        if (!key) return false;
        HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_PAYLOAD), RT_RCDATA);
        if (!r) return false;
        HGLOBAL h = LoadResource(nullptr, r);
        const uint8_t* p = h ? (const uint8_t*)LockResource(h) : nullptr;
        size_t n = SizeofResource(nullptr, r);
        return loadFromBuffer(p, n, key);
    }

    // unpacks one file and checks its CRC. false: the setup file itself is damaged.
    static bool unpack(const PayloadEntry& en, std::vector<uint8_t>& out) {
        if (en.size > kMaxEntrySize) return false;
        if (!en.deflated && en.stored != en.size) return false;
        if (en.stored > 0 && !en.data) return false;
        out.assign(en.size, 0);
        std::vector<uint8_t> raw(en.data, en.data + en.stored);                 // (the resource is read-only: unlock a copy)
        songeng::scramble(raw.data(), raw.size(), en.seed);
        if (en.deflated) { if (!inflate::raw(raw.data(), raw.size(), out.data(), out.size())) return false; }
        else { if (en.size) memcpy(out.data(), raw.data(), en.size); }
        return crc::crc32(out.data(), out.size()) == en.crc;
    }
};
