#include "../src/lyrics.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int failures = 0;

static void check(bool cond, const char *expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++failures;
    }
}

static bool near(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)
#define CHECK_NEAR(a, b) check(near((a), (b)), #a " ~= " #b, __LINE__)

static const char *kYamlExample =
    "version: \"1.0\"\n"
    "metadata:\n"
    "  title: Made Up\n"
    "  duration_ms: 213560\n"
    "lines:\n"
    "- text: \"We've no umbrella today \"\n"
    "  start_ms: 18834\n"
    "  end_ms: 22088\n"
    "  words:\n"
    "  - text: \"We've \"\n"
    "    start_ms: 18834\n"
    "    end_ms: 19086\n"
    "  - text: \"no \"\n"
    "    start_ms: 19086\n"
    "    end_ms: 19336\n"
    "- text: Plain unquoted text\n"
    "  start_ms: 22820\n"
    "  end_ms: 26000\n"
    "plain: |\n"
    "  - text: should not be read\n"
    "    start_ms: 30000\n";

static void test_empty_and_garbage() {
    CHECK(readLyrics("").empty());
    CHECK(readLyrics("just some random text").empty());
    CHECK(readLyrics("version: \"1.0\"\n").empty());
    auto broken = readLyrics("version: \"1.0\"\nlines:\n- text: \"unclosed\n  start_ms: 1000\n");
    CHECK(broken.size() == 1 && broken[0].text.empty()); // a pause
    CHECK(readLyrics("\xFF\xFE\x00\x01garbage").empty());
    CHECK(readLyrics("[999999999999999999999999999:00.00]huge").empty());
    CHECK(readLyrics("version: \"1.0\"\nlines:\n- text: huge\n  start_ms: 999999999999999999999999\n").empty());
    CHECK(readLyrics("[00:10.1234]too many frac digits").empty());
    CHECK(readLyrics("[00:10.]no frac digits").empty());
    CHECK(lineAt({}, 1.0f) == -1);
}

static void test_yaml_example() {
    auto lines = readLyrics(kYamlExample);
    CHECK(lines.size() == 2);
    if (lines.size() != 2) return;

    CHECK(lines[0].text == "We've no umbrella today");
    CHECK_NEAR(lines[0].start, 18.834f);
    CHECK_NEAR(lines[0].end, 22.088f);
    CHECK(lines[0].words.size() == 2);
    if (lines[0].words.size() == 2) {
        CHECK(lines[0].words[0].text == "We've");
        CHECK_NEAR(lines[0].words[0].start, 18.834f);
        CHECK_NEAR(lines[0].words[0].end, 19.086f);
        CHECK(lines[0].words[1].text == "no");
        CHECK_NEAR(lines[0].words[1].start, 19.086f);
        CHECK_NEAR(lines[0].words[1].end, 19.336f);
    }

    CHECK(lines[1].text == "Plain unquoted text");
    CHECK_NEAR(lines[1].start, 22.820f);
    CHECK_NEAR(lines[1].end, 26.000f);
    CHECK(lines[1].words.empty());
}

static void test_yaml_indented_and_escapes() {
    const std::string doc =
        "version: 1.0\r\n"
        "lines:\r\n"
        "  - text: \"A \\\"q\\\" \\\\ \\n\\t \\xE4 \\u00F6 \\u65E5\\u672C\\u8A9E \"\r\n"
        "    start_ms: 2000\r\n"
        "    unknown_key: 123\r\n"
        "    words:\r\n"
        "    - text: \"A\"\r\n"
        "      start_ms: 2000\r\n"
        "      end_ms: 2500\r\n"
        "  - text: 'It''s fine'\r\n"
        "    start_ms: 1000\r\n"
        "  - text: \"\"\r\n"
        "    start_ms: 4000\r\n";

    auto lines = readLyrics(doc);
    CHECK(lines.size() == 3);
    if (lines.size() != 3) return;

    // Sorted by start.
    CHECK(lines[0].text == "It's fine");
    CHECK_NEAR(lines[0].start, 1.0f);
    CHECK_NEAR(lines[0].end, 2.0f); // next line start

    CHECK(lines[1].text == "A \"q\" \\ \n\t \xC3\xA4 \xC3\xB6 \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E");
    CHECK_NEAR(lines[1].start, 2.0f);
    CHECK_NEAR(lines[1].end, 4.0f); // next line start
    CHECK(lines[1].words.size() == 1);
    CHECK(lines[1].words[0].text == "A");

    // Empty line kept as a pause; last missing end is start + 5.
    CHECK(lines[2].text.empty());
    CHECK_NEAR(lines[2].start, 4.0f);
    CHECK_NEAR(lines[2].end, 9.0f);
}

