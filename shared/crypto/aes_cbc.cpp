#include "aes.h"
#include "aes_core.h"

#include <sstream>
#include <cstring>

namespace aes128cbc {

std::vector<uint8_t> wstringToUtf16LeBytes(const std::wstring& text) {
    std::vector<uint8_t> out;
    out.resize(text.size() * sizeof(wchar_t));
    if (!text.empty()) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(text.data());
        std::memcpy(out.data(), p, out.size());
    }
    return out;
}

static void pkcs7Pad(std::vector<uint8_t>& data) {
    size_t padLen = 16 - (data.size() % 16);
    if (padLen == 0) padLen = 16;
    data.insert(data.end(), padLen, static_cast<uint8_t>(padLen));
}

std::string bytesToHex(const std::vector<uint8_t>& data) {
    static const char* hex = "0123456789abcdef";
    std::string s;
    s.resize(data.size() * 2);
    for (size_t i = 0; i < data.size(); ++i) {
        s[2 * i]     = hex[(data[i] >> 4) & 0xF];
        s[2 * i + 1] = hex[data[i] & 0xF];
    }
    return s;
}

std::vector<uint8_t> hexToBytes(const std::string& hex) {
    std::vector<uint8_t> out;
    if (hex.size() % 2 != 0) return out;
    out.reserve(hex.size() / 2);
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = val(hex[i]);
        int lo = val(hex[i + 1]);
        if (hi < 0 || lo < 0) { out.clear(); return out; }
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

std::vector<uint8_t> encrypt(const std::vector<uint8_t>& plaintext,
                             const std::array<uint8_t, 16>& key,
                             const std::array<uint8_t, 16>& iv) {
    std::vector<uint8_t> input = plaintext;
    pkcs7Pad(input);
    std::vector<uint8_t> out(input.size());

    Aes128KeySchedule ks = expandKey(key);
    std::array<uint8_t, 16> prev = iv;

    for (size_t offset = 0; offset < input.size(); offset += 16) {
        uint8_t block[16];
        for (int i = 0; i < 16; ++i) block[i] = static_cast<uint8_t>(input[offset + i] ^ prev[i]);
        cipherBlock(block, ks);
        for (int i = 0; i < 16; ++i) {
            out[offset + i] = block[i];
            prev[i] = block[i];
        }
    }
    return out;
}

std::string encryptWideToHex(const std::wstring& text,
                             const std::array<uint8_t, 16>& key,
                             const std::array<uint8_t, 16>& iv) {
    std::vector<uint8_t> bytes = wstringToUtf16LeBytes(text);
    std::vector<uint8_t> cipher = encrypt(bytes, key, iv);
    return bytesToHex(cipher);
}

static bool pkcs7Unpad(std::vector<uint8_t>& data) {
    if (data.empty() || (data.size() % 16 != 0)) return false;
    uint8_t pad = data.back();
    if (pad == 0 || pad > 16) return false;
    if (pad > data.size()) return false;
    for (size_t i = 0; i < pad; ++i) {
        if (data[data.size() - 1 - i] != pad) return false;
    }
    data.resize(data.size() - pad);
    return true;
}

std::vector<uint8_t> decrypt(const std::vector<uint8_t>& ciphertext,
                             const std::array<uint8_t, 16>& key,
                             const std::array<uint8_t, 16>& iv) {
    if (ciphertext.empty() || (ciphertext.size() % 16 != 0)) return {};
    std::vector<uint8_t> out(ciphertext.size());

    Aes128KeySchedule ks = expandKey(key);
    std::array<uint8_t, 16> prev = iv;

    for (size_t offset = 0; offset < ciphertext.size(); offset += 16) {
        uint8_t block[16];
        for (int i = 0; i < 16; ++i) block[i] = ciphertext[offset + i];
        uint8_t savedCt[16];
        std::memcpy(savedCt, block, 16);
        decipherBlock(block, ks);
        for (int i = 0; i < 16; ++i) {
            out[offset + i] = static_cast<uint8_t>(block[i] ^ prev[i]);
        }
        for (int i = 0; i < 16; ++i) prev[i] = savedCt[i];
    }
    if (!pkcs7Unpad(out)) return {};
    return out;
}

static std::wstring bytesToWstringUtf16Le(const std::vector<uint8_t>& data) {
    if (data.empty()) return std::wstring();
    if (data.size() % sizeof(wchar_t) != 0) return std::wstring();
    std::wstring out;
    out.resize(data.size() / sizeof(wchar_t));
    std::memcpy(&out[0], data.data(), data.size());
    return out;
}

std::wstring decryptHexToWide(const std::string& hex,
                              const std::array<uint8_t, 16>& key,
                              const std::array<uint8_t, 16>& iv) {
    std::vector<uint8_t> ct = hexToBytes(hex);
    std::vector<uint8_t> pt = decrypt(ct, key, iv);
    return bytesToWstringUtf16Le(pt);
}

}

