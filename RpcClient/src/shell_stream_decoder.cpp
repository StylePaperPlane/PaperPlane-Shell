#include "pch.h"
#include "shell_stream_decoder.h"

#include "api_resolver.h"

namespace {

std::size_t CompleteUtf8CharactersLength(std::string_view bytes) {
    std::size_t cursor = 0;
    while (cursor < bytes.size()) {
        const auto byte = static_cast<BYTE>(
            static_cast<unsigned char>(bytes[cursor]));
        std::size_t sequenceLength = 0;
        if ((byte & 0x80) == 0) {
            sequenceLength = 1;
        } else if ((byte & 0xE0) == 0xC0) {
            sequenceLength = 2;
        } else if ((byte & 0xF0) == 0xE0) {
            sequenceLength = 3;
        } else if ((byte & 0xF8) == 0xF0) {
            sequenceLength = 4;
        } else {
            ++cursor;
            continue;
        }
        if (cursor + sequenceLength > bytes.size()) {
            break;
        }
        cursor += sequenceLength;
    }
    return cursor;
}

}  // namespace

bool ShellStreamDecoder::Append(
    std::string_view bytes,
    const AsyncCommandOutput& onOutput) {
    pending_.append(bytes);
    const auto multiByteToWideChar =
        rpc::api::Resolve<decltype(&MultiByteToWideChar)>(
            rpc::api::H_MultiByteToWideChar);
    const auto wideCharToMultiByte =
        rpc::api::Resolve<decltype(&WideCharToMultiByte)>(
            rpc::api::H_WideCharToMultiByte);
    if (multiByteToWideChar == nullptr ||
        wideCharToMultiByte == nullptr) {
        return false;
    }

    const std::size_t length =
        CompleteUtf8CharactersLength(pending_);
    if (length == 0) {
        return true;
    }

    const int wideLength = multiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        pending_.data(),
        static_cast<int>(length),
        nullptr,
        0);
    if (wideLength <= 0) {
        return false;
    }

    std::wstring wide(static_cast<std::size_t>(wideLength), L'\0');
    if (multiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            pending_.data(),
            static_cast<int>(length),
            wide.data(),
            wideLength) != wideLength) {
        return false;
    }

    const int utf8Length = wideCharToMultiByte(
        CP_UTF8,
        0,
        wide.data(),
        wideLength,
        nullptr,
        0,
        nullptr,
        nullptr);
    if (utf8Length < 0) {
        return false;
    }
    if (utf8Length > 0) {
        std::string utf8(static_cast<std::size_t>(utf8Length), '\0');
        if (wideCharToMultiByte(
                CP_UTF8,
                0,
                wide.data(),
                wideLength,
                utf8.data(),
                utf8Length,
                nullptr,
                nullptr) != utf8Length) {
            return false;
        }
        onOutput(utf8);
    }

    pending_.erase(0, length);
    return true;
}

bool ShellStreamDecoder::Complete(const AsyncCommandOutput& onOutput) {
    if (pending_.empty()) {
        return true;
    }
    std::string remainder;
    remainder.swap(pending_);
    return Append(remainder, onOutput) && pending_.empty();
}
