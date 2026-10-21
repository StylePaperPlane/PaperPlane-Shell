
// Minimal AES-128 CBC (encrypt only) implementation without external libraries
// - Input: wide string (UTF-16LE on Windows) -> bytes
// - Padding: PKCS#7
// - Output: hex string

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace aes128cbc {


// Convert std::wstring to UTF-16LE bytes on Windows
    std::vector<uint8_t> wstringToUtf16LeBytes(const std::wstring& text);

// Hex encode bytes
    std::string bytesToHex(const std::vector<uint8_t>& data);

// High-level: encrypt wide string, return hex ciphertext (AES-128-CBC, PKCS#7)
    std::string encryptWideToHex(const std::wstring& text,
                                 const std::array<uint8_t, 16>& key,
                                 const std::array<uint8_t, 16>& iv);

// Lower-level: encrypt raw bytes (AES-128-CBC, PKCS#7)
    std::vector<uint8_t> encrypt(const std::vector<uint8_t>& plaintext,
                                 const std::array<uint8_t, 16>& key,
                                 const std::array<uint8_t, 16>& iv);

// Hex decode helper
    std::vector<uint8_t> hexToBytes(const std::string& hex);

// Lower-level: decrypt raw bytes (AES-128-CBC, PKCS#7 remove)
    std::vector<uint8_t> decrypt(const std::vector<uint8_t>& ciphertext,
                                 const std::array<uint8_t, 16>& key,
                                 const std::array<uint8_t, 16>& iv);

// High-level: decrypt hex string to wide string (UTF-16LE)
    std::wstring decryptHexToWide(const std::string& hex,
                                  const std::array<uint8_t, 16>& key,
                                  const std::array<uint8_t, 16>& iv);

}


