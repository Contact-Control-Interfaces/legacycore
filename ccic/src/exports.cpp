//
// Created by john_contactci on 3/9/2022.
//
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <optional>

#include "contactci.h"

#include <cci/error.h>
#include <cci/session.h>

#define CCI_ERROR_WRAP(x)               \
    try {                               \
        x                               \
    } catch (contactci::Exception &e) { \
        return e.get_error_code();      \
    } catch (...) {                     \
        return CCI_UNKNOWN_ERROR;       \
    }                                   \

using namespace contactci;

struct DeviceListingTransaction {
    std::vector<contactci::DeviceDescription> devices;
    std::vector<contactci::DeviceStatus> statuses;   // one per device, from the same fetch
};

struct ClientListingTransaction {
    std::vector<contactci::ClientDescription> clients;
};

DeviceListingTransactionHandle cci_start_device_listing_transaction() {
    return new DeviceListingTransaction;
}

CciStatus cci_fetch_device_listing(CciSessionHandle sessionHandle, DeviceListingTransactionHandle transactionHandle, size_t *count) {
    CCI_ERROR_WRAP(
        auto* session = static_cast<Session*>(sessionHandle);
        auto *transaction = static_cast<DeviceListingTransaction*>(transactionHandle);

        std::vector<contactci::DeviceListEntry> entries = session->get_device_list_with_status();

        transaction->devices.clear();
        transaction->statuses.clear();
        for (auto &entry : entries) {
            transaction->devices.push_back(std::move(entry.description));
            transaction->statuses.push_back(entry.status);
        }

        *count = transaction->devices.size();
        return CCI_SUCCESS;
    )
}

static ::DeviceDescription map_device_description(const contactci::DeviceDescription &device) {
    return ::DeviceDescription {
        .productLine = device.get_product_line().c_str(),
        .serialNumber = device.get_serial_number().c_str(),
        .isRight = device.get_is_right(),
        .isConnected = device.get_is_connected()
    };
}

void cci_get_device_listing(DeviceListingTransactionHandle transactionHandle, ::DeviceDescription *out) {
    auto *transaction = static_cast<DeviceListingTransaction*>(transactionHandle);

    std::transform(
        std::begin(transaction->devices), std::end(transaction->devices),
        out,
        map_device_description
    );
}

static_assert(sizeof(CciDeviceStatus) == CCI_DEVICE_STATUS_V1_SIZE, "a field added to CciDeviceStatus needs a new size constant");
static_assert(offsetof(CciDeviceStatus, lastReportCode) + sizeof(uint32_t) == CCI_DEVICE_STATUS_V1_SIZE);

CciStatus cci_get_device_listing_status(DeviceListingTransactionHandle transactionHandle, size_t index, CciDeviceStatus *out) {
    CCI_ERROR_WRAP(
        auto *transaction = static_cast<DeviceListingTransaction*>(transactionHandle);

        if (transaction == nullptr || out == nullptr || out->size < CCI_DEVICE_STATUS_V1_SIZE)
            return CCI_ERR_INVALID_ARGUMENT;

        if (index >= transaction->statuses.size())
            return CCI_NO_DEVICE;

        const contactci::DeviceStatus &status = transaction->statuses[index];

        CciDeviceStatus filled {};
        filled.size = out->size;
        filled.isHandUnknown = status.is_hand_unknown;
        filled.hasStatus = status.has_status;
        filled.hasBatteryPercent = status.battery_percent.has_value();
        filled.batteryPercent = status.battery_percent.value_or(0);
        filled.hasTemperature = status.temperature_deci_celsius.has_value();
        filled.temperatureDeciCelsius = status.temperature_deci_celsius.value_or(0);
        filled.hasTimeToEmpty = status.time_to_empty_minutes.has_value();
        filled.timeToEmptyMinutes = status.time_to_empty_minutes.value_or(0);
        filled.lastReportCode = status.last_report_code;

        // Only what fits in the caller's struct: one built against an older header is smaller
        std::memcpy(out, &filled, std::min<size_t>(out->size, sizeof(filled)));
        return CCI_SUCCESS;
    )
}

