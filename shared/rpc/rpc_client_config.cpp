#include "rpc_client_config.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace {

constexpr size_t kConfigMappingCapacity = 3;

bool SetMappingName(DWORD processId, wchar_t (&name)[kConfigMappingCapacity * 32]) {
    return swprintf_s(
               name,
               L"Local\\RpcInjection.ClientConfig.%lu",
               processId) > 0;
}

bool ConvertUtf8(
    const std::string& value,
    wchar_t* destination,
    size_t destinationCapacity) {
    if (value.empty() || destination == nullptr || destinationCapacity == 0) {
        return false;
    }

    const int written = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        value.c_str(),
        -1,
        destination,
        static_cast<int>(destinationCapacity));
    return written > 0;
}

}  // namespace

RpcClientConfigPublisher::~RpcClientConfigPublisher() {
    if (mapping_ != nullptr) {
        CloseHandle(mapping_);
    }
}

bool RpcClientConfigPublisher::Publish(
    DWORD targetProcessId,
    const RpcClientConfig& config) {
    if (config.magic != kRpcClientConfigMagic ||
        config.version != kRpcClientConfigVersion) {
        return false;
    }

    if (mapping_ != nullptr) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }

    wchar_t mappingName[kConfigMappingCapacity * 32]{};
    if (!SetMappingName(targetProcessId, mappingName)) {
        return false;
    }

    mapping_ = CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        sizeof(RpcClientConfig),
        mappingName);
    if (mapping_ == nullptr) {
        return false;
    }

    void* view = MapViewOfFile(
        mapping_,
        FILE_MAP_WRITE,
        0,
        0,
        sizeof(RpcClientConfig));
    if (view == nullptr) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
        return false;
    }

    std::memcpy(view, &config, sizeof(config));
    FlushViewOfFile(view, sizeof(config));
    UnmapViewOfFile(view);
    return true;
}

bool BuildRpcClientConfig(
    const std::string& serverAddress,
    const std::string& endpoint,
    RpcClientConfig& config,
    std::string& error) {
    config = {};
    error.clear();

    if (!IsValidRpcEndpoint(endpoint)) {
        error = "Endpoint must be a TCP port in the range 1-65535.";
        return false;
    }

    if (!ConvertUtf8(
            serverAddress,
            config.serverAddress,
            std::size(config.serverAddress))) {
        error = "Server address is empty or invalid UTF-8.";
        return false;
    }

    if (!ConvertUtf8(endpoint, config.endpoint, std::size(config.endpoint))) {
        error = "Endpoint is empty or invalid UTF-8.";
        return false;
    }

    return true;
}

bool IsValidRpcEndpoint(const std::string& endpoint) {
    if (endpoint.empty()) {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const unsigned long port = std::strtoul(endpoint.c_str(), &end, 10);
    return errno == 0 &&
        end != endpoint.c_str() &&
        *end == '\0' &&
        port >= 1 &&
        port <= 65535;
}

bool LoadRpcClientConfig(RpcClientConfig& config) {
    config = {};

    wchar_t mappingName[kConfigMappingCapacity * 32]{};
    if (!SetMappingName(GetCurrentProcessId(), mappingName)) {
        return false;
    }

    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, mappingName);
    if (mapping == nullptr) {
        return false;
    }

    void* view = MapViewOfFile(
        mapping,
        FILE_MAP_READ,
        0,
        0,
        sizeof(RpcClientConfig));
    if (view == nullptr) {
        CloseHandle(mapping);
        return false;
    }

    std::memcpy(&config, view, sizeof(config));
    UnmapViewOfFile(view);
    CloseHandle(mapping);
    return config.magic == kRpcClientConfigMagic &&
        config.version == kRpcClientConfigVersion;
}