static void test_lrc_formats_and_offset() {
    const std::string lrc =
        "[ar:Artist Name]\r\n"
        "[ti:Song]\r\n"
        "[offset:+250]\r\n"
        "[00:10.5]Ten point five\r\n"
        "[00:05.00][00:20:50]Chorus\r\n"
        "[00:08.123]Three digits\r\n"
        "[00:02]No fraction\r\n"
        "[00:15.00]\r\n"
        "[00:12.00]<00:12.00>Hello <00:12.50>world<00:13.00>\r\n"
        "[00:25.00]\xC3\xBCmlaut \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\r\n";

    auto lines = readLyrics(lrc);
    CHECK(lines.size() == 8);
    if (lines.size() != 8) return;

    CHECK(lines[0].text == "No fraction");
    CHECK_NEAR(lines[0].start, 1.75f);
    CHECK_NEAR(lines[0].end, 4.75f);

    CHECK(lines[1].text == "Chorus");
    CHECK_NEAR(lines[1].start, 4.75f);

    CHECK(lines[2].text == "Three digits");
    CHECK_NEAR(lines[2].start, 7.873f);

    CHECK(lines[3].text == "Ten point five");
    CHECK_NEAR(lines[3].start, 10.25f);

    CHECK(lines[4].text == "Hello world");
    CHECK_NEAR(lines[4].start, 11.75f);
    CHECK_NEAR(lines[4].end, 14.75f);
    CHECK(lines[4].words.size() == 2);
    if (lines[4].words.size() == 2) {
        CHECK(lines[4].words[0].text == "Hello");
        CHECK_NEAR(lines[4].words[0].start, 11.75f);
        CHECK_NEAR(lines[4].words[0].end, 12.25f);
        CHECK(lines[4].words[1].text == "world");
        CHECK_NEAR(lines[4].words[1].start, 12.25f);
        CHECK_NEAR(lines[4].words[1].end, 12.75f);
    }

    CHECK(lines[5].text.empty());
    CHECK_NEAR(lines[5].start, 14.75f);

    CHECK(lines[6].text == "Chorus");
    CHECK_NEAR(lines[6].start, 20.25f);

    CHECK(lines[7].text == "\xC3\xBCmlaut \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E");
    CHECK_NEAR(lines[7].start, 24.75f);
    CHECK_NEAR(lines[7].end, 29.75f);

        CHECK(lineAt(lines, 0.0f) == -1);
    CHECK(lineAt(lines, 1.75f) == 0);
    CHECK(lineAt(lines, 4.74f) == 0);
    CHECK(lineAt(lines, 4.75f) == 1);
    CHECK(lineAt(lines, 100.0f) == 7);
}

static void test_lrc_negative_offset() {
    const std::string lrc =
        "[offset:-500]\n"
        "[00:01.00]Later\n";
    auto lines = readLyrics(lrc);
    CHECK(lines.size() == 1);
    if (lines.size() == 1) {
        CHECK_NEAR(lines[0].start, 1.5f);
        CHECK_NEAR(lines[0].end, 6.5f);
    }
}

