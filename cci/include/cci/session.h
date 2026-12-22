//
// Created by john_contactci on 3/18/2024.
//

#pragma once

#include <optional>
#include <memory>

#include "pipe_channel.h"
#include "haptic_state_manager.h"
#include "client.h"
#include "device.h"

#include <ccic/lib_defs.h>

namespace contactci {
    class CCI_API_CLASS(Session) {
    public:
        Session();
        virtual ~Session();

        bool is_connected();
        std::vector<contactci::ClientDescription> get_client_list();
        std::vector<contactci::DeviceDescription> get_device_list();
        // The same list with each glove's status, from one fetch. Used by the C API
        // (cci_get_device_listing_status); not in the public C++ header.
        std::vector<contactci::DeviceListEntry> get_device_list_with_status();

        // Asks the Service to set the hand of the glove listed with `serialNumber` (0 clear, 1 left, 2 right) and
        // waits up to `timeout` for its answer. Empty when the Service didn't answer: one older than the request.
        // Used by the C API (cci_set_device_hand); not in the public C++ header.
        std::optional<contactci::DeviceHandReply> set_device_hand(const std::string &serialNumber, std::uint32_t hand,
                                                                  std::chrono::milliseconds timeout);

        const std::optional<contactci::DeviceDescription> &get_left_device() const;
        const std::optional<contactci::DeviceDescription> &get_right_device() const;

        const std::string &get_service_version() const;
        bool is_service_interactive() const;

    protected:
        class Implementation;
        Session(std::unique_ptr<Session::Implementation> &&implementation);
        std::unique_ptr<Session::Implementation> implementation;
    };

    class CCI_API_CLASS(HapticSession) : public Session {
    public:
        HapticSession();
        virtual ~HapticSession();

        const HapticStateManager &get_global_haptic_state() const;

    protected:
        class Implementation;
        HapticSession(std::unique_ptr<HapticSession::Implementation> &&implementation);
        std::unique_ptr<HapticSession::Implementation> implementation;
    };

    class CCI_API_CLASS(MutableHapticSession) : public HapticSession {
    public:
        MutableHapticSession();
        ~MutableHapticSession();

        MutableHapticStateManager &get_session_haptic_state();

    private:
        class Implementation;
        std::unique_ptr<MutableHapticSession::Implementation> implementation;
    };
}
