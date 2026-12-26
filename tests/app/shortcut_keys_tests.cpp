// The letter shortcuts on an Arabic and an Urdu keyboard.

#include "app/platform/ShortcutKeys.h"

#include <QKeySequence>

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<HKL> loaded() {
    std::vector<HKL> all(static_cast<std::size_t>(GetKeyboardLayoutList(0, nullptr)));
    GetKeyboardLayoutList(static_cast<int>(all.size()), all.data());
    return all;
}

// A keyboard of Windows, taken away again unless it was there before.
struct Keyboard {
    explicit Keyboard(const wchar_t* name) : before{loaded()}, layout{LoadKeyboardLayoutW(name, KLF_NOTELLSHELL)} {}
    ~Keyboard() { if (layout && std::ranges::find(before, layout) == before.end()) UnloadKeyboardLayout(layout); }
    Keyboard(const Keyboard&) = delete;
    Keyboard& operator=(const Keyboard&) = delete;
    std::vector<HKL> before;
    HKL layout;
};

} // namespace

int main() {
    using atlas::app::shortcutKeys;
    try {
        const Keyboard english{L"00000409"};
        const Keyboard arabic{L"00000401"};
        const Keyboard urdu{L"00000420"};
        require(english.layout && arabic.layout && urdu.layout, "Windows has these three keyboards");

        for (const auto* keys : {"Shift+H", "E", "Alt+Q", "Ctrl+=", "F3", "Ctrl+Home", ""})
            require(shortcutKeys(QString::fromLatin1(keys), english.layout) == QStringList{QString::fromLatin1(keys)},
                std::string{"an English keyboard needs nothing more for "} + keys);

        require(shortcutKeys(QStringLiteral("Shift+H"), arabic.layout)
                == (QStringList{QStringLiteral("Shift+H"), QStringLiteral("Shift+\u0627")}),
            "Shift+H is the key of alef on an Arabic keyboard");
        require(shortcutKeys(QStringLiteral("E"), arabic.layout) == (QStringList{QStringLiteral("E"), QStringLiteral("\u062b")}),
            "a letter by itself too");
        for (const auto* keys : {"F3", "Ctrl+Home", "Ctrl+Num+-", "Ctrl+-", "Alt+3"})
            require(shortcutKeys(QString::fromLatin1(keys), arabic.layout).size() == 1,
                std::string{"these are the same on every keyboard: "} + keys);

        for (const HKL layout : {arabic.layout, urdu.layout}) {
            QStringList seen;
            for (char letter = 'A'; letter <= 'Z'; ++letter) {
                const auto keys = shortcutKeys(QStringLiteral("Shift+") + QLatin1Char(letter), layout);
                if (keys.size() < 2) continue;
                require(QKeySequence{keys[1]}.count() == 1, "Qt reads the shortcut");
                require(!seen.contains(keys[1]), "no two letters share a key");
                seen.append(keys[1]);
            }
            require(seen.size() > 20, "most letters have a key of their own");
        }
        std::cout << "Shortcut keys: PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
