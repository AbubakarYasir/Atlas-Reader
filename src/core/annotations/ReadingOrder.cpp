#include "core/annotations/ReadingOrder.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::annotations {
namespace {

// Where the eye finds it: a mark at its first line, anything else at its top.
struct Place final {
    const Annotation* annotation{};
    double middle{};
    double height{};
    double left{};
    double right{};
};

Place placeOf(const Annotation& a) {
    constexpr double line = 0.015; // about one line of a book page
    if (isTextMarkup(a.kind) && !a.quads.empty()) {
        const Quad& q = a.quads.front();
        const double top = std::min(q.topLeft.y, q.topRight.y);
        const double bottom = std::max(q.bottomLeft.y, q.bottomRight.y);
        return {&a, (top + bottom) / 2, bottom - top, std::min(q.topLeft.x, q.topRight.x), std::max(q.topLeft.x, q.topRight.x)};
    }
    const Rect box = bounds(a);
    const double height = std::min(box.height(), line);
    return {&a, box.top + height / 2, height, box.left, box.right};
}

} // namespace

std::vector<const Annotation*> inReadingOrder(std::vector<const Annotation*> comments, const PageDirection& rightToLeft) {
    std::unordered_map<std::string, const Annotation*> byId;
    for (const Annotation* a : comments) byId.emplace(a->id, a);
    std::vector<Place> places;
    std::unordered_map<std::string, std::vector<const Annotation*>> replies;
    for (const Annotation* a : comments) {
        if (!a->replyTo.empty() && byId.contains(a->replyTo)) replies[a->replyTo].push_back(a);
        else places.push_back(placeOf(*a));
    }
    std::ranges::stable_sort(places, [](const Place& x, const Place& y) {
        return std::tie(x.annotation->page, x.middle, x.annotation->order) < std::tie(y.annotation->page, y.middle, y.annotation->order);
    });
    for (auto line = places.begin(); line != places.end();) {
        const std::uint32_t page = line->annotation->page;
        const double reach = std::max(line->height, 0.008) * 0.6;
        const auto next = std::find_if(line, places.end(), [&](const Place& p) { return p.annotation->page != page || p.middle - line->middle > reach; });
        const bool rtl = rightToLeft && rightToLeft(page);
        std::stable_sort(line, next, [rtl](const Place& x, const Place& y) { return rtl ? x.right > y.right : x.left < y.left; });
        line = next;
    }
    std::vector<const Annotation*> out;
    out.reserve(comments.size());
    std::vector<const Annotation*> open;
    for (const Place& place : places) {
        open.push_back(place.annotation);
        while (!open.empty()) {
            const Annotation* a = open.back();
            open.pop_back();
            out.push_back(a);
            const auto answers = replies.find(a->id);
            if (answers == replies.end()) continue;
            std::ranges::stable_sort(answers->second, {}, &Annotation::order);
            open.insert(open.end(), answers->second.rbegin(), answers->second.rend());
            replies.erase(answers);
        }
    }
    // Replies that answer each other in a ring have no place of their own.
    if (out.size() < comments.size()) {
        for (const Annotation* a : comments) {
            if (std::ranges::find(out, a) == out.end()) out.push_back(a);
        }
    }
    return out;
}

Answers answersIn(std::span<const Annotation* const> comments) {
    Answers answers;
    for (const Annotation* a : comments) if (!a->replyTo.empty()) answers[a->replyTo].push_back(a);
    for (auto& [id, replies] : answers) std::ranges::stable_sort(replies, {}, &Annotation::created);
    return answers;
}

std::vector<Answer> talkUnder(const std::string& id, const Answers& answers) {
    std::vector<Answer> talk;
    std::unordered_set<std::string_view> known{id}; // a ring is walked once
    std::vector<Answer> open;
    const auto push = [&](const std::string& to, int depth) {
        const auto found = answers.find(to);
        if (found == answers.end()) return;
        for (auto reply = found->second.rbegin(); reply != found->second.rend(); ++reply) open.push_back({*reply, depth});
    };
    push(id, 0);
    while (!open.empty()) {
        const Answer next = open.back();
        open.pop_back();
        if (!known.insert(next.reply->id).second) continue;
        talk.push_back(next);
        push(next.reply->id, next.depth + 1);
    }
    return talk;
}

} // namespace atlas::annotations
