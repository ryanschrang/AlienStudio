#pragma once
// DJ-08: musical keys for mixing. A key is root (0 is C) + 12 if minor, or -1 for none.
#include <initializer_list>

namespace alien::dj {

inline int transposeKey(int key, int semitones) noexcept {
    if (key < 0 || key > 23) return -1;
    return ((key % 12 + semitones) % 12 + 12) % 12 + (key >= 12 ? 12 : 0);
}

// Position on the circle of fifths, the same for a major key and its relative minor (Camelot's number, 0 to 11).
inline int keyWheel(int key) noexcept {
    const int majorRoot = key >= 12 ? (key % 12 + 3) % 12 : key;
    return majorRoot * 7 % 12;
}

// Keys that mix well: the same, the relative major or minor, or a fifth up or down in the same mode.
inline bool compatibleKeys(int a, int b) noexcept {
    if (a < 0 || a > 23 || b < 0 || b > 23) return false;
    const int apart = (keyWheel(a) - keyWheel(b) + 12) % 12;
    if (apart == 0) return true;
    return (a >= 12) == (b >= 12) && (apart == 1 || apart == 11);
}

// The smallest shift of `key`, within 6 semitones, that mixes with `target`; false when either key is unknown.
inline bool matchShift(int key, int target, int& shift) noexcept {
    for (int size = 0; size <= 6; ++size)
        for (const int s : {size, -size})
            if (compatibleKeys(transposeKey(key, s), target)) { shift = s; return true; }
    return false;
}

}  // namespace alien::dj
