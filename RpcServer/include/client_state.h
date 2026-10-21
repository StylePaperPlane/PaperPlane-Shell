#pragma once

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>

struct ClientState {
    std::string id;
    int sessionIndex = 0;
    std::atomic<ULONGLONG> lastActiveTime{0};
    std::atomic<bool> isAuthenticated{false};

    std::mutex commandMutex;
    std::condition_variable commandProcessed;
    std::queue<std::string> commandQueue;
    bool isCommandPending = false;

    void EnqueueCommand(const std::string& command) {
        std::lock_guard<std::mutex> lock(commandMutex);
        commandQueue.push(command);
        isCommandPending = true;
    }

    bool TryDequeueCommand(std::string& command) {
        std::lock_guard<std::mutex> lock(commandMutex);
        if (commandQueue.empty()) {
            return false;
        }

        command = commandQueue.front();
        commandQueue.pop();
        return true;
    }

    void MarkCommandCompleted() {
        {
            std::lock_guard<std::mutex> lock(commandMutex);
            isCommandPending = false;
        }
        commandProcessed.notify_all();
    }

    void ResetPendingCommands() {
        {
            std::lock_guard<std::mutex> lock(commandMutex);
            while (!commandQueue.empty()) {
                commandQueue.pop();
            }
            isCommandPending = false;
        }
        commandProcessed.notify_all();
    }

    bool WaitForCommandCompletion() {
        std::unique_lock<std::mutex> lock(commandMutex);
        commandProcessed.wait(lock, [&]() {
            return !isCommandPending || !isAuthenticated.load();
        });
        return isAuthenticated.load();
    }
};
