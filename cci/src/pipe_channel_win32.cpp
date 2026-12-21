//
// Created by john_contactci on 7/27/2022.
//

#include "cci/pipe_channel.h"
#include "cci/error.h"

#include <windows.h>
#include <algorithm>
#include <stdexcept>

using namespace contactci;

static const std::string PIPE_NAME = R"(\\.\pipe\contact-ci-service)";

PipeChannel::PipeChannel() : pipe(std::make_unique<NamedPipe>(PIPE_NAME)) {}
PipeChannel::PipeChannel(PipeChannel &&other) : pipe(std::move(other.pipe)) {}

bool PipeChannel::is_connected() {
    return WriteFile(pipe->native_handle(), nullptr, 0, nullptr, nullptr);
}

void PipeChannel::send(std::string data) {
    int retryCount = 3;

    do {
        DWORD written = 0;

        BOOL writeSuccess = WriteFile(pipe->native_handle(), data.c_str(), (DWORD) data.length(), &written, nullptr);

        if (writeSuccess)
            return;

        // Reopen pipe
        pipe = std::make_unique<NamedPipe>(PIPE_NAME);

        retryCount--;
    } while (retryCount > 0);

    pipe.reset();
    throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_WRITE);
}

void PipeChannel::flush() {
    BOOL flushSuccess = FlushFileBuffers(pipe->native_handle());

    if (!flushSuccess)
        throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_FLUSH);
}

// The pipe is opened for synchronous I/O, so a ReadFile can't be given a timeout. PeekNamedPipe never blocks: poll it
// until a byte is there. Only reads with a deadline (set_device_hand()'s connection) wait like this.
bool PipeChannel::wait_readable(std::chrono::milliseconds timeout) {
    if (!pipe)
        throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_READ);

    const auto deadline = std::chrono::steady_clock::now() + timeout;

    for (;;) {
        DWORD available = 0;

        // Fails once the Service has closed its end: the next receive() reports that
        if (!PeekNamedPipe(pipe->native_handle(), nullptr, 0, nullptr, &available, nullptr) || available > 0)
            return true;

        if (std::chrono::steady_clock::now() >= deadline)
            return false;

        Sleep(5);
    }
}

std::string PipeChannel::receive(uint32_t numBytes) {
    DWORD read = 0;
    std::vector<char> buffer(numBytes);

    while (read != numBytes) {
        DWORD wanted = numBytes - read;

        // With a deadline, read only what has arrived: a synchronous ReadFile can't be given a timeout, so a Service
        // that stalls partway through a frame would otherwise hold it past the deadline. When the peek fails, the
        // Service has closed its end and the ReadFile below fails at once.
        if (std::optional<std::chrono::milliseconds> left = time_left()) {
            if (!wait_readable(*left))
                throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_READ);

            DWORD available = 0;
            if (PeekNamedPipe(pipe->native_handle(), nullptr, 0, nullptr, &available, nullptr) && available > 0)
                wanted = (std::min)(wanted, available);   // parenthesized: windows.h may define a min macro
        }

        DWORD read_this_loop = 0;
        BOOL readSuccess = ReadFile(pipe->native_handle(), &buffer[read], wanted, &read_this_loop, nullptr);

        if (!readSuccess)
            throw contactci::Exception(CCI_ERR_PIPE_FAILED_TO_READ);

        read += read_this_loop;
    }

    return { buffer.begin(), buffer.end() };
}
