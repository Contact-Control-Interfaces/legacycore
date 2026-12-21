//
// Created by john_contactci on 2/21/2022.
//

#pragma once

#include <chrono>
#include <optional>
#include <vector>
#include <cstdint>
#include <string>
#include <iostream>

#include "common.pb.h"
#include "data.pb.h"
#include "haptics.pb.h"
#include "info.pb.h"

#include "spinlock.h"

namespace contactci {
    class Channel {
    public:
        Channel();

        void send_delimited(OpCode opcode, google::protobuf::Message& msg);
        std::string receive_delimited();

        DeviceListResponseMessage get_device_list();
        ClientListResponseMessage get_client_list();
        SessionInitializationResponseMessage initialize_session(bool isHapticSession, bool wantsHapticWriteAccess);

        // Sends SetDeviceHandMessage (opcode 70) and reads the SetDeviceHandReply (opcode 71), the whole reply
        // within `timeout` (it sets the channel's deadline). Empty when no whole header arrived in time, or the
        // Service closed the connection instead of answering: a Service older than opcode 70 does one or the other
        // (Windows hangs up on an opcode it can't parse, Linux ignores it). The reply may still come later, so the
        // channel is unusable afterwards: use a connection of its own.
        // Throws CCI_ERR_PIPE_FAILED_TO_READ on a reply with another opcode, one that doesn't parse, or a body that
        // didn't arrive whole in time.
        std::optional<SetDeviceHandReply> set_device_hand(const std::string &serialNumber, uint32_t hand,
                                                          std::chrono::milliseconds timeout);

        // Bounds every later read on this channel: a read still waiting for bytes once `at` has passed throws
        // CCI_ERR_PIPE_FAILED_TO_READ instead of blocking. Without one, reads block until the bytes come, as on a
        // Session's own channel. For a connection opened for one bounded request, set before its first read.
        void set_deadline(std::chrono::steady_clock::time_point at);

    protected:
        // Time left before the deadline (zero once passed), or empty when the channel has none
        std::optional<std::chrono::milliseconds> time_left() const;

        void send(google::protobuf::Message& msg);

        void send_header(OpCode opcode, uint32_t length);
        void receive_header(OpCode &readOpcode, uint32_t& readLength);

        virtual bool is_connected() = 0;
        virtual void send(std::string data) = 0;
        virtual std::string receive(uint32_t numBytes) = 0;
        virtual void flush() = 0;
        // True once at least one byte can be read without blocking, or the connection has closed (the next
        // receive() then throws). False when `timeout` passed first.
        virtual bool wait_readable(std::chrono::milliseconds timeout) = 0;

        uint32_t HeaderSize;

    private:
        void send_device_list_request_message();
        void send_client_list_request_message();
        void send_initialize_session_request_message(bool isHapticSession, bool wantsHapticWriteAccess);

        SpinLock spinLock;
        std::optional<std::chrono::steady_clock::time_point> deadline;
    };
}