void cci_end_device_listing_transaction(DeviceListingTransactionHandle transactionHandle) {
    auto *transaction = static_cast<DeviceListingTransaction*>(transactionHandle);
    delete transaction;
}

// How long cci_set_device_hand waits for the Service's answer. The Service writes the hand to the glove with a
// Bluetooth LE write with response before it answers, which takes well under a second when the glove is in range.
static constexpr std::chrono::milliseconds SET_DEVICE_HAND_TIMEOUT { 5000 };

static CciStatus set_device_hand_status(std::uint32_t result) {
    switch (result) {
        case 0: return CCI_SUCCESS;
        case 1: return CCI_NO_DEVICE;
        case 2: return CCI_ERR_DEVICE_NOT_SUPPORTED;
        case 3: return CCI_ERR_DEVICE_REFUSED;
        case 4: return CCI_ERR_INVALID_ARGUMENT;
        default: return CCI_UNKNOWN_ERROR;   // a result newer than this Core
    }
}

CciStatus cci_set_device_hand(CciSessionHandle sessionHandle, const char *serialNumber, CciHand hand) {
    CCI_ERROR_WRAP(
        auto* session = static_cast<Session*>(sessionHandle);

        if (session == nullptr)
            return CCI_ERR_SESSION_INVALID_HANDLE;

        // Checked here, before anything is sent: a C enum can hold any int
        if (serialNumber == nullptr || *serialNumber == '\0' ||
            (hand != CCI_HAND_CLEAR && hand != CCI_HAND_LEFT && hand != CCI_HAND_RIGHT))
            return CCI_ERR_INVALID_ARGUMENT;

        std::optional<contactci::DeviceHandReply> reply =
            session->set_device_hand(serialNumber, static_cast<std::uint32_t>(hand), SET_DEVICE_HAND_TIMEOUT);

        if (!reply.has_value())
            return CCI_ERR_SERVICE_NOT_SUPPORTED;

        return set_device_hand_status(reply->result);
    )
}

CciStatus cci_get_left_device(CciSessionHandle sessionHandle, ::DeviceDescription *out) {
    CCI_ERROR_WRAP(
        auto* session = static_cast<Session*>(sessionHandle);
        const std::optional<contactci::DeviceDescription> &leftDevice = session->get_left_device();

        if (!leftDevice.has_value())
            return CCI_NO_DEVICE;

        if (out != nullptr)
            *out = map_device_description(leftDevice.value());

        return CCI_SUCCESS;
    )
}

CciStatus cci_get_right_device(CciSessionHandle sessionHandle, ::DeviceDescription *out) {
    CCI_ERROR_WRAP(
        auto* session = static_cast<Session*>(sessionHandle);
        const std::optional<contactci::DeviceDescription> &rightDevice = session->get_right_device();

        if (!rightDevice.has_value())
            return CCI_NO_DEVICE;

        if (out != nullptr)
            *out = map_device_description(rightDevice.value());

        return CCI_SUCCESS;
    )
}

ClientListingTransactionHandle cci_start_client_listing_transaction() {
    return new ClientListingTransaction;
}

CciStatus cci_fetch_client_listing(CciSessionHandle sessionHandle, ClientListingTransactionHandle transactionHandle, size_t *count) {
    CCI_ERROR_WRAP(
        auto* session = static_cast<Session*>(sessionHandle);
        auto *transaction = static_cast<ClientListingTransaction*>(transactionHandle);

        transaction->clients = session->get_client_list();

        *count = transaction->clients.size();
        return CCI_SUCCESS;
    )
}

void cci_get_client_listing(ClientListingTransactionHandle transactionHandle, ::ClientDescription* out) {
    auto *transaction = static_cast<ClientListingTransaction*>(transactionHandle);

    std::transform(
        std::begin(transaction->clients), std::end(transaction->clients),
        out,
        [](const contactci::ClientDescription &client) {
            return ::ClientDescription {
                .processID = client.get_process_id(),
                .processName = client.get_process_name().c_str()
            };
        }
    );
}

