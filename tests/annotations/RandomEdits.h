#pragma once

// Edits of every kind in an order nobody would think of, the same ones for the same
// seed, for the tests that must hold whatever a reader does.

#include "core/annotations/AnnotationEditor.h"

#include <cstdint>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace atlas::annotations {

class RandomEdits final {
public:
    RandomEdits(AnnotationEditor& forEditor, std::uint32_t seed, std::vector<PageSize> paperSizes = {{595, 842}, {595, 842}, {842, 595}})
        : editor{forEditor}, random{seed}, papers{std::move(paperSizes)}, prefix{"n" + std::to_string(seed) + "-"} {}

    std::string what; // the last command tried

    std::size_t pick(std::size_t n) { return std::uniform_int_distribution<std::size_t>{0, n - 1}(random); }
    double part(double low, double high) { return std::uniform_real_distribution<double>{low, high}(random); }

    Annotation create() {
        Annotation a;
        a.id = fresh();
        a.page = static_cast<std::uint32_t>(pick(papers.size()));
        a.aspect = static_cast<float>(papers[a.page].width / papers[a.page].height);
        a.contents = pick(3) == 0 ? "حاشیہ " + a.id : "";
        const Rect r = area();
        switch (pick(8)) {
        case 0: case 1: {
            a.kind = Kind::ink;
            for (std::size_t s = 1 + pick(3); s > 0; --s) {
                Stroke stroke;
                for (std::size_t p = 1 + pick(40); p > 0; --p) stroke.points.push_back({part(r.left, r.right), part(r.top, r.bottom)});
                if (pick(2)) stroke.pressure.assign(stroke.points.size(), 0.5f);
                a.strokes.push_back(std::move(stroke));
            }
            break;
        }
        case 2: a.kind = Kind::highlight; a.quads = {quadFromRect(r)}; break;
        case 3: a.kind = Kind::rectangle; a.rect = r; break;
        case 4: a.kind = Kind::ellipse; a.rect = r; break;
        case 5: a.kind = Kind::line; a.from = {r.left, r.top}; a.to = {r.right, r.bottom}; break;
        case 6: a.kind = Kind::note; a.rect = {r.left, r.top, r.left + 0.03, r.top + 0.03}; break;
        default: a.kind = Kind::polygon; a.strokes = {{{{r.left, r.top}, {r.right, r.top}, {r.right, r.bottom}}, {}}}; break;
        }
        return a;
    }

