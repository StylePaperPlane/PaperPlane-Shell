#pragma once

#include <string>

namespace transportcrypto {

std::string EncodeTransportMessage(const std::string& plainJson);
bool DecodeTransportMessage(
    const std::string& encryptedMessage,
    std::string& plainJson);

}  // namespace transportcrypto
