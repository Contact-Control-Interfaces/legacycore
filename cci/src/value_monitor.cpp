//
// Created by john_contactci on 4/19/2024.
//

#include <vector>
#include <string>
#include "cci/value_monitor.h"
#include "cci/session.h"

using namespace contactci;

// The monitor thread is started last in the constructor and stopped first in
// the destructor, so it never runs while this object is incomplete.
DeviceMonitor::DeviceMonitor(PipeChannel &channel, const std::string &eventName)
    : EventDrivenValueMonitor<std::vector<contactci::DeviceListEntry>>(channel, eventName) {
    start();
}

DeviceMonitor::~DeviceMonitor() {
    stop();
}

// A Service older than the status sends no field 5 or 6, which protobuf reads as an absent
// status and a known hand: everything "not reported".
static contactci::DeviceStatus device_status(const DeviceDescriptionMessage &msg) {
    contactci::DeviceStatus status;
    status.is_hand_unknown = msg.ishandunknown();
    status.has_status = msg.has_status();

    if (status.has_status) {
        const DeviceStatusMessage &reported = msg.status();
        if (reported.hasbatterypercent())
            status.battery_percent = reported.batterypercent();
        if (reported.hastemperature())
            status.temperature_deci_celsius = reported.temperaturedecicelsius();
        if (reported.hastimetoempty())
            status.time_to_empty_minutes = reported.timetoemptyminutes();
        status.last_report_code = reported.lastreportcode();
    }

    return status;
}

std::vector<contactci::DeviceListEntry> DeviceMonitor::get_new_value() {
    DeviceListResponseMessage response = channel.get_device_list();

    std::vector<contactci::DeviceListEntry> result;

    std::transform(
        std::begin(response.devices()), std::end(response.devices()),
        std::back_inserter(result),
        [](const DeviceDescriptionMessage &msg) {
            return contactci::DeviceListEntry {
                contactci::DeviceDescription(
                    msg.productline(), msg.serialnumber(), msg.isright(), msg.isconnected()
                ),
                device_status(msg)
            };
        }
    );

    return result;
}

std::vector<contactci::DeviceDescription> DeviceMonitor::get_devices() {
    std::vector<contactci::DeviceDescription> devices;

    for (auto &entry : get_value())
        devices.push_back(entry.description);

    return devices;
}

// The last connected device on that side, as before. A glove whose hand the Service doesn't
// know is never driven, so it is never the device of either side.
std::optional<contactci::DeviceDescription> DeviceMonitor::connected_device(bool isRight) {
    std::optional<contactci::DeviceDescription> found;

    for (auto &entry : get_value()) {
        const auto &device = entry.description;
        if (device.get_is_connected() && !entry.status.is_hand_unknown && device.get_is_right() == isRight)
            found = device;
    }

    return found;
}

std::optional<contactci::DeviceDescription> DeviceMonitor::get_left_device() {
    return connected_device(false);
}

std::optional<contactci::DeviceDescription> DeviceMonitor::get_right_device() {
    return connected_device(true);
}

ClientMonitor::ClientMonitor(PipeChannel &channel, const std::string &eventName)
    : EventDrivenValueMonitor<std::vector<contactci::ClientDescription>>(channel, eventName) {
    start();
}

ClientMonitor::~ClientMonitor() {
    stop();
}

std::vector<contactci::ClientDescription> ClientMonitor::get_new_value() {
    ClientListResponseMessage response = channel.get_client_list();

    std::vector<contactci::ClientDescription> result;

    std::transform(
        std::begin(response.clients()), std::end(response.clients()),
        std::back_inserter(result),
        [](const ClientDescriptionMessage& msg) {
            return contactci::ClientDescription(msg.processid(), msg.processname());
        }
    );

    return result;
}
