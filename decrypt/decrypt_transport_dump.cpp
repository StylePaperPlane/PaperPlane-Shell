#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "..\shared\diagnostics\diag_log.h"

#pragma comment(lib, "Bcrypt.lib")

namespace {

const std::array<uint8_t, 16>& GetTransportKey() {
    static const std::array<uint8_t, 16> key = {
        'R', 'p', 'c', 'M', 's', 'g', 'K', 'e',
        'y', '2', '0', '2', '6', '!', '!', 'X'
    };
    return key;
}

const std::array<uint8_t, 32>& GetMacKey() {
    static const std::array<uint8_t, 32> key = {
        'R', 'p', 'c', 'M', 's', 'g', 'M', 'a',
        'c', 'K', 'e', 'y', '2', '0', '2', '6',
        '!', 'H', 'm', 'a', 'c', 'S', 'h', 'a',
        '2', '5', '6', '!', '!', 'X', 'Y', 'Z'
    };
    return key;
}

std::vector<uint8_t> HexToBytes(const std::string& hex) {
    if (hex.size() % 2 != 0) {
        return {};
    }

    auto toNibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };

    std::vector<uint8_t> bytes;
    bytes.reserve(hex.size() / 2);

    for (size_t i = 0; i < hex.size(); i += 2) {
        const int hi = toNibble(hex[i]);
        const int lo = toNibble(hex[i + 1]);
        if (hi < 0 || lo < 0) {
            return {};
        }
        bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }

    return bytes;
}

std::string BytesToHex(const std::vector<uint8_t>& bytes) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (uint8_t b : bytes) {
        out << std::setw(2) << static_cast<int>(b);
    }
    return out.str();
}

bool FixedTimeEquals(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) {
        return false;
    }

    unsigned char diff = 0;
    for (size_t i = 0; i < left.size(); ++i) {
        diff |= static_cast<unsigned char>(left[i] ^ right[i]);
    }

    return diff == 0;
}

bool ComputeMac(const std::string& version,
    const std::string& nonceHex,
    const std::string& payloadHex,
    std::string& macHex) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;

    if (BCryptOpenAlgorithmProvider(
        &algorithm,
        BCRYPT_SHA256_ALGORITHM,
        nullptr,
        BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) {
        return false;
    }

    bool ok = false;
    do {
        DWORD objectLength = 0;
        DWORD hashLength = 0;
        DWORD bytesDone = 0;

        if (BCryptGetProperty(
            algorithm,
            BCRYPT_OBJECT_LENGTH,
            reinterpret_cast<PUCHAR>(&objectLength),
            sizeof(objectLength),
            &bytesDone,
            0) < 0) {
            break;
        }

        if (BCryptGetProperty(
            algorithm,
            BCRYPT_HASH_LENGTH,
            reinterpret_cast<PUCHAR>(&hashLength),
            sizeof(hashLength),
            &bytesDone,
            0) < 0) {
            break;
        }

        std::vector<uint8_t> hashObject(objectLength);
        std::vector<uint8_t> hashValue(hashLength);
        const auto& macKey = GetMacKey();
        const std::string macInput = version + ":" + nonceHex + ":" + payloadHex;

        if (BCryptCreateHash(
            algorithm,
            &hash,
            hashObject.data(),
            static_cast<ULONG>(hashObject.size()),
            const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(macKey.data())),
            static_cast<ULONG>(macKey.size()),
            0) < 0) {
            break;
        }

        if (BCryptHashData(
            hash,
            const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(macInput.data())),
            static_cast<ULONG>(macInput.size()),
            0) < 0) {
            break;
        }

        if (BCryptFinishHash(
            hash,
            hashValue.data(),
            static_cast<ULONG>(hashValue.size()),
            0) < 0) {
            break;
        }

        macHex = BytesToHex(hashValue);
        ok = true;
    } while (false);

    if (hash) {
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}

bool RemovePkcs7(std::vector<uint8_t>& bytes) {
    if (bytes.empty() || bytes.size() % 16 != 0) {
        return false;
    }

    const uint8_t pad = bytes.back();
    if (pad == 0 || pad > 16 || pad > bytes.size()) {
        return false;
    }

    for (size_t i = 0; i < pad; ++i) {
        if (bytes[bytes.size() - 1 - i] != pad) {
            return false;
        }
    }

    bytes.resize(bytes.size() - pad);
    return true;
}