static void test_stable_sort() {
    const std::string lrc =
        "[00:05.00]First\n"
        "[00:05.00]Second\n"
        "[00:05.00]Third\n";
    auto lines = readLyrics(lrc);
    CHECK(lines.size() == 3);
    if (lines.size() == 3) {
        CHECK(lines[0].text == "First");
        CHECK(lines[1].text == "Second");
        CHECK(lines[2].text == "Third");
    }
}

static void test_sung() {
    // Without words: 85% capped at 6s.
    Line short_line{10.0f, 14.0f, "abcd", {}}; // 85% of 4s = 3.4s
    CHECK_NEAR(sungBytes(short_line, 9.0f), 0.0f);
    CHECK_NEAR(sungBytes(short_line, 10.0f), 0.0f);
    CHECK_NEAR(sungBytes(short_line, 11.7f), 2.0f);
    CHECK_NEAR(sungBytes(short_line, 13.4f), 4.0f);
    CHECK_NEAR(sungBytes(short_line, 14.0f), 4.0f);
    CHECK_NEAR(sungBytes(short_line, 20.0f), 4.0f);

    Line long_line{0.0f, 10.0f, "0123456789", {}}; // 85% of 10s = 8.5s -> capped at 6s
    CHECK_NEAR(sungBytes(long_line, 3.0f), 5.0f);
    CHECK_NEAR(sungBytes(long_line, 6.0f), 10.0f);

    // With words, including multibyte UTF-8.
    Line utf8_line{0.0f, 5.0f, "\xC3\xA4 \xE6\x97\xA5\xE6\x9C\xAC", {}};
    // "\xC3\xA4" is bytes [0, 2), " " is [2, 3), "\xE6\x97\xA5\xE6\x9C\xAC" is bytes [3, 9).
    utf8_line.words.push_back({1.0f, 2.0f, "\xC3\xA4"});
    utf8_line.words.push_back({3.0f, 4.0f, "\xE6\x97\xA5\xE6\x9C\xAC"});

    CHECK_NEAR(sungBytes(utf8_line, 0.0f), 0.0f);
    CHECK_NEAR(sungBytes(utf8_line, 0.5f), 0.0f);
    CHECK_NEAR(sungBytes(utf8_line, 1.5f), 1.0f);
    CHECK_NEAR(sungBytes(utf8_line, 2.0f), 2.0f);
    CHECK_NEAR(sungBytes(utf8_line, 2.5f), 2.0f); // between words stays at previous end
    CHECK_NEAR(sungBytes(utf8_line, 3.5f), 6.0f); // 3 + 0.5 * 6
    CHECK_NEAR(sungBytes(utf8_line, 4.5f), 9.0f);
    CHECK_NEAR(sungBytes(utf8_line, 5.0f), 9.0f);
}

static void test_truncated_every_byte() {
    std::string ex(kYamlExample);
    for (size_t i = 0; i <= ex.size(); ++i) {
        auto lines = readLyrics(ex.substr(0, i));
        for (const Line &l : lines) {
            (void)sungBytes(l, l.start);
            (void)sungBytes(l, l.end);
        }
    }

    const std::string lrc =
        "[offset:+100]\n"
        "[00:01.00]<00:01.00>Hello <00:01.50>world\n"
        "[00:02.00][00:03.00]\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\n";
    for (size_t i = 0; i <= lrc.size(); ++i) {
        auto lines = readLyrics(lrc.substr(0, i));
        for (const Line &l : lines) {
            (void)sungBytes(l, l.start);
            (void)sungBytes(l, l.end);
        }
    }
}

int main() {
    test_empty_and_garbage();
    test_yaml_example();
    test_yaml_indented_and_escapes();
    test_lrc_formats_and_offset();
    test_lrc_negative_offset();
    test_stable_sort();
    test_sung();
    test_truncated_every_byte();
    if (!failures) std::puts("lyrics: ok");
    return failures ? 1 : 0;
}
