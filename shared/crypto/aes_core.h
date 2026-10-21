#pragma once

#include <array>
#include <cstdint>

namespace aes128cbc {

struct Aes128KeySchedule {
    std::array<uint8_t, 176> roundKeys;
};

// Expand 16-byte key into 176-byte round keys (AES-128)
Aes128KeySchedule expandKey(const std::array<uint8_t, 16>& key);

// Encrypt a single 16-byte block
void cipherBlock(uint8_t block[16], const Aes128KeySchedule& ks);

// Decrypt a single 16-byte block
void decipherBlock(uint8_t block[16], const Aes128KeySchedule& ks);

}