namespace aes128cbc {

struct Aes128KeySchedule {
    std::array<uint8_t, 176> roundKeys;
};

static constexpr uint8_t SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static constexpr uint8_t RCON[10] = {
    0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1B,0x36
};

static constexpr uint8_t INV_SBOX[256] = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d
};

static inline uint8_t gmul2(uint8_t x) {
    uint8_t r = x << 1;
    if (x & 0x80) r ^= 0x1b;
    return r;
}

static inline uint8_t gmul3(uint8_t x) {
    return static_cast<uint8_t>(gmul2(x) ^ x);
}

static inline uint8_t gmul4(uint8_t x) { return gmul2(gmul2(x)); }
static inline uint8_t gmul8(uint8_t x) { return gmul2(gmul4(x)); }
static inline uint8_t gmul9(uint8_t x) { return static_cast<uint8_t>(gmul8(x) ^ x); }
static inline uint8_t gmul11(uint8_t x) { return static_cast<uint8_t>(gmul8(x) ^ gmul2(x) ^ x); }
static inline uint8_t gmul13(uint8_t x) { return static_cast<uint8_t>(gmul8(x) ^ gmul4(x) ^ x); }
static inline uint8_t gmul14(uint8_t x) { return static_cast<uint8_t>(gmul8(x) ^ gmul4(x) ^ gmul2(x)); }

static void addRoundKey(uint8_t s[16], const uint8_t* rk) {
    for (int i = 0; i < 16; ++i) s[i] ^= rk[i];
}

static void invShiftRows(uint8_t s[16]) {
    uint8_t t[16];
    t[0] = s[0];t[1] = s[13];t[2] = s[10];t[3] = s[7];
    t[4] = s[4];t[5] = s[11];t[6] = s[1];t[7] = s[14];
    t[8] = s[8];t[9] = s[5];t[10] = s[2];t[11] = s[15];
    t[12] = s[12];t[13] = s[9];t[14] = s[6];t[15] = s[3];
    for (int i = 0; i < 16; ++i) s[i] = t[i];
}

static void invSubBytes(uint8_t s[16]) {
    for (int i = 0; i < 16; ++i) s[i] = INV_SBOX[s[i]];
}

static void invMixColumns(uint8_t s[16]) {
    for (int c = 0; c < 4; ++c) {
        const int i = 4 * c;
        const uint8_t a0 = s[i + 0], a1 = s[i + 1], a2 = s[i + 2], a3 = s[i + 3];
        s[i + 0] = static_cast<uint8_t>(gmul14(a0) ^ gmul11(a1) ^ gmul13(a2) ^ gmul9(a3));
        s[i + 1] = static_cast<uint8_t>(gmul9(a0) ^ gmul14(a1) ^ gmul11(a2) ^ gmul13(a3));
        s[i + 2] = static_cast<uint8_t>(gmul13(a0) ^ gmul9(a1) ^ gmul14(a2) ^ gmul11(a3));
        s[i + 3] = static_cast<uint8_t>(gmul11(a0) ^ gmul13(a1) ^ gmul9(a2) ^ gmul14(a3));
    }
}

Aes128KeySchedule ExpandKey(const std::array<uint8_t, 16>& key) {
    Aes128KeySchedule ks{};
    for (int i = 0; i < 16; ++i) ks.roundKeys[i] = key[i];

    int bytesGenerated = 16;
    int rconIndex = 0;
    uint8_t temp[4];

    while (bytesGenerated < 176) {
        for (int i = 0; i < 4; ++i) temp[i] = ks.roundKeys[bytesGenerated - 4 + i];
        if (bytesGenerated % 16 == 0) {
            const uint8_t t = temp[0];
            temp[0] = temp[1];
            temp[1] = temp[2];
            temp[2] = temp[3];
            temp[3] = t;
            temp[0] = SBOX[temp[0]];
            temp[1] = SBOX[temp[1]];
            temp[2] = SBOX[temp[2]];
            temp[3] = SBOX[temp[3]];
            temp[0] ^= RCON[rconIndex++];
        }

        for (int i = 0; i < 4; ++i) {
            ks.roundKeys[bytesGenerated] = static_cast<uint8_t>(ks.roundKeys[bytesGenerated - 16] ^ temp[i]);
            ++bytesGenerated;
        }
    }

    return ks;
}

