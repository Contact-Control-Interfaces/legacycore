//
// Created by john_contactci on 4/19/2024.
//

#pragma once

#include <ccic/lib_defs.h>

#include <cstdint>
#include <optional>
#include <string>


namespace contactci {
    class CCI_API_CLASS(DeviceDescription) {
    public:
        DeviceDescription(std::string product_line, std::string serial_number, bool is_right, bool is_connected);

        const std::string &get_product_line() const;
        const std::string &get_serial_number() const;

        bool get_is_right() const;
        bool get_is_connected() const;

    private:
        std::string product_line;
        std::string serial_number;
        bool is_right;
        bool is_connected;
    };

    // What a glove last reported about itself (info.proto's DeviceStatusMessage), and whether the
    // Service knows its hand. Kept apart from DeviceDescription, whose layout is part of the
    // exported C++ API. Every value is empty when the glove doesn't report it (IPN and EP gloves
    // over Bluetooth Classic or USB, and every glove of a Service older than the status) or hasn't
    // reported it yet: "not reported", never zero.
    struct DeviceStatus {
        // The Service doesn't know which hand the glove is for: DeviceDescription::get_is_right()
        // means nothing. Bluetooth LE IPN gloves are listed this way, for their status only.
        bool is_hand_unknown = false;
        // The Service sent a status for this glove at all
        bool has_status = false;
        std::optional<std::uint32_t> battery_percent;             // 0 to 100
        std::optional<std::int32_t> temperature_deci_celsius;     // 0.1 degree Celsius
        std::optional<std::uint32_t> time_to_empty_minutes;
        std::uint32_t last_report_code = 0;                       // 0: none yet
    };

    // One entry of the Device List with its status, from one fetch of the list
    struct DeviceListEntry {
        DeviceDescription description;
        DeviceStatus status;
    };

    // The Service's answer to a hand request (info.proto's SetDeviceHandReply)
    struct DeviceHandReply {
        // 0 done; 1 no listed glove has the serial number; 2 the glove's hand isn't set from the PC (Bluetooth
        // Classic or USB) or its firmware isn't supported; 3 the glove refused the hand or the write failed (the
        // Service keeps it and writes it again at the next connection); 4 invalid hand value
        std::uint32_t result = 0;
        std::string message;   // why, for the log
    };
}
