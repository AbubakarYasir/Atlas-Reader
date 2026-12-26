#include "app/document/VowelPlaces.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <vector>

namespace atlas::app {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }
bool isDelimiter(char c) { return QByteArrayView{"()<>[]{}/%"}.contains(c); }

struct Token final {
    enum class Type { number, text, codes, name, word, other };
    Type type{};
    qsizetype start{}, end{};
};

// The words of the language a page is drawn in.
class Tokens final {
public:
    explicit Tokens(QByteArrayView data) : data_(data) {}

    std::optional<Token> next() {
        const qsizetype size = data_.size();
        while (at_ < size && (isSpace(data_[at_]) || data_[at_] == '%')) {
            if (data_[at_] == '%') while (at_ < size && data_[at_] != '\n' && data_[at_] != '\r') ++at_;
            else ++at_;
        }
        if (at_ >= size) return {};
        const qsizetype start = at_;
        const char first = data_[at_++];
        const auto made = [&](Token::Type type) { return Token{type, start, at_}; };
        const auto regular = [&] { while (at_ < size && !isSpace(data_[at_]) && !isDelimiter(data_[at_])) ++at_; };
        if (first == '(') {
            for (int depth = 1; at_ < size && depth > 0; ++at_) {
                if (data_[at_] == '\\') ++at_;
                else if (data_[at_] == '(') ++depth;
                else if (data_[at_] == ')') --depth;
            }
            at_ = std::min(at_, size);
            return made(Token::Type::text);
        }
        if (first == '<' && at_ < size && data_[at_] != '<') {
            while (at_ < size && data_[at_] != '>') ++at_;
            at_ = std::min(at_ + 1, size);
            return made(Token::Type::codes);
        }
        if (first == '/') {
            regular();
            return made(Token::Type::name);
        }
        if (isDelimiter(first)) {
            if ((first == '<' || first == '>') && at_ < size && data_[at_] == first) ++at_;
            return made(Token::Type::other);
        }
        regular();
        return made((first >= '0' && first <= '9') || first == '-' || first == '+' || first == '.' ? Token::Type::number : Token::Type::word);
    }

private:
    QByteArrayView data_;
    qsizetype at_{};
};

// The bytes of (..) or <..>.
QByteArray bytesOf(QByteArrayView part, Token::Type type) {
    if (type == Token::Type::codes) {
        QByteArray digits = part.toByteArray();
        digits.removeIf([](char c) { return !std::isxdigit(static_cast<unsigned char>(c)); });
        if (digits.size() % 2 != 0) digits += '0'; // <414> is 41 40
        return QByteArray::fromHex(digits);
    }
    QByteArray out;
    const qsizetype end = part.size() - 1;
    for (qsizetype at = 1; at < end; ++at) {
        if (part[at] != '\\') {
            out += part[at];
            continue;
        }
        if (++at >= end) break;
        const char c = part[at];
        if (c >= '0' && c <= '7') {
            int code = 0;
            for (int digits = 0; digits < 3 && at < end && part[at] >= '0' && part[at] <= '7'; ++digits, ++at) code = code * 8 + (part[at] - '0');
            --at;
            out += static_cast<char>(code & 0xff);
        } else if (c == '\r') {
            if (at + 1 < end && part[at + 1] == '\n') ++at;
        } else if (c != '\n') {
            const qsizetype known = QByteArrayView{"nrtbf"}.indexOf(c);
            out += known < 0 ? c : "\n\r\t\b\f"[known];
        }
    }
    return out;
}

struct Matrix final {
    double a{1}, b{}, c{}, d{1}, e{}, f{};
    // First this one, then `next`.
    [[nodiscard]] Matrix then(const Matrix& next) const {
        return {a * next.a + b * next.c, a * next.b + b * next.d, c * next.a + d * next.c, c * next.b + d * next.d,
                e * next.a + f * next.c + next.e, e * next.b + f * next.d + next.f};
    }
};

// What stands before a word that places or draws text.
struct Step final {
    enum class Kind { begin, move, moveAndLead, set, line, draw, drawOnNextLine };
    Kind kind{};
    qsizetype start{}, end{};
    Matrix values; // move: e, f
};

struct Drawn final {
    SignKind kind{};
    int step{};
    int place{-1}; // the step that put it there; -1 when it goes on from the text before
    Matrix at;
    QByteArray font;
    double size{};
    bool alone{}; // nothing goes on from it
    QByteArray mode; // whether letters are filled, outlined or not seen
};

struct Edit final {
    qsizetype start{}, end{};
    QByteArray text;
};

struct Shift final { double x{}, y{}; };

QByteArray number(double value) { return QByteArray::number(value, 'f', 6); }

