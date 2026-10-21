#pragma once

#include <cstddef>

static constexpr unsigned char kXorKey = 0x5A;

inline char* XorDecrypt(char* buffer, size_t length) {
    for (size_t index = 0; index < length; ++index) {
        buffer[index] ^= kXorKey;
    }
    return buffer;
}

inline wchar_t* XorDecrypt(wchar_t* buffer, size_t length) {
    for (size_t index = 0; index < length; ++index) {
        buffer[index] ^= kXorKey;
    }
    return buffer;
}
