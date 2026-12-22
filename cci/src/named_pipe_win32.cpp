//
// Created by john_contactci on 4/16/2024.
//

#include "cci/named_pipe.h"
#include "cci/error.h"

#include <windows.h>
#include <algorithm>
#include <chrono>
#include <stdexcept>

using namespace contactci;

NamedPipe::NamedPipe(contactci::NamedPipe &&other) noexcept : pipe(other.pipe) {
    other.pipe = nullptr;
}

// How long an open waits while every instance of the pipe is busy
static constexpr std::chrono::milliseconds PIPE_BUSY_WAIT { 2000 };

NamedPipe::NamedPipe(const std::string &name) {
    // The Service listens on one instance at a time: a client that connects while it is handing the last one to
    // another client gets ERROR_PIPE_BUSY until the next instance is up. Wait for it, as Microsoft's pipe client
    // example does, instead of failing calls made at the same moment (cci_set_device_hand from several threads).
    const auto deadline = std::chrono::steady_clock::now() + PIPE_BUSY_WAIT;

    for (;;) {
        pipe = CreateFile(
            name.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );

        if (pipe != INVALID_HANDLE_VALUE)
            break;

        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (GetLastError() != ERROR_PIPE_BUSY || left.count() <= 0)
            throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_OPEN);

        // At least 1 ms: 0 means the pipe's default wait. Whatever it returns, the next CreateFile decides: another
        // client may take the free instance first, and a Service that has gone answers ERROR_FILE_NOT_FOUND.
        WaitNamedPipeA(name.c_str(), static_cast<DWORD>((std::max<long long>)(left.count(), 1)));
    }

    DWORD pipeMode = PIPE_READMODE_BYTE;
    BOOL setPipeStateSuccess = SetNamedPipeHandleState(pipe, &pipeMode, nullptr, nullptr);

    if (!setPipeStateSuccess)
        throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_OPEN);
}

NamedPipe::~NamedPipe() {
    CloseHandle(pipe);
}

NativeHandle NamedPipe::native_handle() const {
    return pipe;
}