#include "pch.h"
#include "shell_stream_decoder.h"

#include "api_resolver.h"

namespace {

using IsDBCSLeadByteExFn = decltype(&IsDBCSLeadByteEx);

std::size_t CompleteGbkCharactersLength(
    std::string_view bytes,
    IsDBCSLeadByteExFn isDbcsLeadByte) {
    std::size_t cursor = 0;
    while (cursor < bytes.size()) {
        if (isDbcsLeadByte(936, static_cast<BYTE>(bytes[cursor]))) {
            if (cursor + 1 == bytes.size()) break;
            ++cursor;
        }
        ++cursor;
    }
    return cursor;
}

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
    const auto isDbcsLeadByte =
        rpc::api::Resolve<IsDBCSLeadByteExFn>(
            rpc::api::H_IsDBCSLeadByteEx);
    if (multiByteToWideChar == nullptr ||
        wideCharToMultiByte == nullptr ||
        isDbcsLeadByte == nullptr) {
        return false;
    }

    const auto codePage = static_cast<UINT>(page_);
    const std::size_t length = page_ == ShellCodePage::Gbk
        ? CompleteGbkCharactersLength(pending_, isDbcsLeadByte)
        : CompleteUtf8CharactersLength(pending_);
    if (length == 0) {
        return true;
    }

    const int wideLength = multiByteToWideChar(
        codePage,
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
            codePage,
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
    if (utf8Length <= 0) {
        return false;
    }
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
