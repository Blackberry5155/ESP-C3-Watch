// Reine Textfunktionen für ai.cpp, ohne Arduino, damit sie sich am PC prüfen lassen.
#pragma once
#include <stdint.h>
#include <string>

namespace aitext {

inline void utf8(std::string &out, uint32_t c)
{
    if (c < 0x80) out += (char)c;
    else if (c < 0x800) { out += (char)(0xC0 | c >> 6); out += (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { out += (char)(0xE0 | c >> 12); out += (char)(0x80 | (c >> 6 & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
    else { out += (char)(0xF0 | c >> 18); out += (char)(0x80 | (c >> 12 & 0x3F)); out += (char)(0x80 | (c >> 6 & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
}

inline uint32_t hex4(const std::string &s, size_t i)
{
    uint32_t v = 0;
    for (size_t k = i; k < i + 4 && k < s.size(); k++) {
        char c = s[k];
        v = v * 16 + (c >= '0' && c <= '9' ? c - '0' : ((c | 32) - 'a' + 10) & 15);
    }
    return v;
}

// Liest den String, dessen Anführungszeichen bei i steht; i steht danach hinter dem Ende
inline std::string jsonString(const std::string &s, size_t &i)
{
    std::string out;
    for (i++; i < s.size() && s[i] != '"'; i++) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) break;
        switch (s[i]) {
            case 'n': out += '\n'; break;
            case 't': out += ' '; break;
            case 'r': case 'b': case 'f': break;
            case 'u': {
                uint32_t c = hex4(s, i + 1);
                i += 4;
                if (c >= 0xD800 && c < 0xDC00 && i + 6 < s.size() && s[i + 1] == '\\' && s[i + 2] == 'u') {
                    c = 0x10000 + ((c - 0xD800) << 10) + (hex4(s, i + 3) - 0xDC00);
                    i += 6;
                }
                utf8(out, c);
                break;
            }
            default: out += s[i];
        }
    }
    if (i < s.size()) i++;
    return out;
}

// Hängt alle String-Werte mit diesem Schlüssel aneinander (egal wie tief), oder nur den ersten
inline std::string jsonValues(const std::string &s, const char *key, bool firstOnly = false)
{
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] != '"') { i++; continue; }
        std::string k = jsonString(s, i);
        size_t p = i;
        while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t')) p++;
        if (p >= s.size() || s[p] != ':') continue;           // war ein Wert
        i = p + 1;
        if (k != key) continue;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++;
        if (i < s.size() && s[i] == '"') { out += jsonString(s, i); if (firstOnly) return out; }
    }
    return out;
}

// Nur Zeichen behalten, die die Schrift der Uhr kennt; Markdown-Reste entfernen
inline std::string forDisplay(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size();) {
        uint8_t b = s[i];
        int n = b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 0;
        if (!n || i + n > s.size()) { i++; continue; }
        uint32_t c = n == 1 ? b : b & (0xFF >> (n + 1));
        for (int k = 1; k < n; k++) c = c << 6 | (s[i + k] & 0x3F);
        bool lineStart = out.empty() || out.back() == '\n';
        if (c == '*' && i + 1 < s.size() && s[i + 1] == '*') { i += 2; continue; }
        if ((c == '*' || c == '-') && lineStart && i + 1 < s.size() && s[i + 1] == ' ') c = 0x2022;
        if (c == '#' && lineStart) { while (i < s.size() && (s[i] == '#' || s[i] == ' ')) i++; continue; }
        if (c == 0x202F || c == 0x2009) c = ' ';              // schmale Leerzeichen
        bool known = c == '\n' || (c >= 32 && c < 127) || (c >= 160 && c < 256) || c == 0x2013 || c == 0x2014 ||
                     (c >= 0x2018 && c <= 0x201E && c != 0x201B) || c == 0x2022 || c == 0x2026 || c == 0x20AC;
        if (known) utf8(out, c);
        i += n;
    }
    size_t a = out.find_first_not_of(" \n"), z = out.find_last_not_of(" \n");
    return a == std::string::npos ? std::string() : out.substr(a, z - a + 1);
}

// Vorspann + Base64(Daten) + Nachspann stückweise liefern, damit die Aufnahme nicht doppelt im Speicher liegt
struct Body {
    std::string head, tail;
    const uint8_t *raw = nullptr;
    size_t rawLen = 0, pos = 0;

    size_t encoded() const { return (rawLen + 2) / 3 * 4; }
    size_t size() const { return head.size() + encoded() + tail.size(); }
    char at(size_t p) const
    {
        static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        if (p < head.size()) return head[p];
        p -= head.size();
        if (p >= encoded()) return tail[p - encoded()];
        size_t r = p / 4 * 3;
        uint32_t v = raw[r] << 16 | (r + 1 < rawLen ? raw[r + 1] << 8 : 0) | (r + 2 < rawLen ? raw[r + 2] : 0);
        int k = p % 4;
        return r + k > rawLen ? '=' : T[v >> (18 - 6 * k) & 63];
    }
    size_t read(char *buf, size_t n)
    {
        size_t i = 0;
        while (i < n && pos < size()) buf[i++] = at(pos++);
        return i;
    }
};

}  // namespace aitext
