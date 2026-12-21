//
// Created by john_contactci on 3/18/2024.
//

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include <ccic/lib_defs.h>
#include <ccic/error.h>
#include <ccic/haptic_state.h>

typedef void* CciSessionHandle;
typedef void* DeviceListingTransactionHandle;
typedef void* ClientListingTransactionHandle;

typedef struct ClientDescription {
    uint32_t processID;
    const char* processName;
} ClientDescription;

typedef struct DeviceDescription {
    const char* productLine;
    const char* serialNumber;
    bool isRight;
    bool isConnected;
} DeviceDescription;

CCI_API_FUNC(DeviceListingTransactionHandle) cci_start_device_listing_transaction();
CCI_API_FUNC(CciStatus) cci_fetch_device_listing(CciSessionHandle sessionHandle, DeviceListingTransactionHandle transactionHandle, size_t *count);
CCI_API_FUNC(void) cci_get_device_listing(DeviceListingTransactionHandle transactionHandle, DeviceDescription *out);
CCI_API_FUNC(void) cci_end_device_listing_transaction(DeviceListingTransactionHandle transactionHandle);

/*
 * What a glove in a device listing last reported about itself: battery and temperature. Only
 * Bluetooth LE IPN gloves report them; IPN and EP gloves over Bluetooth Classic or USB, and every
 * glove of a Service older than this, report nothing, and a client shows "not reported" for them,
 * never 0. Each value has its own has* flag, because a glove may report one before the other.
 *
 * DeviceDescription stays as it is (callers allocate arrays of it with their own sizeof), so this
 * is a struct of its own that can grow: set `size` to sizeof(CciDeviceStatus) before the call.
 * Core fills only the fields that fit in `size` and leaves `size` and every byte after it alone,
 * so zero the struct first and a field newer than the Core in use reads as not reported.
 *
 * Fields added later go at the end, and CCI_DEVICE_STATUS_V1_SIZE never changes.
 */
typedef struct CciDeviceStatus {
    uint32_t size;                   /* in: sizeof(CciDeviceStatus), at least CCI_DEVICE_STATUS_V1_SIZE */

    /* The Service doesn't know which hand the glove is for, so its DeviceDescription's isRight
       means nothing. Bluetooth LE IPN gloves are listed this way, for their status only: the
       Service never drives them, and their isConnected is false. */
    bool isHandUnknown;
    /* The Service sent a status for this glove. False for gloves that don't report one, for a
       glove that hasn't reported yet, and for every glove of an older Service; every has* below
       is false then. */
    bool hasStatus;
    bool hasBatteryPercent;
    bool hasTemperature;
    bool hasTimeToEmpty;
    uint8_t reserved[3];             /* zero */

    uint32_t batteryPercent;         /* 0 to 100, when hasBatteryPercent */
    int32_t temperatureDeciCelsius;  /* 0.1 degree Celsius (250 = 25.0), when hasTemperature */
    uint32_t timeToEmptyMinutes;     /* when hasTimeToEmpty */
    uint32_t lastReportCode;         /* the glove's last Report code; 0 when none yet */
} CciDeviceStatus;

/* The size of the first CciDeviceStatus, through lastReportCode: the least `size` Core accepts */
#define CCI_DEVICE_STATUS_V1_SIZE 28u

/*
 * The status of device `index` (0 to count - 1) of a listing that cci_fetch_device_listing
 * filled, in the order cci_get_device_listing gives the devices; both come from the same fetch.
 *
 * Returns CCI_SUCCESS, CCI_NO_DEVICE when `index` is not below the count, or
 * CCI_ERR_INVALID_ARGUMENT when the transaction or `out` is null or `size` is below
 * CCI_DEVICE_STATUS_V1_SIZE. `out` is unchanged unless it returns CCI_SUCCESS.
 *
 * Not in Core 3.0.5 or earlier. A client that must also run with an older Core looks the function
 * up at run time (GetProcAddress, dlsym) and shows every glove's status as not reported without it.
 */
CCI_API_FUNC(CciStatus) cci_get_device_listing_status(DeviceListingTransactionHandle transactionHandle, size_t index, CciDeviceStatus *out);

/* Which hand a glove is worn on, as cci_set_device_hand sets it. The values are the wire's (info.proto's
   SetDeviceHandMessage.hand) and never change. */
typedef enum CciHand {
    CCI_HAND_CLEAR = 0,   /* forget the hand: the glove is listed for its status only again */
    CCI_HAND_LEFT = 1,
    CCI_HAND_RIGHT = 2
} CciHand;

