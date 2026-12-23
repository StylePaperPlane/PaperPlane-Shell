#include "rpc_client_config.h"

#include "api_resolver.h"
#include "obfuscated_string.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace {

constexpr size_t kConfigMappingCapacity = 3;
constexpr rpc::api::ObfuscatedAscii kConfigMappingFormat{
    "Local\\PaperPlane-Shel.ClientConfig.%lu"};

bool SetMappingName(DWORD processId, wchar_t (&name)[kConfigMappingCapacity * 32]) {
    const std::wstring format =
        rpc::api::DecodeWideString(kConfigMappingFormat);
    return swprintf_s(
               name,
               format.c_str(),
               processId) > 0;
}

bool ConvertUtf8(
    const std::string& value,
    wchar_t* destination,
    size_t destinationCapacity) {
    if (value.empty() || destination == nullptr || destinationCapacity == 0) {
        return false;
    }

    const auto multiByteToWideChar =
        rpc::api::Resolve<decltype(&MultiByteToWideChar)>(
            rpc::api::H_MultiByteToWideChar);
    if (multiByteToWideChar == nullptr) {
        return false;
    }

    const int written = multiByteToWideChar(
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
        const auto closeHandle =
            rpc::api::Resolve<decltype(&CloseHandle)>(
                rpc::api::H_CloseHandle);
        if (closeHandle != nullptr) {
            closeHandle(mapping_);
        }
    }
}

bool RpcClientConfigPublisher::Publish(
    DWORD targetProcessId,
    const RpcClientConfig& config) {
    if (config.magic != kRpcClientConfigMagic ||
        config.version != kRpcClientConfigVersion) {
        return false;
    }

    const auto closeHandle =
        rpc::api::Resolve<decltype(&CloseHandle)>(rpc::api::H_CloseHandle);
    const auto createFileMappingW =
        rpc::api::Resolve<decltype(&CreateFileMappingW)>(
            rpc::api::H_CreateFileMappingW);
    const auto mapViewOfFile =
        rpc::api::Resolve<decltype(&MapViewOfFile)>(rpc::api::H_MapViewOfFile);
    const auto flushViewOfFile =
        rpc::api::Resolve<decltype(&FlushViewOfFile)>(
            rpc::api::H_FlushViewOfFile);
    const auto unmapViewOfFile =
        rpc::api::Resolve<decltype(&UnmapViewOfFile)>(
            rpc::api::H_UnmapViewOfFile);
    if (closeHandle == nullptr ||
        createFileMappingW == nullptr ||
        mapViewOfFile == nullptr ||
        flushViewOfFile == nullptr ||
        unmapViewOfFile == nullptr) {
        return false;
    }

    if (mapping_ != nullptr) {
        closeHandle(mapping_);
        mapping_ = nullptr;
    }

    wchar_t mappingName[kConfigMappingCapacity * 32]{};
    if (!SetMappingName(targetProcessId, mappingName)) {
        return false;
    }

    mapping_ = createFileMappingW(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        sizeof(RpcClientConfig),
        mappingName);
    if (mapping_ == nullptr) {
        return false;
    }

    void* view = mapViewOfFile(
        mapping_,
        FILE_MAP_WRITE,
        0,
        0,
        sizeof(RpcClientConfig));
    if (view == nullptr) {
        closeHandle(mapping_);
        mapping_ = nullptr;
        return false;
    }

    std::memcpy(view, &config, sizeof(config));
    flushViewOfFile(view, sizeof(config));
    unmapViewOfFile(view);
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

    const auto getCurrentProcessId =
        rpc::api::Resolve<decltype(&GetCurrentProcessId)>(
            rpc::api::H_GetCurrentProcessId);
    const auto openFileMappingW =
        rpc::api::Resolve<decltype(&OpenFileMappingW)>(
            rpc::api::H_OpenFileMappingW);
    const auto mapViewOfFile =
        rpc::api::Resolve<decltype(&MapViewOfFile)>(rpc::api::H_MapViewOfFile);
    const auto unmapViewOfFile =
        rpc::api::Resolve<decltype(&UnmapViewOfFile)>(
            rpc::api::H_UnmapViewOfFile);
    const auto closeHandle =
        rpc::api::Resolve<decltype(&CloseHandle)>(rpc::api::H_CloseHandle);
    if (getCurrentProcessId == nullptr ||
        openFileMappingW == nullptr ||
        mapViewOfFile == nullptr ||
        unmapViewOfFile == nullptr ||
        closeHandle == nullptr) {
        return false;
    }

    wchar_t mappingName[kConfigMappingCapacity * 32]{};
    if (!SetMappingName(getCurrentProcessId(), mappingName)) {
        return false;
    }

    HANDLE mapping = openFileMappingW(FILE_MAP_READ, FALSE, mappingName);
    if (mapping == nullptr) {
        return false;
    }

    void* view = mapViewOfFile(
        mapping,
        FILE_MAP_READ,
        0,
        0,
        sizeof(RpcClientConfig));
    if (view == nullptr) {
        closeHandle(mapping);
        return false;
    }

    std::memcpy(&config, view, sizeof(config));
    unmapViewOfFile(view);
    closeHandle(mapping);
    return config.magic == kRpcClientConfigMagic &&
        config.version == kRpcClientConfigVersion;
}