// The page as steps and drawn texts. False when it holds something that is not understood.
bool readPage(QByteArrayView data, const PageFonts& fonts, std::vector<Step>& steps, std::vector<Drawn>& texts) {
    struct State final {
        Matrix page;
        std::shared_ptr<const PageFont> font;
        QByteArray name;
        double size{}, lead{};
        QByteArray mode{"0"};
    };
    constexpr std::size_t mostParts = 100'000, mostSteps = 300'000, deepest = 1000;
    constexpr qsizetype longest = 32 * 1024 * 1024;
    if (data.size() > longest) return false;
    constexpr double farthest = 1e7;
    State now;
    std::vector<State> kept;
    std::vector<Token> parts;
    Matrix line;
    int place = -1;
    bool inText = false;
    Tokens tokens{data};
    const auto text = [&](const Token& token) { return data.sliced(token.start, token.end - token.start); };
    while (const auto token = tokens.next()) {
        if (token->type != Token::Type::word) {
            if (parts.size() >= mostParts) return false;
            parts.push_back(*token);
            continue;
        }
        const QByteArrayView word = text(*token);
        if (word == "BI" || steps.size() >= mostSteps) return false; // a picture written among the words, or no real page
        if (inText && (word == "q" || word == "Q")) return false; // not allowed there, and the engine then goes back to an earlier place
        const auto values = [&](std::size_t count) -> std::optional<Matrix> {
            double found[6]{};
            if (parts.size() != count) return {};
            for (std::size_t i = 0; i < count; ++i) {
                bool ok = false;
                found[i] = parts[i].type == Token::Type::number ? text(parts[i]).toDouble(&ok) : 0;
                if (!ok || !(std::abs(found[i]) < farthest)) return {};
            }
            return count == 6 ? Matrix{found[0], found[1], found[2], found[3], found[4], found[5]} : Matrix{1, 0, 0, 1, found[0], found[1]};
        };
        const auto step = [&](Step::Kind kind, const Matrix& with = {}) {
            steps.push_back({kind, parts.empty() ? token->start : parts.front().start, token->end, with});
            return static_cast<int>(steps.size()) - 1;
        };
        const auto draw = [&] {
            std::optional<SignKind> all;
            for (const Token& part : parts) {
                if (part.type != Token::Type::text && part.type != Token::Type::codes) continue;
                const QByteArray bytes = bytesOf(text(part), part.type);
                const int width = now.font && now.font->twoBytes ? 2 : 1;
                for (qsizetype at = 0; at + width <= bytes.size() && all != SignKind::letter; at += width) {
                    int code = static_cast<unsigned char>(bytes[at]);
                    if (width == 2) code = code * 256 + static_cast<unsigned char>(bytes[at + 1]);
                    const SignKind one = now.font ? now.font->kinds.value(code, SignKind::letter) : code < 0x80 ? kindOf(QChar{code}) : SignKind::letter;
                    const auto either = [&](SignKind a, SignKind b) { return (one == a && all == b) || (one == b && all == a); };
                    all = !all || *all == one ? one : either(SignKind::point, SignKind::space) ? SignKind::point : SignKind::letter;
                }
            }
            const bool onNextLine = word != "Tj" && word != "TJ";
            if (onNextLine) place = -1;
            if (place < 0 && !texts.empty()) texts.back().alone = false;
            const int at = step(onNextLine ? Step::Kind::drawOnNextLine : Step::Kind::draw);
            texts.push_back({all.value_or(SignKind::space), at, place, line.then(now.page), now.name, now.size, true, now.mode});
            place = -1;
        };
        if (word == "BT") {
            line = {};
            place = -1;
            inText = true;
            step(Step::Kind::begin);
        } else if (word == "ET") {
            inText = false;
        } else if (word == "Td" || word == "TD") {
            const auto by = values(2);
            if (!by) return false;
            if (word == "TD") now.lead = -by->f;
            line = by->then(line);
            place = step(word == "TD" ? Step::Kind::moveAndLead : Step::Kind::move, *by);
        } else if (word == "Tm") {
            const auto to = values(6);
            if (!to) return false;
            line = *to;
            place = step(Step::Kind::set, *to);
        } else if (word == "T*") {
            line = Matrix{1, 0, 0, 1, 0, -now.lead}.then(line);
            place = -1;
            step(Step::Kind::line);
        } else if (word == "Tj" || word == "TJ") {
            draw();
        } else if (word == "'" || word == "\"") {
            line = Matrix{1, 0, 0, 1, 0, -now.lead}.then(line);
            draw();
        } else if (word == "Tf") {
            if (parts.size() != 2 || parts[0].type != Token::Type::name) return false;
            now.name = text(parts[0]).toByteArray();
            now.font = fonts.value(plainName(now.name));
            now.size = text(parts[1]).toDouble();
        } else if (word == "Tr") {
            if (parts.size() != 1 || parts[0].type != Token::Type::number) return false;
            now.mode = text(parts[0]).toByteArray();
        } else if (word == "TL") {
            if (parts.size() != 1) return false;
            now.lead = text(parts[0]).toDouble();
        } else if (word == "cm") {
            const auto by = values(6);
            if (!by) return false;
            now.page = by->then(now.page);
        } else if (word == "q") {
            if (kept.size() >= deepest) return false;
            kept.push_back(now);
        } else if (word == "Q") {
            if (!kept.empty()) {
                now = std::move(kept.back());
                kept.pop_back();
            }
        }
        parts.clear();
    }
    return true;
}

