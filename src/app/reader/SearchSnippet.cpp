#include "app/reader/SearchSnippet.h"

#include <algorithm>

namespace atlas::app {
namespace {

constexpr qsizetype contextLength = 40;

QString displayLetters(const QString& raw) {
    const QString folded = raw.normalized(QString::NormalizationForm_KC);
    QString out;
    out.reserve(folded.size());
    for (const QChar c : folded) {
        const auto category = c.category();
        if (c.isSpace()) {
            out.append(QLatin1Char(' '));
            continue;
        }
        if (category == QChar::Other_Control || category == QChar::Other_PrivateUse ||
            category == QChar::Other_NotAssigned || c == QChar::ReplacementCharacter) {
            continue;
        }
        out.append(c);
    }
    return out;
}

// Collapses spaces but keeps one at an edge that had any.
QString collapsed(const QString& letters) {
    const QString body = letters.simplified();
    if (body.isEmpty()) return letters.isEmpty() ? QString{} : QStringLiteral(" ");
    return (letters.front().isSpace() ? QStringLiteral(" ") : QString{}) + body +
           (letters.back().isSpace() ? QStringLiteral(" ") : QString{});
}

QString withoutLeadingSpace(QString text) {
    if (text.startsWith(QLatin1Char(' '))) text.remove(0, 1);
    return text;
}

QString withoutTrailingSpace(QString text) {
    if (text.endsWith(QLatin1Char(' '))) text.chop(1);
    return text;
}

bool joinsForward(QChar c) {
    return c.joiningType() == QChar::Joining_Dual || c.joiningType() == QChar::Joining_Causing;
}

bool joinsBackward(QChar c) {
    return joinsForward(c) || c.joiningType() == QChar::Joining_Right;
}

// Vowel marks do not take part in joining: the letters on either side do.
bool joined(const QString& left, const QString& right) {
    const auto isLetter = [](QChar c) { return c.joiningType() != QChar::Joining_Transparent; };
    const auto last = std::find_if(left.crbegin(), left.crend(), isLetter);
    const auto first = std::find_if(right.cbegin(), right.cend(), isLetter);
    return last != left.crend() && first != right.cend() && joinsForward(*last) && joinsBackward(*first);
}

} // namespace

QString displayText(const QString& raw) { return displayLetters(raw).simplified(); }

SearchSnippet searchSnippet(const QString& text, qsizetype start, qsizetype length, qsizetype context) {
    start = std::clamp<qsizetype>(start, 0, text.size());
    const qsizetype end = std::clamp<qsizetype>(start + length, start, text.size());

    // The context starts and ends at whole words. A word that runs past the
    // limit is dropped, unless it is the word the match itself is in.
    const qsizetype from = std::max<qsizetype>(0, start - context);
    QString before = collapsed(displayLetters(text.mid(from, start - from)));
    if (from > 0 && !text.at(from - 1).isSpace()) {
        const qsizetype space = before.indexOf(QLatin1Char(' '));
        if (space >= 0) before.remove(0, space);
    }
    const qsizetype to = std::min(text.size(), end + context);
    QString after = collapsed(displayLetters(text.mid(end, to - end)));
    if (to < text.size() && !text.at(to).isSpace()) {
        const qsizetype space = after.lastIndexOf(QLatin1Char(' '));
        if (space >= 0) after.truncate(space);
    }

    SearchSnippet snippet;
    snippet.before = withoutLeadingSpace(before);
    snippet.match = displayText(text.mid(start, end - start));
    snippet.after = withoutTrailingSpace(after);
    snippet.joinsBefore = joined(snippet.before, snippet.match);
    snippet.joinsAfter = joined(snippet.match, snippet.after);
    return snippet;
}

QVariantMap snippetMap(const QString& text, qsizetype start, qsizetype length, qsizetype context) {
    const SearchSnippet snippet = searchSnippet(text, start, length, context);
    return {{QStringLiteral("before"), snippet.before}, {QStringLiteral("match"), snippet.match}, {QStringLiteral("after"), snippet.after},
            {QStringLiteral("joinsBefore"), snippet.joinsBefore}, {QStringLiteral("joinsAfter"), snippet.joinsAfter}};
}

QVariantMap snippetOver(const QString& first, const reader::TextMatch& onFirst, const QString& next, const reader::TextMatch& onNext) {
    const auto length = static_cast<qsizetype>(onFirst.length);
    const QString upTo = first.first(static_cast<qsizetype>(onFirst.start) + length) + u' ';
    return snippetMap(upTo + next.sliced(static_cast<qsizetype>(onNext.start)), static_cast<qsizetype>(onFirst.start), length + 1 + static_cast<qsizetype>(onNext.length));
}

QVariantMap findInText(const QString& text, const QString& query, const reader::SearchOptions& options, bool whole) {
    const auto found = reader::findMatches(text.toStdU16String(), query.trimmed().toStdU16String(), options);
    if (found.empty()) return {};
    return snippetMap(text, static_cast<qsizetype>(found.front().start), static_cast<qsizetype>(found.front().length), whole ? text.size() : 40);
}

} // namespace atlas::app
