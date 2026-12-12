#pragma once

#include <cstdint>
#include <initializer_list>

namespace huixin {

/// 与宿主无关的按键符号。取的是 X11 keysym 里可打印 ASCII 的那一段，
/// 数值与 fcitx5 的 KeySym 一致，适配层直接按整数转。
using KeySym = std::uint32_t;

inline constexpr KeySym kSymNone = 0x0;
inline constexpr KeySym kSymExclam = 0x0021;
inline constexpr KeySym kSymAmpersand = 0x0026;
inline constexpr KeySym kSymParenLeft = 0x0028;
inline constexpr KeySym kSymParenRight = 0x0029;
inline constexpr KeySym kSymComma = 0x002c;
inline constexpr KeySym kSymPeriod = 0x002e;
inline constexpr KeySym kSymSlash = 0x002f;
inline constexpr KeySym kSymColon = 0x003a;
inline constexpr KeySym kSymSemicolon = 0x003b;
inline constexpr KeySym kSymEqual = 0x003d;
inline constexpr KeySym kSymQuestion = 0x003f;
inline constexpr KeySym kSymBracketLeft = 0x005b;
inline constexpr KeySym kSymBracketRight = 0x005d;

/// 修饰键位。数值与 fcitx5 的 KeyState 一致，Super / Hyper 这些
/// 没列出来的位按原样保留，appendTailKey 的「除 Shift/CapsLock/NumLock
/// 外一律不记」靠它们挡住。
enum class KeyState : std::uint32_t {
    NoState = 0,
    Shift = 1U << 0,
    CapsLock = 1U << 1,
    Ctrl = 1U << 2,
    Alt = 1U << 3,
    NumLock = 1U << 4,
    Hyper = 1U << 5,
    Super = 1U << 6,
    Mod5 = 1U << 7,
    MousePressed = 1U << 8,
};

/// 修饰键集合。只做 core 用得到的那几个操作。
class KeyStates {
public:
    constexpr KeyStates() = default;
    constexpr KeyStates(KeyState state)
        : flags_(static_cast<std::uint32_t>(state)) {}
    constexpr KeyStates(std::initializer_list<KeyState> states) : flags_(0) {
        for (const KeyState state : states) {
            flags_ |= static_cast<std::uint32_t>(state);
        }
    }

    /// 宿主把原始位图交进来，未定义的位照样保留。
    static constexpr KeyStates fromInteger(std::uint32_t flags) {
        return KeyStates(flags);
    }

    constexpr std::uint32_t toInteger() const { return flags_; }

    template <typename T>
    constexpr bool testAny(T flag) const {
        return (flags_ & maskOf(flag)) != 0;
    }

    constexpr KeyStates operator&(KeyStates other) const {
        return KeyStates(flags_ & other.flags_);
    }
    constexpr KeyStates operator|(KeyState state) const {
        return KeyStates(flags_ | static_cast<std::uint32_t>(state));
    }
    constexpr KeyStates operator~() const { return KeyStates(~flags_); }

    explicit constexpr operator bool() const { return flags_ != 0; }

private:
    explicit constexpr KeyStates(std::uint32_t flags) : flags_(flags) {}

    static constexpr std::uint32_t maskOf(KeyState state) {
        return static_cast<std::uint32_t>(state);
    }
    static constexpr std::uint32_t maskOf(KeyStates states) {
        return states.flags_;
    }

    std::uint32_t flags_ = 0;
};

/// 一次按键。core 只看符号与修饰键，不关心键码与时间。
class Key {
public:
    Key() = default;
    Key(KeySym sym, KeyStates states = KeyStates())
        : sym_(sym), states_(states) {}

    KeySym sym() const { return sym_; }
    KeyStates states() const { return states_; }

private:
    KeySym sym_ = kSymNone;
    KeyStates states_;
};

} // namespace huixin
