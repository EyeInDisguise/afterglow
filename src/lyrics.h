// Lyrics with times. Two formats exist, and lrclib.net has both:
//
//   LRC          [01:02.50]A line, or <01:02.50>word <01:03.10>by <01:03.40>word
//   Lyricsfile   a small piece of YAML that starts with "version:"
#pragma once
#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

struct Word {
    float start = 0, end = -1; // seconds; -1 until it is known
    std::string text;
};

struct Line {
    float start = 0, end = -1;
    std::string text;
    std::vector<Word> words; // empty when only the line has a time
};

namespace lyrics {

inline std::string trim(const std::string &s) {
    const char *SPACE = " \t\r\n";
    size_t from = s.find_first_not_of(SPACE);
    return from == std::string::npos ? "" : s.substr(from, s.find_last_not_of(SPACE) - from + 1);
}

/// A plain number and nothing else, of a size that makes sense.
inline std::optional<double> number(const std::string &text) {
    std::string s = trim(text);
    if (s.empty() || s.size() > 12 || s.find_first_not_of("+-.0123456789") != std::string::npos) return {};
    char *end;
    double v = std::strtod(s.c_str(), &end);
    if (*end) return {};
    return v;
}

/// Reads "mm:ss.xx" up to the closing bracket and moves i behind it.
inline std::optional<float> stamp(const std::string &s, size_t &i, char close) {
    size_t end = s.find(close, i), colon = s.find(':', i);
    if (end == std::string::npos || colon > end) return {};
    std::string seconds = s.substr(colon + 1, end - colon - 1);
    std::replace(seconds.begin(), seconds.end(), ':', '.'); // some files write mm:ss:xx
    size_t dot = seconds.find('.');
    if (dot != std::string::npos && (dot + 1 == seconds.size() || seconds.size() - dot > 4)) return {};
    auto m = number(s.substr(i, colon - i)), sec = number(seconds);
    if (!m || !sec || *m < 0 || *sec < 0) return {};
    i = end + 1;
    return float(*m * 60 + *sec);
}

inline std::vector<Line> readLrc(const std::vector<std::string> &rows) {
    std::vector<Line> out;
    float offset = 0;
    for (const std::string &row : rows) {
        std::vector<float> starts; // a chorus can have several
        size_t i = 0;
        while (i < row.size() && row[i] == '[') {
            size_t next = i + 1;
            if (auto t = stamp(row, next, ']')) {
                starts.push_back(*t);
            } else { // [ar:...], [offset:...] and so on
                size_t end = row.find(']', i);
                if (end == std::string::npos) break;
                if (row.compare(i, 8, "[offset:") == 0) offset = float(number(row.substr(i + 8, end - i - 8)).value_or(0)) / 1000;
                next = end + 1;
            }
            i = next;
        }
        if (starts.empty()) continue;

        Line line;
        while (i < row.size()) {
            size_t next = i + 1;
            if (row[i] == '<')
                if (auto t = stamp(row, next, '>')) {
                    if (!line.words.empty()) line.words.back().end = *t;
                    line.words.push_back({*t, -1, ""});
                    i = next;
                    continue;
                }
            line.text += row[i];
            if (!line.words.empty()) line.words.back().text += row[i];
            i++;
        }
        for (float t : starts) {
            line.start = t;
            out.push_back(line);
        }
    }
    for (Line &l : out) {
        l.start -= offset;
        for (Word &w : l.words) {
            w.start -= offset;
            if (w.end >= 0) w.end -= offset;
        }
    }
    return out;
}

inline void addUtf8(std::string &out, unsigned c) {
    if (c < 0x80) {
        out += char(c);
        return;
    }
    if (c < 0x800) {
        out += char(0xc0 | c >> 6);
    } else {
        out += char(0xe0 | c >> 12);
        out += char(0x80 | (c >> 6 & 63));
    }
    out += char(0x80 | (c & 63));
}

/// A YAML string: "with \" escapes", 'with '' doubled', or plain. Nothing if it has no end.
inline std::string unquote(const std::string &raw) {
    std::string s = trim(raw), out;
    if (s.empty() || (s[0] != '"' && s[0] != '\'')) return s;
    const char quote = s[0];
    for (size_t i = 1; i < s.size(); i++) {
        if (quote == '\'' && s.compare(i, 2, "''") == 0) {
            out += s[i++];
        } else if (s[i] == quote) {
            return out;
        } else if (quote == '"' && s[i] == '\\' && i + 1 < s.size()) {
            char c = s[++i];
            size_t digits = c == 'x' ? 2 : c == 'u' ? 4 : 0;
            if (digits) addUtf8(out, unsigned(std::strtoul(s.substr(i + 1, digits).c_str(), nullptr, 16)));
            else out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
            i += digits;
        } else {
            out += s[i];
        }
    }
    return "";
}

/// Only what these files use: "lines:", a list with fields, and in it "words:", another list.
inline std::vector<Line> readLyricsfile(const std::vector<std::string> &rows) {
    std::vector<Line> out;
    bool inLines = false, inWords = false;
    size_t lineIndent = 0, wordIndent = 0;
    for (const std::string &row : rows) {
        size_t indent = row.find_first_not_of(' ');
        if (indent == std::string::npos || row[indent] == '#') continue;
        if (!inLines) {
            inLines = row.compare(0, 6, "lines:") == 0;
            continue;
        }
        const bool isNew = row.compare(indent, 2, "- ") == 0;
        if (indent == 0 && !isNew) break; // the next part of the file
        if (isNew && inWords && indent > lineIndent) {
            out.back().words.push_back({-1, -1, ""});
            wordIndent = indent;
        } else if (isNew) {
            out.push_back({-1, -1, "", {}});
            lineIndent = indent;
            inWords = false;
        } else if (inWords && indent <= wordIndent && !out.back().words.empty()) {
            inWords = false; // back in the fields of the line
        }
        if (out.empty()) continue;

        size_t from = isNew ? indent + 2 : indent, colon = row.find(':', from);
        if (colon == std::string::npos) continue;
        const std::string key = trim(row.substr(from, colon - from)), value = row.substr(colon + 1);
        const bool forWord = inWords && !out.back().words.empty();
        float &start = forWord ? out.back().words.back().start : out.back().start;
        float &end = forWord ? out.back().words.back().end : out.back().end;
        std::string &text = forWord ? out.back().words.back().text : out.back().text;
        if (key == "words") inWords = true;
        else if (key == "start_ms") start = float(number(value).value_or(-1000) / 1000);
        else if (key == "end_ms") end = float(number(value).value_or(-1000) / 1000);
        else if (key == "text") text = unquote(value);
    }
    std::erase_if(out, [](const Line &l) { return l.start < 0; });
    return out;
}

} // namespace lyrics