// From the sign to where the other text begins, in the measure of the sign.
std::optional<Shift> offset(const Drawn& sign, const Drawn& other) {
    const Matrix& m = sign.at;
    const double area = m.a * m.d - m.b * m.c;
    if (std::abs(area) < 1e-9) return {};
    const double x = other.at.e - m.e, y = other.at.f - m.f;
    return Shift{(x * m.d - y * m.c) / area, (y * m.a - x * m.b) / area};
}

// The same, and nothing when it is not beside it.
std::optional<Shift> between(const Drawn& sign, const Drawn* other) {
    const auto way = other ? offset(sign, *other) : std::nullopt;
    const double size = std::abs(sign.size);
    return way && std::abs(way->y) < size && way->x > -2.5 * size && way->x < 0.35 * size ? way : std::nullopt;
}

} // namespace

SignKind kindOf(const QString& letters) {
    bool vowel = false, point = false;
    const QString plain = letters.normalized(QString::NormalizationForm_KC); // ﹶ is a space and a vowel sign
    for (const QChar c : plain) {
        const char16_t code = c.unicode();
        if (c.isMark() && ((code >= 0x610 && code <= 0x61a) || (code >= 0x64b && code <= 0x65f) || code == 0x670 || (code >= 0x6d6 && code <= 0x6ed))) vowel = true;
        else if (c.isPunct()) point = true;
        else if (!c.isSpace()) return SignKind::letter;
    }
    return vowel && point ? SignKind::letter : vowel ? SignKind::vowel : point ? SignKind::point : SignKind::space;
}

QByteArray plainName(QByteArrayView name) {
    QByteArray out;
    for (qsizetype at = 0; at < name.size(); ++at) {
        const QByteArray code = name[at] == '#' ? name.sliced(at + 1).left(2).toByteArray() : QByteArray{};
        bool ok = false;
        const int value = code.size() == 2 ? code.toInt(&ok, 16) : 0;
        out += ok ? static_cast<char>(value) : name[at];
        if (ok) at += 2;
    }
    return out;
}

