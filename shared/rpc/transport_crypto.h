#pragma once

#include <array>
#include <bcrypt.h>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

#include "..\crypto\aes.h"

#pragma comment(lib, "Bcrypt.lib")

namespace transportcrypto {

    inline const char* GetTransportVersion() {
        return "1";
    }

    inline const std::array<uint8_t, 16>& GetTransportKey() {
        static const std::array<uint8_t, 16> kTransportKey = {
                'R', 'p', 'c', 'M', 's', 'g', 'K', 'e',
                'y', '2', '0', '2', '6', '!', '!', 'X'
        };
        return kTransportKey;
    }

    inline const std::array<uint8_t, 32>& GetMacKey() {
        static const std::array<uint8_t, 32> kMacKey = {
                'R', 'p', 'c', 'M', 's', 'g', 'M', 'a',
                'c', 'K', 'e', 'y', '2', '0', '2', '6',
                '!', 'H', 'm', 'a', 'c', 'S', 'h', 'a',
                '2', '5', '6', '!', '!', 'X', 'Y', 'Z'
        };
        return kMacKey;
    }

    inline std::string EscapeJsonString(const std::string& input) {
        std::string output;
        output.reserve(input.size());

        for (char c : input) {
            switch (c) {
                case '\"': output += "\\\""; break;
                case '\\': output += "\\\\"; break;
                case '\n': output += "\\n"; break;
                case '\r': output += "\\r"; break;
                case '\t': output += "\\t"; break;
                default: output += c; break;
            }
        }

        return output;
    }

