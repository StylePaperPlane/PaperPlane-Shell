#include "aes_core.h"
#include "aes_tables.h"

namespace aes128cbc {

    static inline uint8_t gmul2(uint8_t x) {
        uint8_t r = x << 1;
        if (x & 0x80) r ^= 0x1b;
        return r;
    }

    static inline uint8_t gmul3(uint8_t x) {
        return static_cast<uint8_t>(gmul2(x) ^ x);
    }

    static void subBytes(uint8_t s[16]) {
        for (int i = 0; i < 16; ++i) s[i] = SBOX[s[i]];
    }

    static void shiftRows(uint8_t s[16]) {
        uint8_t t[16];
        t[0] = s[0];  t[4] = s[4];  t[8] = s[8];  t[12] = s[12];
        t[1] = s[6];  t[5] = s[9];  t[9] = s[13]; t[13] = s[1];
        t[2] = s[10]; t[6] = s[14]; t[10] = s[2]; t[14] = s[7];
        t[3] = s[15]; t[7] = s[3];  t[11] = s[5]; t[15] = s[11];
        for (int i = 0; i < 16; ++i) s[i] = t[i];
    }

    static void invShiftRows(uint8_t s[16]) {
        uint8_t t[16];
        t[0]  = s[0];t[1]  = s[13];t[2]  = s[10];t[3]  = s[7];
        t[4]  = s[4];t[5]  = s[11];t[6]  = s[1];t[7]  = s[14];
        t[8]  = s[8];t[9]  = s[5];t[10] = s[2];t[11] = s[15];
        t[12] = s[12];t[13] = s[9];t[14] = s[6];t[15] = s[3];
        for (int i = 0; i < 16; ++i) s[i] = t[i];
    }

    static void mixColumns(uint8_t s[16]) {
        for (int c = 0; c < 4; ++c) {
            int i = 4 * c;
            uint8_t a0 = s[i+0], a1 = s[i+1], a2 = s[i+2], a3 = s[i+3];
            s[i+0] = static_cast<uint8_t>(gmul2(a0) ^ gmul3(a1) ^ a2 ^ a3);
            s[i+1] = static_cast<uint8_t>(a0 ^ gmul2(a1) ^ gmul3(a2) ^ a3);
            s[i+2] = static_cast<uint8_t>(a0 ^ a1 ^ gmul2(a2) ^ gmul3(a3));
            s[i+3] = static_cast<uint8_t>(gmul3(a0) ^ a1 ^ a2 ^ gmul2(a3));
        }
    }

    static void addRoundKey(uint8_t s[16], const uint8_t* rk) {
        for (int i = 0; i < 16; ++i) s[i] ^= rk[i];
    }

    Aes128KeySchedule expandKey(const std::array<uint8_t, 16>& key) {
        Aes128KeySchedule ks{};
        for (int i = 0; i < 16; ++i) ks.roundKeys[i] = key[i];
        int bytesGen = 16;
        int rconIdx = 0;
        uint8_t temp[4];
        while (bytesGen < 176) {
            for (int i = 0; i < 4; ++i) temp[i] = ks.roundKeys[bytesGen - 4 + i];
            if (bytesGen % 16 == 0) {
                uint8_t t = temp[0];
                temp[0] = temp[1]; temp[1] = temp[2]; temp[2] = temp[3]; temp[3] = t;
                temp[0] = SBOX[temp[0]]; temp[1] = SBOX[temp[1]]; temp[2] = SBOX[temp[2]]; temp[3] = SBOX[temp[3]];
                temp[0] ^= RCON[rconIdx++];
            }
            for (int i = 0; i < 4; ++i) {
                ks.roundKeys[bytesGen] = static_cast<uint8_t>(ks.roundKeys[bytesGen - 16] ^ temp[i]);
                ++bytesGen;
            }
        }
        return ks;
    }

// 全局块掩码
    constexpr uint8_t BLOCK_MASK = 0x5a;

    void cipherBlock(uint8_t block[16], const Aes128KeySchedule& ks) {
        // 加密前全局 XOR
        for (int i = 0; i < 16; ++i) block[i] ^= BLOCK_MASK;

        uint8_t state[16];
        for (int i = 0; i < 16; ++i) state[i] = block[i];

        addRoundKey(state, ks.roundKeys.data());
        for (int round = 1; round <= 9; ++round) {
            subBytes(state);
            shiftRows(state);
            mixColumns(state);
            addRoundKey(state, ks.roundKeys.data() + (16 * round));
        }
        subBytes(state);
        shiftRows(state);
        addRoundKey(state, ks.roundKeys.data() + 160);

        for (int i = 0; i < 16; ++i) block[i] = state[i];
    }

    static inline uint8_t gmul4(uint8_t x) { return gmul2(gmul2(x)); }
    static inline uint8_t gmul8(uint8_t x) { return gmul2(gmul4(x)); }
    static inline uint8_t gmul9(uint8_t x) { return static_cast<uint8_t>(gmul8(x) ^ x); }
    static inline uint8_t gmul11(uint8_t x){ return static_cast<uint8_t>(gmul8(x) ^ gmul2(x) ^ x); }
    static inline uint8_t gmul13(uint8_t x){ return static_cast<uint8_t>(gmul8(x) ^ gmul4(x) ^ x); }
    static inline uint8_t gmul14(uint8_t x){ return static_cast<uint8_t>(gmul8(x) ^ gmul4(x) ^ gmul2(x)); }

    static void invSubBytes(uint8_t s[16]) {
        for (int i = 0; i < 16; ++i) s[i] = INV_SBOX[s[i]];
    }

    static void invMixColumns(uint8_t s[16]) {
        for (int c = 0; c < 4; ++c) {
            int i = 4 * c;
            uint8_t a0 = s[i+0], a1 = s[i+1], a2 = s[i+2], a3 = s[i+3];
            s[i+0] = static_cast<uint8_t>(gmul14(a0) ^ gmul11(a1) ^ gmul13(a2) ^ gmul9(a3));
            s[i+1] = static_cast<uint8_t>(gmul9(a0)  ^ gmul14(a1) ^ gmul11(a2) ^ gmul13(a3));
            s[i+2] = static_cast<uint8_t>(gmul13(a0) ^ gmul9(a1)  ^ gmul14(a2) ^ gmul11(a3));
            s[i+3] = static_cast<uint8_t>(gmul11(a0) ^ gmul13(a1) ^ gmul9(a2)  ^ gmul14(a3));
        }
    }

    void decipherBlock(uint8_t block[16], const Aes128KeySchedule& ks) {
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

        // 解密后全局 XOR
        for (int i = 0; i < 16; ++i) block[i] = state[i] ^ BLOCK_MASK;
    }

} // namespace aes128cbc