QByteArrayList withPlacedVowels(const QByteArrayList& streams, const PageFonts& fonts) {
    const QByteArray page = streams.join('\n');
    std::vector<Step> steps;
    std::vector<Drawn> texts;
    if (!readPage(page, fonts, steps, texts)) return {};

    // The placed text before and after each sign.
    std::vector<const Drawn*> before(texts.size()), after(texts.size());
    const auto look = [&](std::size_t i, const Drawn*& last, std::vector<const Drawn*>& into) {
        into[i] = last;
        if (texts[i].kind == SignKind::letter) last = texts[i].place >= 0 ? &texts[i] : nullptr;
    };
    const Drawn* last = nullptr;
    for (std::size_t i = 0; i < texts.size(); ++i) look(i, last, before);
    last = nullptr;
    for (std::size_t i = texts.size(); i-- > 0;) look(i, last, after);

    // Some programs draw a sign before its letter and some behind it. The nearer one decides, for the whole page.
    const auto isFree = [&](const Drawn& text) { return text.kind == SignKind::vowel && text.place >= 0 && text.alone && !text.font.isEmpty() && text.size != 0; };
    int votes = 0;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        if (!isFree(texts[i])) continue;
        const double most = 0.02 * std::abs(texts[i].size); // a letter begins at the left of its sign
        auto first = between(texts[i], before[i]), second = between(texts[i], after[i]);
        if (first && first->x > most) first.reset();
        if (second && second->x > most) second.reset();
        if (first || second) votes += second && (!first || second->x >= first->x) ? 1 : -1;
    }
    // A comma behind the word lies to the left of its last letter. A sign between the two would be read behind the comma.
    constexpr std::size_t nearby = 40; // texts
    const auto pastPoints = [&](std::size_t i, double x, double y) {
        const Drawn& sign = texts[i];
        const double size = std::abs(sign.size);
        std::vector<const Drawn*> points;
        for (std::size_t at = i - std::min(i, nearby); at < std::min(texts.size(), i + nearby); ++at)
            if (texts[at].kind == SignKind::point && texts[at].place >= 0) points.push_back(&texts[at]);
        for (int times = 0; times < 3; ++times) { // such as ).
            double next = 0;
            for (const Drawn* point : points) {
                const auto way = between(sign, point);
                if (!way || std::abs(way->y - y) > 0.05 * size) continue;
                const double step = way->x - x;
                if (step < -0.02 * size && step > -0.7 * size && (next == 0 || step > next)) next = step;
            }
            if (next == 0) break;
            x += next;
        }
        return x;
    };

    // Some programs also draw a space first and then, over it, a letter within the word. That space parts nothing.
    // In a line drawn from left to right the next word begins there too, behind a space that was pressed together.
    const auto underLetter = [&](std::size_t i) {
        const double size = std::abs(texts[i].size);
        const auto last = before[i] ? offset(texts[i], *before[i]) : std::nullopt;
        if (!last || last->x <= 0) return false;
        for (std::size_t at = i + 1; at < std::min(texts.size(), i + nearby); ++at) {
            if (texts[at].kind != SignKind::letter || texts[at].place < 0) continue;
            const auto way = offset(texts[i], texts[at]);
            if (way && way->x > -0.1 * size && way->x < 0.03 * size && std::abs(way->y) < 0.1 * size) return true; // a narrow space ends at 0.09
        }
        return false;
    };

    std::vector<Shift> moved(steps.size());
    std::vector<const Drawn*> signs(steps.size()), spaces(steps.size());
    bool any = false;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        if (texts[i].kind == SignKind::space && texts[i].place >= 0 && !underLetter(i)) {
            spaces[static_cast<std::size_t>(texts[i].step)] = &texts[i];
            any = true;
        }
        if (!isFree(texts[i])) continue;
        auto way = between(texts[i], votes >= 0 ? after[i] : before[i]);
        if (!way) way = between(texts[i], votes >= 0 ? before[i] : after[i]);
        if (!way) continue;
        moved[static_cast<std::size_t>(texts[i].place)] = {pastPoints(i, way->x, way->y) - 0.01 * std::abs(texts[i].size), way->y};
        signs[static_cast<std::size_t>(texts[i].step)] = &texts[i];
        any = true;
    }
    if (!any) return {};

    std::vector<Edit> edits;
    Shift off; // what the next step has to take back
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const Step& step = steps[i];
        const Shift by = moved[i];
        const bool shifts = by.x != 0 || by.y != 0;
        const bool back = off.x != 0 || off.y != 0;
        switch (step.kind) {
        case Step::Kind::begin: off = {}; break;
        case Step::Kind::move:
        case Step::Kind::moveAndLead:
            if (shifts || back) {
                const QByteArray lead = step.kind == Step::Kind::moveAndLead ? number(-step.values.f) + " TL " : QByteArray{};
                edits.push_back({step.start, step.end, lead + number(step.values.e - off.x + by.x) + ' ' + number(step.values.f - off.y + by.y) + " Td"});
            }
            off = by;
            break;
        case Step::Kind::set:
            if (shifts) {
                const Matrix to = Matrix{1, 0, 0, 1, by.x, by.y}.then(step.values);
                edits.push_back({step.start, step.end, QByteArrayList{QByteArray::number(to.a, 'f', 6), QByteArray::number(to.b, 'f', 6), QByteArray::number(to.c, 'f', 6),
                                                                      QByteArray::number(to.d, 'f', 6), number(to.e), number(to.f), "Tm"}.join(' ')});
            }
            off = by;
            break;
        case Step::Kind::line:
        case Step::Kind::drawOnNextLine:
            if (back) edits.push_back({step.start, step.start, number(-off.x) + ' ' + number(-off.y) + " Td "});
            off = {};
            break;
        case Step::Kind::draw:
            if (const Drawn* space = spaces[i]) {
                // The engine leaves out text without any width; a line around it gives it one.
                edits.push_back({step.start, step.end, "2 Tr 0.05 w " + page.sliced(step.start, step.end - step.start) + ' ' + space->mode + " Tr"});
            } else if (const Drawn* sign = signs[i]) {
                const auto font = [&](double size) { return sign->font + ' ' + number(size) + " Tf "; };
                edits.push_back({step.start, step.end, font(sign->size * 0.2) + page.sliced(step.start, step.end - step.start) + ' ' + font(sign->size)});
            }
            break;
        }
    }

    // Each stream gets its own changes: a page may share one with others.
    QByteArrayList out;
    qsizetype start = 0;
    auto edit = edits.cbegin();
    for (const QByteArray& stream : streams) {
        const qsizetype end = start + stream.size();
        QByteArray made;
        qsizetype done = start;
        for (; edit != edits.cend() && edit->start < end; ++edit) {
            if (edit->end > end) return {};
            made += QByteArrayView{page}.sliced(done, edit->start - done);
            made += edit->text;
            done = edit->end;
        }
        out << made + QByteArrayView{page}.sliced(done, end - done).toByteArray();
        start = end + 1;
    }
    return out;
}

} // namespace atlas::app