    inline bool ExtractJsonStringField(const std::string& json, const std::string& field, std::string& value) {
        const std::string key = "\"" + field + "\"";
        size_t keyPos = json.find(key);
        if (keyPos == std::string::npos) {
            return false;
        }

        size_t colonPos = json.find(':', keyPos + key.size());
        if (colonPos == std::string::npos) {
            return false;
        }

        size_t cursor = colonPos + 1;
        while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor]))) {
            ++cursor;
        }

        if (cursor >= json.size() || json[cursor] != '"') {
            return false;
        }

        ++cursor;
        value.clear();

        while (cursor < json.size()) {
            char current = json[cursor++];
            if (current == '\\') {
                if (cursor >= json.size()) {
                    return false;
                }

                char escaped = json[cursor++];
                switch (escaped) {
                    case 'n': value += '\n'; break;
                    case 'r': value += '\r'; break;
                    case 't': value += '\t'; break;
                    case '"': value += '"'; break;
                    case '\\': value += '\\'; break;
                    default: value += escaped; break;
                }
            }
            else if (current == '"') {
                return true;
            }
            else {
                value += current;
            }
        }

        return false;
    }

    inline bool FillRandomBytes(std::array<uint8_t, 16>& bytes) {
        return BCryptGenRandom(
                nullptr,
                reinterpret_cast<PUCHAR>(bytes.data()),
                static_cast<ULONG>(bytes.size()),
                BCRYPT_USE_SYSTEM_PREFERRED_RNG
        ) == 0;
    }

    inline bool HexToNonce(const std::string& nonceHex, std::array<uint8_t, 16>& nonce) {
        std::vector<uint8_t> nonceBytes = aes128cbc::hexToBytes(nonceHex);
        if (nonceBytes.size() != nonce.size()) {
            return false;
        }

        for (size_t i = 0; i < nonce.size(); ++i) {
            nonce[i] = nonceBytes[i];
        }

        return true;
    }

    inline bool ComputeEnvelopeMac(const std::string& version,
                                   const std::string& nonceHex,
                                   const std::string& payloadHex,
                                   std::string& macHex) {
        BCRYPT_ALG_HANDLE algorithm = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;

        const NTSTATUS openStatus = BCryptOpenAlgorithmProvider(
                &algorithm,
                BCRYPT_SHA256_ALGORITHM,
                nullptr,
                BCRYPT_ALG_HANDLE_HMAC_FLAG
        );
        if (openStatus < 0) {
            return false;
        }

        bool success = false;
        do {
            DWORD objectLength = 0;
            DWORD bytesCopied = 0;
            if (BCryptGetProperty(
                    algorithm,
                    BCRYPT_OBJECT_LENGTH,
                    reinterpret_cast<PUCHAR>(&objectLength),
                    sizeof(objectLength),
                    &bytesCopied,
                    0
            ) < 0) {
                break;
            }

            DWORD hashLength = 0;
            if (BCryptGetProperty(
                    algorithm,
                    BCRYPT_HASH_LENGTH,
                    reinterpret_cast<PUCHAR>(&hashLength),
                    sizeof(hashLength),
                    &bytesCopied,
                    0
            ) < 0) {
                break;
            }

            std::vector<unsigned char> hashObject(objectLength);
            std::vector<unsigned char> hashValue(hashLength);

            const std::array<uint8_t, 32>& macKey = GetMacKey();
            if (BCryptCreateHash(
                    algorithm,
                    &hash,
                    hashObject.data(),
                    static_cast<ULONG>(hashObject.size()),
                    const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(macKey.data())),
                    static_cast<ULONG>(macKey.size()),
                    0
            ) < 0) {
                break;
            }

            const std::string macInput = version + ":" + nonceHex + ":" + payloadHex;
            if (BCryptHashData(
                    hash,
                    const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(macInput.data())),
                    static_cast<ULONG>(macInput.size()),
                    0
            ) < 0) {
                break;
            }

            if (BCryptFinishHash(
                    hash,
                    hashValue.data(),
                    static_cast<ULONG>(hashValue.size()),
                    0
            ) < 0) {
                break;
            }

            macHex = aes128cbc::bytesToHex(std::vector<uint8_t>(hashValue.begin(), hashValue.end()));
            success = true;
        } while (false);

        if (hash) {
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(algorithm, 0);
        return success;
    }

    inline bool FixedTimeEquals(const std::string& left, const std::string& right) {
        if (left.size() != right.size()) {
            return false;
        }

        unsigned char diff = 0;
        for (size_t i = 0; i < left.size(); ++i) {
            diff |= static_cast<unsigned char>(left[i] ^ right[i]);
        }

        return diff == 0;
    }

    inline std::string EncryptJsonEnvelope(const std::string& plainJson) {
        std::array<uint8_t, 16> nonce{};
        if (!FillRandomBytes(nonce)) {
            return "";
        }

        std::vector<uint8_t> plainBytes(plainJson.begin(), plainJson.end());
        std::vector<uint8_t> cipherBytes = aes128cbc::encrypt(plainBytes, GetTransportKey(), nonce);

        const std::string nonceHex = aes128cbc::bytesToHex(std::vector<uint8_t>(nonce.begin(), nonce.end()));
        const std::string payloadHex = aes128cbc::bytesToHex(cipherBytes);
        std::string macHex;
        if (!ComputeEnvelopeMac(GetTransportVersion(), nonceHex, payloadHex, macHex)) {
            return "";
        }

        return "{\"ver\": \"" + std::string(GetTransportVersion()) +
               "\", \"nonce\": \"" + nonceHex +
               "\", \"payload\": \"" + payloadHex +
               "\", \"mac\": \"" + macHex + "\"}";
    }

    inline bool DecryptJsonEnvelope(const std::string& envelopeJson, std::string& plainJson) {
        std::string version;
        std::string nonceHex;
        std::string payloadHex;
        std::string macHex;

        const bool hasVersion = ExtractJsonStringField(envelopeJson, "ver", version);
        const bool hasNonce = ExtractJsonStringField(envelopeJson, "nonce", nonceHex);
        const bool hasPayload = ExtractJsonStringField(envelopeJson, "payload", payloadHex);
        const bool hasMac = ExtractJsonStringField(envelopeJson, "mac", macHex);

        if (!hasNonce || !hasPayload) {
            return false;
        }

        if (hasVersion || hasMac) {
            if (!hasVersion || !hasMac) {
                return false;
            }

            if (version != GetTransportVersion()) {
                return false;
            }

            std::string expectedMac;
            if (!ComputeEnvelopeMac(version, nonceHex, payloadHex, expectedMac)) {
                return false;
            }

            if (!FixedTimeEquals(macHex, expectedMac)) {
                return false;
            }
        }

        std::array<uint8_t, 16> nonce{};
        if (!HexToNonce(nonceHex, nonce)) {
            return false;
        }

        std::vector<uint8_t> cipherBytes = aes128cbc::hexToBytes(payloadHex);
        if (cipherBytes.empty()) {
            return false;
        }

        std::vector<uint8_t> plainBytes = aes128cbc::decrypt(cipherBytes, GetTransportKey(), nonce);
        if (plainBytes.empty()) {
            return false;
        }

        plainJson.assign(plainBytes.begin(), plainBytes.end());
        return true;
    }

    inline bool DecodeTransportMessage(const std::string& message, std::string& plainJson) {
        std::string nonceHex;
        std::string payloadHex;
        std::string version;
        std::string macHex;

        if (ExtractJsonStringField(message, "nonce", nonceHex) &&
            ExtractJsonStringField(message, "payload", payloadHex)) {
            return DecryptJsonEnvelope(message, plainJson);
        }

        plainJson = message;
        return true;
    }

    inline std::string EncodeTransportMessage(const std::string& plainJson) {
        std::string encryptedEnvelope = EncryptJsonEnvelope(plainJson);
        if (!encryptedEnvelope.empty()) {
            return encryptedEnvelope;
        }

        return plainJson;
    }

} // namespace transportcrypto