    EditResult step() {
        std::vector<std::string> here;
        for (const Annotation* a : editor.all(pick(6) == 0)) here.push_back(a->id);
        std::vector<std::string> some;
        if (!here.empty()) {
            for (std::size_t n = 1 + pick(4); n > 0; --n) some.push_back(here[pick(here.size())]);
        }
        const std::string one = some.empty() ? "nobody" : some.front();
        const auto call = [this](const char* name, EditResult result) { what = name; return result; };
        switch (pick(here.size() < 60 ? 32 : 24)) {
        case 0: return call("remove", editor.remove(some));
        case 1: return call("restore", editor.restore(some));
        case 2: return call("translate", editor.translate(some, part(-0.2, 0.2), part(-0.2, 0.2)));
        case 3: return call("scale", editor.scale(some, {0.1, 0.1, 0.5, 0.5}, area()));
        case 4: { // of one page, as on the screen
            const std::uint32_t page = some.empty() ? 0 : editor.find(one)->page;
            std::erase_if(some, [&](const std::string& id) { return editor.find(id)->page != page; });
            return call("rotate", editor.rotate(some, part(-360, 360), papers[page]));
        }
        case 5: return call("movePoint", editor.movePoint(one, pick(4), {part(0, 1), part(0, 1)}));
        case 6: return call("align", editor.align(some, static_cast<Align>(pick(7)), pick(2) == 0));
        case 7: return call("distribute", editor.distribute(some, pick(2) == 0));
        case 8: return call("matchSize", editor.matchSize(some, static_cast<SameSize>(pick(3))));
        case 9: return call("combine", editor.combine(some));
        case 10: case 11: return call("group", editor.group(some));
        case 12: return call("ungroup", editor.ungroup(some));
        case 13: return call("setQuads", editor.setQuads(one, {quadFromRect(area())}));
        case 14: return call("setMarkup", editor.setMarkup(some, pick(2) ? Kind::underline : Kind::highlight));
        case 15: return call("setLocked", editor.setLocked(some, pick(3) == 0));
        case 16: {
            Style style;
            if (pick(2)) style.color = static_cast<std::uint32_t>(random()) | 0xFFu;
            if (pick(2)) style.opacity = static_cast<float>(part(0.1, 1));
            if (pick(2)) style.width = static_cast<float>(part(0.5, 12));
            return call("setStyle", editor.setStyle(some, style));
        }
        case 17: return call("setContents", editor.setContents(one, pick(4) == 0 ? std::string{} : "words " + std::to_string(pick(5))));
        case 18: return call("setStatus", editor.setStatus(some, pick(2) ? "accepted" : "rejected", "Sara"));
        case 19: return call("setChecked", editor.setChecked(some, pick(2) == 0, "Sara"));
        case 20: return call("setDetails", editor.setDetails(some, "A" + std::to_string(pick(3)), std::nullopt));
        case 21: return call("setHidden", editor.setHidden(some, pick(2) == 0));
        case 22: case 23: {
            what = "erase";
            const auto page = static_cast<std::uint32_t>(pick(papers.size()));
            const bool whole = pick(3) == 0;
            std::vector<Point> path;
            for (int i = 0; i < 4; ++i) path.push_back({part(0, 1), part(0, 1)});
            if (pick(2)) return editor.erase(page, path, part(2, 30), papers[page], !whole);
            if (auto started = editor.beginErase(page, part(2, 30), papers[page], !whole); !started.ok) return started;
            (void)editor.extendErase(path);
            if (editor.remove(some).ok) throw std::runtime_error("A command ran in the middle of erasing.");
            if (pick(3) == 0) { editor.cancelErase(); return {false, "cancelled", {}, {}}; }
            return editor.commitErase();
        }
        case 24: case 25: {
            Annotation reply;
            reply.id = fresh();
            reply.kind = Kind::note;
            reply.replyTo = one;
            reply.contents = "reply";
            if (const Annotation* parent = editor.find(one)) {
                reply.page = parent->page;
                const Rect r = bounds(*parent);
                reply.rect = {r.left, r.top, r.left + 0.02, r.top + 0.02};
            }
            return call("reply", editor.add(std::move(reply)));
        }
        case 26: {
            std::vector<std::string> names;
            std::set<std::string> once{some.begin(), some.end()};
            for (std::size_t i = 0; i < once.size(); ++i) names.push_back(fresh());
            const std::vector<std::string> each{once.begin(), once.end()};
            return call("duplicate", editor.duplicate(each, names, 0.02, 0.02));
        }
        case 27: return call("paste", editor.paste({create(), create()}, 0.01, 0.01));
        case 28: {
            Annotation answer = create();
            while (answer.kind != Kind::note) answer = create();
            answer.replyTo = one;
            return call("importAll", editor.importAll({create(), answer}, {{one, {"accepted", "Ali", "2026-12-01T00:00:00Z", false, "", ""}}}));
        }
        default: return call("add", editor.add(create()));
        }
    }

private:
    std::string fresh() { return prefix + std::to_string(++made); }
    Rect area() {
        const double x = part(0.02, 0.7);
        const double y = part(0.02, 0.7);
        return {x, y, x + part(0.02, 0.28), y + part(0.02, 0.28)};
    }

    AnnotationEditor& editor;
    std::mt19937 random;
    std::vector<PageSize> papers; // one for each page
    std::string prefix; // an ID is never used twice in a document
    int made{};
};

} // namespace atlas::annotations
