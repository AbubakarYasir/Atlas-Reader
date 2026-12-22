#pragma once

#include "core/reader/TextSearch.h"

#include <QString>
#include <QVariantMap>

namespace atlas::app {

// The words around a search match, for the results list. Joining the three parts
// gives back the text as it reads in the document: a space appears only where
// the document has one, so a match inside a word stays part of that word.
struct SearchSnippet {
    QString before;
    QString match;
    QString after;
    // The match is drawn bold, which splits an Arabic or Urdu word into runs that
    // are shaped apart. These say where letters must stay joined across the edge.
    bool joinsBefore{false};
    bool joinsAfter{false};
};

// `context`: how many characters to show on each side.
[[nodiscard]] SearchSnippet searchSnippet(const QString& text, qsizetype start, qsizetype length, qsizetype context = 40);

// The same as {before, match, after, joinsBefore, joinsAfter} for the results list.
[[nodiscard]] QVariantMap snippetMap(const QString& text, qsizetype start, qsizetype length, qsizetype context = 40);
// The same for a phrase that goes on from one page to the next.
[[nodiscard]] QVariantMap snippetOver(const QString& first, const reader::TextMatch& onFirst, const QString& next, const reader::TextMatch& onNext);
// Where `query` first is in `text`, as snippetMap, with all of the text when `whole`; empty when it is not there.
[[nodiscard]] QVariantMap findInText(const QString& text, const QString& query, const reader::SearchOptions& options, bool whole = false);

// Display form of extracted text: plain letters instead of shaped Arabic forms,
// without control, private-use and replacement characters, spaces collapsed.
[[nodiscard]] QString displayText(const QString& raw);

} // namespace atlas::app
