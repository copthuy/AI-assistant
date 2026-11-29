#ifndef GEMINI_ESP32_SORT_ORDER_H
#define GEMINI_ESP32_SORT_ORDER_H

#include <cstdint>

// Insertion-sort an index array by an epoch-like key. Alarm and event lists
// are tiny (<=10), so this is simpler and cheaper than pulling in std::sort.
template <typename EpochAt>
inline void sortOrderByEpoch(uint8_t* order, uint8_t count, EpochAt epochAt) {
    for (uint8_t i = 1; i < count; ++i) {
        const uint8_t key = order[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && epochAt(order[j]) > epochAt(key)) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }
}

#endif  // GEMINI_ESP32_SORT_ORDER_H