/*
 * Sets which hand the glove listed with `serialNumber` (DeviceDescription.serialNumber, as a device listing gives it)
 * is worn on. For Bluetooth LE IPN gloves, which don't know their hand: the Service keeps it per glove and writes it
 * to the glove at every connection, and a glove that has a hand is listed with isHandUnknown false and driven like
 * any other. Setting a hand clears it from any other Bluetooth LE glove that had it.
 *
 * Blocks until the Service answers, at most about 5 seconds (it writes the hand to the glove and waits for the
 * glove's response), so don't call it on a UI thread. The 5 seconds cover the whole call, from setting up its
 * connection to reading the whole answer; a Service that stops partway through answering gives
 * CCI_ERR_PIPE_FAILED_TO_READ. It uses a connection of its own, opened and closed for the call, so the Session stays
 * usable from other threads meanwhile, and calls may run at the same time.
 *
 * Returns:
 *   CCI_SUCCESS                     the glove has the hand
 *   CCI_NO_DEVICE                   no listed glove has this serial number
 *   CCI_ERR_DEVICE_NOT_SUPPORTED    the glove's hand isn't set from the PC (Bluetooth Classic or USB glove), or its
 *                                   firmware doesn't support it
 *   CCI_ERR_DEVICE_REFUSED          the glove refused the hand or the write failed; the Service keeps the hand and
 *                                   writes it again at the glove's next connection
 *   CCI_ERR_SERVICE_NOT_SUPPORTED   no answer in time: the Service is older than this request
 *   CCI_ERR_INVALID_ARGUMENT        `serialNumber` is null or empty, or `hand` isn't a CciHand
 *   CCI_ERR_SESSION_INVALID_HANDLE  `sessionHandle` is null
 *   or the status of a failure to reach the Service (CCI_ERR_PIPE_FAILED_TO_OPEN, ...).
 *
 * Not in Core 3.0.5 or earlier. A client that must also run with an older Core looks the function up at run time
 * (GetProcAddress, dlsym) and offers no hand choice without it.
 */
CCI_API_FUNC(CciStatus) cci_set_device_hand(CciSessionHandle sessionHandle, const char *serialNumber, CciHand hand);

CCI_API_FUNC(CciStatus) cci_get_left_device(CciSessionHandle sessionHandle, DeviceDescription *out);
CCI_API_FUNC(CciStatus) cci_get_right_device(CciSessionHandle sessionHandle, DeviceDescription *out);

CCI_API_FUNC(ClientListingTransactionHandle) cci_start_client_listing_transaction();
CCI_API_FUNC(CciStatus) cci_fetch_client_listing(CciSessionHandle sessionHandle, ClientListingTransactionHandle transactionHandle, size_t *count);
CCI_API_FUNC(void) cci_get_client_listing(ClientListingTransactionHandle transactionHandle, ClientDescription* out);
CCI_API_FUNC(void) cci_end_client_listing_transaction(ClientListingTransactionHandle transactionHandle);

CCI_API_FUNC(CciStatus) cci_create_session(CciSessionHandle *handle);
CCI_API_FUNC(CciStatus) cci_create_readonly_haptic_session(CciSessionHandle *handle);
CCI_API_FUNC(CciStatus) cci_create_mutable_haptic_session(CciSessionHandle *handle);
CCI_API_FUNC(void) cci_close_session(CciSessionHandle sessionHandle);
CCI_API_FUNC(CciStatus) cci_is_session_connected(CciSessionHandle sessionHandle);

CCI_API_FUNC(CciStatus) cci_get_session_haptic_state(CciSessionHandle sessionHandle, HapticState** left, HapticState** right);
CCI_API_FUNC(CciStatus) cci_get_global_haptic_state(CciSessionHandle sessionHandle, const HapticState** left, const HapticState** right);

CCI_API_FUNC(CciStatus) cci_signal_session_haptic_state_changed(CciSessionHandle sessionHandle);
CCI_API_FUNC(CciStatus) cci_wait_global_haptic_state_changed(CciSessionHandle sessionHandle, int timeout_ms, bool *stateChanged);

CCI_API_FUNC(const char*) cci_get_session_service_version(CciSessionHandle sessionHandle);
CCI_API_FUNC(bool) cci_is_session_service_interactive(CciSessionHandle sessionHandle);

CCI_API_FUNC(const char*) cci_get_error_string(CciStatus status);