inline std::vector<Line> readLyrics(const std::string &file) {
    std::vector<std::string> rows(1);
    for (char c : file) {
        if (c == '\n') rows.emplace_back();
        else if (c != '\r') rows.back() += c;
    }
    auto lines = rows[0].compare(0, 8, "version:") == 0 ? lyrics::readLyricsfile(rows) : lyrics::readLrc(rows);

    std::stable_sort(lines.begin(), lines.end(), [](const Line &a, const Line &b) { return a.start < b.start; });
    for (size_t i = 0; i < lines.size(); i++) { // what has no end lasts until the next one starts
        Line &l = lines[i];
        l.text = lyrics::trim(l.text);
        if (l.end < 0) l.end = i + 1 < lines.size() ? lines[i + 1].start : l.start + 5;
        for (size_t k = 0; k < l.words.size(); k++) {
            Word &w = l.words[k];
            w.text = lyrics::trim(w.text);
            if (w.end < 0) w.end = k + 1 < l.words.size() ? l.words[k + 1].start : l.end;
        }
        std::erase_if(l.words, [](const Word &w) { return w.text.empty() || w.start < 0; });
    }
    return lines;
}

/// The line of this moment, or -1 before the first one.
inline int lineAt(const std::vector<Line> &lines, float t) {
    auto next = std::upper_bound(lines.begin(), lines.end(), t, [](float time, const Line &l) { return time < l.start; });
    return int(next - lines.begin()) - 1;
}

/// How far the line has been sung, in bytes of its text.
inline float sungBytes(const Line &line, float t) {
    const float all = float(line.text.size());
    if (t <= line.start) return 0;
    if (t >= line.end) return all;
    if (line.words.empty()) { // a guess: evenly, and done a little before the end
        float seconds = std::min((line.end - line.start) * .85f, 6.f);
        return std::min((t - line.start) / seconds, 1.f) * all;
    }
    size_t done = 0;
    for (const Word &w : line.words) {
        size_t at = line.text.find(w.text, done);
        if (at == std::string::npos) continue;
        if (t < w.start) break;
        if (t < w.end) return float(at) + (t - w.start) / (w.end - w.start) * float(w.text.size());
        done = at + w.text.size();
    }
    return float(done);
}