void DecipherBlock(uint8_t block[16], const Aes128KeySchedule& ks) {
    uint8_t state[16];
    for (int i = 0; i < 16; ++i) state[i] = block[i];

    addRoundKey(state, ks.roundKeys.data() + 160);
    for (int round = 9; round >= 1; --round) {
        invShiftRows(state);
        invSubBytes(state);
        addRoundKey(state, ks.roundKeys.data() + (16 * round));
        invMixColumns(state);
    }
    invShiftRows(state);
    invSubBytes(state);
    addRoundKey(state, ks.roundKeys.data());

    for (int i = 0; i < 16; ++i) block[i] = state[i] ^ 0x5a;
}

} // namespace aes128cbc

bool DecryptEnvelope(const std::string& version,
    const std::string& nonceHex,
    const std::string& payloadHex,
    const std::string& macHex,
    std::string& plaintext) {
    if (version != "1") {
        return false;
    }

    std::string expectedMac;
    if (!ComputeMac(version, nonceHex, payloadHex, expectedMac)) {
        return false;
    }

    if (!FixedTimeEquals(expectedMac, macHex)) {
        return false;
    }

    const std::vector<uint8_t> nonce = HexToBytes(nonceHex);
    const std::vector<uint8_t> payload = HexToBytes(payloadHex);
    if (nonce.size() != 16 || payload.empty() || payload.size() % 16 != 0) {
        return false;
    }

    std::vector<uint8_t> plainBytes(payload.size());
    const aes128cbc::Aes128KeySchedule keySchedule = aes128cbc::ExpandKey(GetTransportKey());
    std::array<uint8_t, 16> prev{};
    for (size_t i = 0; i < 16; ++i) {
        prev[i] = nonce[i];
    }

    for (size_t offset = 0; offset < payload.size(); offset += 16) {
        uint8_t block[16] = {};

        for (size_t i = 0; i < 16; ++i) {
            block[i] = payload[offset + i];
        }

        uint8_t savedCipher[16] = {};
        for (size_t i = 0; i < 16; ++i) savedCipher[i] = block[i];
        aes128cbc::DecipherBlock(block, keySchedule);

        for (size_t i = 0; i < 16; ++i) {
            plainBytes[offset + i] = static_cast<uint8_t>(block[i] ^ prev[i]);
            prev[i] = savedCipher[i];
        }
    }

    if (!RemovePkcs7(plainBytes)) {
        return false;
    }

    plaintext.assign(plainBytes.begin(), plainBytes.end());
    return true;
}

std::string ReadAllText(const char* path) {
    if (path) {
        std::ifstream input(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    }

    return std::string((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
}

} // namespace

int main(int argc, char* argv[]) {
    const std::string input = ReadAllText(argc > 1 ? argv[1] : nullptr);
    if (input.empty()) {
        DEBUG_ERROR("Usage: decrypt_transport_dump.exe <dump.txt>\n");
        DEBUG_ERROR("Or pipe the dump content to stdin.\n");
        return 1;
    }

    const std::regex envelopePattern(
        R"JSON(\{"ver"\s*:\s*"([^"]+)"\s*,\s*"nonce"\s*:\s*"([0-9a-fA-F]+)"\s*,\s*"payload"\s*:\s*"([0-9a-fA-F]+)"\s*,\s*"mac"\s*:\s*"([0-9a-fA-F]+)"\s*\})JSON");

    std::sregex_iterator it(input.begin(), input.end(), envelopePattern);
    const std::sregex_iterator end;

    int index = 0;
    for (; it != end; ++it) {
        ++index;
        const std::string version = (*it)[1].str();
        const std::string nonceHex = (*it)[2].str();
        const std::string payloadHex = (*it)[3].str();
        const std::string macHex = (*it)[4].str();

        std::string plaintext;
        DEBUG_LOG("---- Message ", index, " ----\n");
        if (DecryptEnvelope(version, nonceHex, payloadHex, macHex, plaintext)) {
            DEBUG_LOG(plaintext, '\n');
        }
        else {
            DEBUG_ERROR("[decrypt failed]\n");
        }
        DEBUG_LOG('\n');
    }

    if (index == 0) {
        DEBUG_ERROR("No transport envelopes found.\n");
        return 2;
    }

    return 0;
}
