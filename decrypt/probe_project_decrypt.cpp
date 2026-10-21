#include <windows.h>

#include <fstream>
#include <iostream>
#include <regex>
#include <string>

#include "..\shared\rpc\transport_crypto.h"

static std::string ReadAllText(const char* path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

int main() {
    const std::string input = ReadAllText("sample_dump.txt");
    const std::regex envelopePattern(
        R"JSON(\{"ver"\s*:\s*"([^"]+)"\s*,\s*"nonce"\s*:\s*"([0-9a-fA-F]+)"\s*,\s*"payload"\s*:\s*"([0-9a-fA-F]+)"\s*,\s*"mac"\s*:\s*"([0-9a-fA-F]+)"\s*\})JSON");

    std::sregex_iterator it(input.begin(), input.end(), envelopePattern);
    const std::sregex_iterator end;
    int index = 0;

    for (; it != end; ++it) {
        ++index;
        std::string plain;
        std::cout << "---- Message " << index << " ----\n";
        if (transportcrypto::DecryptJsonEnvelope(it->str(), plain)) {
            std::cout << plain << "\n";
        }
        else {
            std::cout << "[decrypt failed]\n";
        }
        std::cout << "\n";
    }

    return 0;
}
