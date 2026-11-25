#include "transport_crypto.h"

#include <Windows.h>
#include <bcrypt.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "aes.h"
#include "api_resolver.h"
#include "obfuscated_string.h"
#include "wire_json.h"

namespace {

constexpr char kTransportVersion[] = "1";
constexpr rpc::api::ObfuscatedAscii kEncodedTransportKey{
    "RpcMsgKey2026!!X"};
constexpr rpc::api::ObfuscatedAscii kEncodedMacKey{
    "RpcMsgMacKey2026!HmacSha256!!XYZ"};

template <size_t Capacity>
RPC_OBFUSCATED_STRING_NOINLINE
std::array<std::uint8_t, Capacity - 1> DecodeKey(
    const rpc::api::ObfuscatedAscii<Capacity>& encoded) {
    char buffer[Capacity]{};
    encoded.Decode(buffer);
    std::array<std::uint8_t, Capacity - 1> key{};
    for (size_t index = 0; index < key.size(); ++index) {
        key[index] = static_cast<std::uint8_t>(buffer[index]);
    }
    rpc::api::SecureWipe(buffer);
    return key;
}

std::array<std::uint8_t, 16> TransportKey() {
    return DecodeKey(kEncodedTransportKey);
}

std::array<std::uint8_t, 32> MacKey() {
    return DecodeKey(kEncodedMacKey);
}

bool FillRandomBytes(std::array<std::uint8_t, 16>& bytes) {
    const auto genRandom =
        rpc::api::Resolve<decltype(&BCryptGenRandom)>(
            rpc::api::H_BCryptGenRandom);
    return genRandom != nullptr &&
        genRandom(
               nullptr,
               reinterpret_cast<PUCHAR>(bytes.data()),
               static_cast<ULONG>(bytes.size()),
               BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

bool HexToNonce(
    const std::string& nonceHex,
    std::array<std::uint8_t, 16>& nonce) {
    const auto nonceBytes = aes128cbc::hexToBytes(nonceHex);
    if (nonceBytes.size() != nonce.size()) {
        return false;
    }
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce[index] = nonceBytes[index];
    }
    return true;
}

bool ComputeEnvelopeMac(
    const std::string& version,
    const std::string& nonceHex,
    const std::string& payloadHex,
    std::string& macHex) {
    const auto openAlgorithmProvider =
        rpc::api::Resolve<decltype(&BCryptOpenAlgorithmProvider)>(
            rpc::api::H_BCryptOpenAlgorithmProvider);
    const auto getProperty =
        rpc::api::Resolve<decltype(&BCryptGetProperty)>(
            rpc::api::H_BCryptGetProperty);
    const auto createHash =
        rpc::api::Resolve<decltype(&BCryptCreateHash)>(
            rpc::api::H_BCryptCreateHash);
    const auto hashData =
        rpc::api::Resolve<decltype(&BCryptHashData)>(
            rpc::api::H_BCryptHashData);
    const auto finishHash =
        rpc::api::Resolve<decltype(&BCryptFinishHash)>(
            rpc::api::H_BCryptFinishHash);
    const auto destroyHash =
        rpc::api::Resolve<decltype(&BCryptDestroyHash)>(
            rpc::api::H_BCryptDestroyHash);
    const auto closeAlgorithmProvider =
        rpc::api::Resolve<decltype(&BCryptCloseAlgorithmProvider)>(
            rpc::api::H_BCryptCloseAlgorithmProvider);
    if (openAlgorithmProvider == nullptr ||
        getProperty == nullptr ||
        createHash == nullptr ||
        hashData == nullptr ||
        finishHash == nullptr ||
        destroyHash == nullptr ||
        closeAlgorithmProvider == nullptr) {
        return false;
    }

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (openAlgorithmProvider(
            &algorithm,
            BCRYPT_SHA256_ALGORITHM,
            nullptr,
            BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) {
        return false;
    }

    bool success = false;
    do {
        DWORD objectLength = 0;
        DWORD bytesCopied = 0;
        if (getProperty(
                algorithm,
                BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectLength),
                sizeof(objectLength),
                &bytesCopied,
                0) < 0) {
            break;
        }

        DWORD hashLength = 0;
        if (getProperty(
                algorithm,
                BCRYPT_HASH_LENGTH,
                reinterpret_cast<PUCHAR>(&hashLength),
                sizeof(hashLength),
                &bytesCopied,
                0) < 0) {
            break;
        }

        std::vector<unsigned char> hashObject(objectLength);
        std::vector<unsigned char> hashValue(hashLength);
        const auto& key = MacKey();
        if (createHash(
                algorithm,
                &hash,
                hashObject.data(),
                static_cast<ULONG>(hashObject.size()),
                const_cast<PUCHAR>(
                    reinterpret_cast<const UCHAR*>(key.data())),
                static_cast<ULONG>(key.size()),
                0) < 0) {
            break;
        }

        const std::string macInput =
            version + ":" + nonceHex + ":" + payloadHex;
        if (hashData(
                hash,
                const_cast<PUCHAR>(
                    reinterpret_cast<const UCHAR*>(macInput.data())),
                static_cast<ULONG>(macInput.size()),
                0) < 0 ||
            finishHash(
                hash,
                hashValue.data(),
                static_cast<ULONG>(hashValue.size()),
                0) < 0) {
            break;
        }

        macHex = aes128cbc::bytesToHex(
            std::vector<std::uint8_t>(
                hashValue.begin(),
                hashValue.end()));
        success = true;
    } while (false);

    if (hash != nullptr) {
        destroyHash(hash);
    }
    closeAlgorithmProvider(algorithm, 0);
    return success;
}

bool FixedTimeEquals(
    const std::string& left,
    const std::string& right) {
    if (left.size() != right.size()) {
        return false;
    }
    unsigned char difference = 0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        difference |= static_cast<unsigned char>(
            left[index] ^ right[index]);
    }
    return difference == 0;
}

std::string EncryptEnvelope(const std::string& plainJson) {
    std::array<std::uint8_t, 16> nonce{};
    if (!FillRandomBytes(nonce)) {
        return {};
    }

    const std::vector<std::uint8_t> plainBytes(
        plainJson.begin(),
        plainJson.end());
    const auto cipherBytes =
        aes128cbc::encrypt(plainBytes, TransportKey(), nonce);
    const std::string nonceHex = aes128cbc::bytesToHex(
        std::vector<std::uint8_t>(nonce.begin(), nonce.end()));
    const std::string payloadHex =
        aes128cbc::bytesToHex(cipherBytes);

    std::string macHex;
    if (!ComputeEnvelopeMac(
            kTransportVersion,
            nonceHex,
            payloadHex,
            macHex)) {
        return {};
    }

    return "{\"ver\": \"" + std::string(kTransportVersion) +
        "\", \"nonce\": \"" + nonceHex +
        "\", \"payload\": \"" + payloadHex +
        "\", \"mac\": \"" + macHex + "\"}";
}

bool DecryptEnvelope(
    const std::string& envelope,
    std::string& plainJson) {
    std::string version;
    std::string nonceHex;
    std::string payloadHex;
    std::string macHex;
    if (!wire_json::ExtractJsonStringField(envelope, "ver", version) ||
        !wire_json::ExtractJsonStringField(envelope, "nonce", nonceHex) ||
        !wire_json::ExtractJsonStringField(envelope, "payload", payloadHex) ||
        !wire_json::ExtractJsonStringField(envelope, "mac", macHex) ||
        version != kTransportVersion) {
        return false;
    }

    std::string expectedMac;
    if (!ComputeEnvelopeMac(
            version,
            nonceHex,
            payloadHex,
            expectedMac) ||
        !FixedTimeEquals(macHex, expectedMac)) {
        return false;
    }

    std::array<std::uint8_t, 16> nonce{};
    if (!HexToNonce(nonceHex, nonce)) {
        return false;
    }

    const auto cipherBytes = aes128cbc::hexToBytes(payloadHex);
    if (cipherBytes.empty()) {
        return false;
    }
    const auto plainBytes =
        aes128cbc::decrypt(cipherBytes, TransportKey(), nonce);
    if (plainBytes.empty()) {
        return false;
    }
    plainJson.assign(plainBytes.begin(), plainBytes.end());
    return true;
}

}  // namespace

namespace transportcrypto {

std::string EncodeTransportMessage(const std::string& plainJson) {
    return EncryptEnvelope(plainJson);
}

bool DecodeTransportMessage(
    const std::string& encryptedMessage,
    std::string& plainJson) {
    return DecryptEnvelope(encryptedMessage, plainJson);
}

}  // namespace transportcrypto