void cci_end_client_listing_transaction(ClientListingTransactionHandle transactionHandle) {
    auto *transaction = static_cast<ClientListingTransaction*>(transactionHandle);
    delete transaction;
}

CciStatus cci_create_session(CciSessionHandle *handle) {
    CCI_ERROR_WRAP(
       *handle = new Session();
       return CCI_SUCCESS;
   )
}

CciStatus cci_create_readonly_haptic_session(CciSessionHandle *handle) {
    CCI_ERROR_WRAP(
        *handle = new HapticSession();
        return CCI_SUCCESS;
    )
}

CciStatus cci_create_mutable_haptic_session(CciSessionHandle *handle) {
    CCI_ERROR_WRAP(
        *handle = new MutableHapticSession();
        return CCI_SUCCESS;
    )
}

void cci_close_session(CciSessionHandle sessionHandle) {
    auto* session = static_cast<Session*>(sessionHandle);
    delete session;
}

CciStatus cci_is_session_connected(CciSessionHandle sessionHandle) {
    CCI_ERROR_WRAP(
        auto* session = static_cast<Session*>(sessionHandle);
        return session->is_connected() ? CCI_SUCCESS : CCI_SESSION_NOT_CONNECTED;
    )
}

CciStatus cci_get_session_haptic_state(CciSessionHandle sessionHandle, HapticState** left, HapticState** right) {
    CCI_ERROR_WRAP(
        auto* session = dynamic_cast<MutableHapticSession*>(static_cast<Session*>(sessionHandle));

        if (session == nullptr)
            return CCI_ERR_SESSION_INVALID_HANDLE;

        MutableHapticStateManager &state_manager = session->get_session_haptic_state();

        *left = &state_manager.get_left_haptic_state();
        *right = &state_manager.get_right_haptic_state();
        return CCI_SUCCESS;
    )
}

CciStatus cci_get_global_haptic_state(CciSessionHandle sessionHandle, const HapticState** left, const HapticState** right) {
    CCI_ERROR_WRAP(
        auto* session = dynamic_cast<HapticSession*>(static_cast<Session*>(sessionHandle));

        if (session == nullptr)
            return CCI_ERR_SESSION_INVALID_HANDLE;

        const HapticStateManager &state_manager = session->get_global_haptic_state();

        *left = &state_manager.get_left_haptic_state();
        *right = &state_manager.get_right_haptic_state();
        return CCI_SUCCESS;
    )
}

CciStatus cci_signal_session_haptic_state_changed(CciSessionHandle sessionHandle) {
    CCI_ERROR_WRAP(
        auto* session = dynamic_cast<MutableHapticSession*>(static_cast<Session*>(sessionHandle));

        if (session == nullptr)
            return CCI_ERR_SESSION_INVALID_HANDLE;

        MutableHapticStateManager &state_manager = session->get_session_haptic_state();
        state_manager.signal_haptic_state_changed();
        return CCI_SUCCESS;
    )
}

CciStatus cci_wait_global_haptic_state_changed(CciSessionHandle sessionHandle, int timeout_ms, bool *stateChanged) {
    CCI_ERROR_WRAP(
        auto* session = dynamic_cast<HapticSession*>(static_cast<Session*>(sessionHandle));

        if (session == nullptr)
            return CCI_ERR_SESSION_INVALID_HANDLE;

        const HapticStateManager &state_manager = session->get_global_haptic_state();
        *stateChanged = state_manager.wait_for_state_change(timeout_ms);
        return CCI_SUCCESS;
    )
}

const char* cci_get_session_service_version(CciSessionHandle sessionHandle) {
    auto* session = static_cast<Session*>(sessionHandle);
    return session->get_service_version().c_str();
}

bool cci_is_session_service_interactive(CciSessionHandle sessionHandle) {
    auto* session = static_cast<Session*>(sessionHandle);
    return session->is_service_interactive();
}

const char* cci_get_error_string(CciStatus status) {
    return get_error_string(status);
}