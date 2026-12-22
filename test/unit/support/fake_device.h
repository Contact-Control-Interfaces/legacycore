#pragma once

// A glove as the fake Services list it (info.proto's DeviceDescriptionMessage),
// shared by the Windows fake service and the Linux fake daemon.

#include <cstdint>
#include <optional>
#include <string>

namespace testsupport {
    // DeviceStatusMessage: each value is sent with its has* flag set only when present
    struct FakeStatus {
        std::optional<std::uint32_t> batteryPercent;
        std::optional<std::int32_t> temperatureDeciCelsius;
        std::optional<std::uint32_t> timeToEmptyMinutes;
        std::uint32_t lastReportCode = 0;
    };

    struct FakeDevice {
        std::string productLine;
        std::string serialNumber;
        bool isRight;
        bool isConnected;
        // Absent: no field 5 on the wire, as every Service before the status sends
        std::optional<FakeStatus> status = std::nullopt;
        bool isHandUnknown = false;
    };

    // A SetDeviceHandMessage (opcode 70) a client sent
    struct FakeHandRequest {
        std::string serialNumber;
        std::uint32_t hand;

        bool operator==(const FakeHandRequest &other) const {
            return serialNumber == other.serialNumber && hand == other.hand;
        }
    };

    // How the fake Services treat opcode 70
    enum class HandRequestHandling {
        Answer,    // a SetDeviceHandReply (opcode 71) with the result set_hand_reply() gave
        Ignore,    // no answer, as a Linux Service older than opcode 70 does
        HangUp,    // close the connection, as a Windows Service older than opcode 70 does
        Stall,     // send the reply's header only and keep the connection open, as a Service stuck mid-reply does
    };

    // Fills a DeviceDescriptionMessage (or anything with its setters) from a FakeDevice
    template <typename Message>
    void fill_device_message(Message &message, const FakeDevice &device) {
        message.set_productline(device.productLine);
        message.set_serialnumber(device.serialNumber);
        message.set_isright(device.isRight);
        message.set_isconnected(device.isConnected);
        message.set_ishandunknown(device.isHandUnknown);
        if (device.status) {
            auto *status = message.mutable_status();
            if (device.status->batteryPercent) {
                status->set_hasbatterypercent(true);
                status->set_batterypercent(*device.status->batteryPercent);
            }
            if (device.status->temperatureDeciCelsius) {
                status->set_hastemperature(true);
                status->set_temperaturedecicelsius(*device.status->temperatureDeciCelsius);
            }
            if (device.status->timeToEmptyMinutes) {
                status->set_hastimetoempty(true);
                status->set_timetoemptyminutes(*device.status->timeToEmptyMinutes);
            }
            status->set_lastreportcode(device.status->lastReportCode);
        }
    }
}
