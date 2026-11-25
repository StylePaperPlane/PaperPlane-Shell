#pragma once

#include <cstddef>
#include <string>

#if defined(_MSC_VER)
#define RPC_OBFUSCATED_STRING_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define RPC_OBFUSCATED_STRING_NOINLINE __attribute__((noinline))
#else
#define RPC_OBFUSCATED_STRING_NOINLINE
#endif

namespace rpc::api {

inline constexpr unsigned char kStringObfuscationKey = 0x5A;

inline char* XorDecrypt(char* buffer, size_t length) {
    for (size_t index = 0; index < length; ++index) {
        buffer[index] ^= kStringObfuscationKey;
    }
    return buffer;
}

inline wchar_t* XorDecrypt(wchar_t* buffer, size_t length) {
    for (size_t index = 0; index < length; ++index) {
        buffer[index] ^= kStringObfuscationKey;
    }
    return buffer;
}

template <size_t Capacity>
inline void SecureWipe(char (&buffer)[Capacity]) {
    volatile char* bytes = buffer;
    for (size_t index = 0; index < Capacity; ++index) {
        bytes[index] = 0;
    }
}

template <size_t Capacity>
inline void SecureWipe(wchar_t (&buffer)[Capacity]) {
    volatile wchar_t* units = buffer;
    for (size_t index = 0; index < Capacity; ++index) {
        units[index] = 0;
    }
}

template <size_t Capacity, unsigned char Key = kStringObfuscationKey>
class ObfuscatedAscii {
public:
    constexpr ObfuscatedAscii(const char (&plaintext)[Capacity]) : data_{} {
        static_assert(Capacity > 0);
        for (size_t index = 0; index < Capacity; ++index) {
            data_[index] =
                static_cast<unsigned char>(plaintext[index]) ^ Key;
        }
    }

    template <size_t OutputCapacity>
    RPC_OBFUSCATED_STRING_NOINLINE
    void Decode(char (&output)[OutputCapacity]) const {
        static_assert(OutputCapacity >= Capacity);
        for (size_t index = 0; index < Capacity; ++index) {
            output[index] = static_cast<char>(data_[index] ^ Key);
        }
        for (size_t index = Capacity; index < OutputCapacity; ++index) {
            output[index] = 0;
        }
    }

    template <size_t OutputCapacity>
    RPC_OBFUSCATED_STRING_NOINLINE
    void Decode(wchar_t (&output)[OutputCapacity]) const {
        static_assert(OutputCapacity >= Capacity);
        for (size_t index = 0; index < Capacity; ++index) {
            output[index] = static_cast<wchar_t>(data_[index] ^ Key);
        }
        for (size_t index = Capacity; index < OutputCapacity; ++index) {
            output[index] = 0;
        }
    }

    constexpr size_t Size() const {
        return Capacity;
    }

private:
    unsigned char data_[Capacity];
};

template <size_t Capacity, unsigned char Key = kStringObfuscationKey>
using WideObfuscatedAscii = ObfuscatedAscii<Capacity, Key>;

template <size_t Capacity>
RPC_OBFUSCATED_STRING_NOINLINE
std::string DecodeString(const ObfuscatedAscii<Capacity>& value) {
    char buffer[Capacity]{};
    value.Decode(buffer);
    std::string result(buffer);
    SecureWipe(buffer);
    return result;
}

template <size_t Capacity>
RPC_OBFUSCATED_STRING_NOINLINE
std::wstring DecodeWideString(const ObfuscatedAscii<Capacity>& value) {
    wchar_t buffer[Capacity]{};
    value.Decode(buffer);
    std::wstring result(buffer);
    SecureWipe(buffer);
    return result;
}

}  // namespace rpc::api
