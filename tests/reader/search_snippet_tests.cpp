// The words shown around a search match must read as they do in the document.
#include "app/reader/SearchSnippet.h"

#include <iostream>
#include <stdexcept>
#include <string>

using atlas::app::searchSnippet;

namespace {

void expect(const QString& actual, const QString& wanted, const std::string& what) {
    if (actual != wanted)
        throw std::runtime_error(what + ": got \"" + actual.toStdString() + "\", wanted \"" + wanted.toStdString() + "\"");
}

void require(bool condition, const std::string& what) {
    if (!condition) throw std::runtime_error(what);
}

void insideAWord() {
    const auto s = searchSnippet(QStringLiteral("Atlas fixture page 2"), 15, 2); // "ag"
    expect(s.before, QStringLiteral("Atlas fixture p"), "before");
    expect(s.match, QStringLiteral("ag"), "match");
    expect(s.after, QStringLiteral("e 2"), "after");
}

void wholeWordKeepsItsSpaces() {
    const auto s = searchSnippet(QStringLiteral("one\n two  three"), 5, 3);
    expect(s.before + s.match + s.after, QStringLiteral("one two three"), "spaces as in the document");
}

void contextStartsAndEndsAtWholeWords() {
    const QString text = QStringLiteral("abcdefghij klmnopqrst uvwxyzabcd efghijklmn HIT abcdefghij klmnopqrst uvwxyzabcd efghijklmn");
    const auto s = searchSnippet(text, text.indexOf(QStringLiteral("HIT")), 3);
    expect(s.before, QStringLiteral("klmnopqrst uvwxyzabcd efghijklmn "), "start of the context");
    expect(s.after, QStringLiteral(" abcdefghij klmnopqrst uvwxyzabcd"), "end of the context");
}

void edgesOfThePage() {
    const auto first = searchSnippet(QStringLiteral("word next"), 0, 4);
    expect(first.before, QString{}, "nothing before the first word");
    const auto last = searchSnippet(QStringLiteral("next word"), 5, 4);
    expect(last.after, QString{}, "nothing after the last word");
    (void)searchSnippet(QStringLiteral("abc"), 9, 9); // out of range is empty, not a crash
}

void arabicLettersStayJoined() {
    const QString word = QString::fromUtf8("كتاب");
    const auto inside = searchSnippet(word, 1, 2); // teh + alef: joined before, alef never joins on
    require(inside.joinsBefore, "kaf joins teh");
    require(!inside.joinsAfter, "alef does not join beh");
    const auto apart = searchSnippet(QString::fromUtf8("كتب كتب"), 4, 3);
    require(!apart.joinsBefore, "a space separates words");
    const auto marked = searchSnippet(QString::fromUtf8("كَتب"), 2, 1);
    require(marked.joinsBefore && marked.joinsAfter, "vowel marks do not break joining");
}

void unusableCharactersAreDropped() {
    const auto s = searchSnippet(QStringLiteral("a\u0007b\uE000c hit"), 6, 3);
    expect(s.before, QStringLiteral("abc "), "control and private-use characters");
}

} // namespace

int main() {
    try {
        insideAWord();
        wholeWordKeepsItsSpaces();
        contextStartsAndEndsAtWholeWords();
        edgesOfThePage();
        arabicLettersStayJoined();
        unusableCharactersAreDropped();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << "search snippet tests passed\n";
    return 0;
}
