// The C API in the shipped libccic.dll - what CoreConductor P/Invokes and C
// clients call - against a fake service.

#include <chrono>
#include <cstddef>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "contactci.h"
#include "service_fixture.h"

class CApiTest : public WithFakeService {
protected:
    // Owns one session handle and always closes it, even when an assertion fails.
    struct Session {
        CciSessionHandle handle = nullptr;
        ~Session() { if (handle) cci_close_session(handle); }
    };
};
class CApiWithoutServiceTest : public WithoutService {};

TEST_F(CApiTest, CreateSessionReportsTheService) {
    service->set_version("2.3.12-test");
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    EXPECT_STREQ(cci_get_session_service_version(s.handle), "2.3.12-test");
    EXPECT_TRUE(cci_is_session_service_interactive(s.handle));
    EXPECT_EQ(cci_is_session_connected(s.handle), CCI_SUCCESS);
}

TEST_F(CApiTest, DeviceListingTransaction) {
    service->set_devices({{"Maestro", "L-1", false, true}, {"Maestro", "R-1", true, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    DeviceListingTransactionHandle transaction = cci_start_device_listing_transaction();
    size_t count = 0;
    ASSERT_EQ(cci_fetch_device_listing(s.handle, transaction, &count), CCI_SUCCESS);
    ASSERT_EQ(count, 2u);
    std::vector<DeviceDescription> devices(count);
    cci_get_device_listing(transaction, devices.data());

    EXPECT_STREQ(devices[0].productLine, "Maestro");
    EXPECT_STREQ(devices[0].serialNumber, "L-1");
    EXPECT_FALSE(devices[0].isRight);
    EXPECT_STREQ(devices[1].serialNumber, "R-1");
    EXPECT_TRUE(devices[1].isRight);
    EXPECT_TRUE(devices[1].isConnected);
    cci_end_device_listing_transaction(transaction);
}

// CciDeviceStatus crosses compilers (MinGW Core, MSVC Manager) and languages (ctypes): its layout
// is fixed, with no padding the compiler chooses
static_assert(sizeof(bool) == 1);
static_assert(sizeof(CciDeviceStatus) == 28);
static_assert(sizeof(CciDeviceStatus) == CCI_DEVICE_STATUS_V1_SIZE);
static_assert(offsetof(CciDeviceStatus, size) == 0);
static_assert(offsetof(CciDeviceStatus, isHandUnknown) == 4);
static_assert(offsetof(CciDeviceStatus, hasStatus) == 5);
static_assert(offsetof(CciDeviceStatus, hasBatteryPercent) == 6);
static_assert(offsetof(CciDeviceStatus, hasTemperature) == 7);
static_assert(offsetof(CciDeviceStatus, hasTimeToEmpty) == 8);
static_assert(offsetof(CciDeviceStatus, reserved) == 9);
static_assert(offsetof(CciDeviceStatus, batteryPercent) == 12);
static_assert(offsetof(CciDeviceStatus, temperatureDeciCelsius) == 16);
static_assert(offsetof(CciDeviceStatus, timeToEmptyMinutes) == 20);
static_assert(offsetof(CciDeviceStatus, lastReportCode) == 24);
// The listing struct is unchanged: callers allocate arrays of it with their own sizeof
static_assert(sizeof(DeviceDescription) == 24);

namespace {
    CciDeviceStatus status_struct() {
        CciDeviceStatus status{};
        status.size = sizeof(CciDeviceStatus);
        return status;
    }
}

class CApiDeviceStatusTest : public CApiTest {
protected:
    // Fetches the listing into `transaction` and returns the count
    size_t fetch(Session &s) {
        size_t count = 0;
        EXPECT_EQ(cci_fetch_device_listing(s.handle, transaction, &count), CCI_SUCCESS);
        return count;
    }

    void TearDown() override {
        cci_end_device_listing_transaction(transaction);
        CApiTest::TearDown();
    }

    DeviceListingTransactionHandle transaction = cci_start_device_listing_transaction();
};

TEST_F(CApiDeviceStatusTest, AGloveWithAFullStatus) {
    service->set_devices({
        {"IPN", "8813BF63E182", false, false, testsupport::FakeStatus{82u, 251, 340u, 3u}, true},
    });
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 1u);

    DeviceDescription device{};
    cci_get_device_listing(transaction, &device);
    EXPECT_STREQ(device.productLine, "IPN");
    EXPECT_STREQ(device.serialNumber, "8813BF63E182");
    EXPECT_FALSE(device.isConnected);

    CciDeviceStatus status = status_struct();
    ASSERT_EQ(cci_get_device_listing_status(transaction, 0, &status), CCI_SUCCESS);
    EXPECT_EQ(status.size, sizeof(CciDeviceStatus)) << "size is the caller's";
    EXPECT_TRUE(status.isHandUnknown);
    EXPECT_TRUE(status.hasStatus);
    EXPECT_TRUE(status.hasBatteryPercent);
    EXPECT_EQ(status.batteryPercent, 82u);
    EXPECT_TRUE(status.hasTemperature);
    EXPECT_EQ(status.temperatureDeciCelsius, 251);
    EXPECT_TRUE(status.hasTimeToEmpty);
    EXPECT_EQ(status.timeToEmptyMinutes, 340u);
    EXPECT_EQ(status.lastReportCode, 3u);
    EXPECT_EQ(status.reserved[0] | status.reserved[1] | status.reserved[2], 0);
}

TEST_F(CApiDeviceStatusTest, AnOlderServiceSendsNoStatusAndCoreSaysNotReported) {
    // No field 5 or 6 on the wire, as every Service before the status sends
    service->set_devices({{"IPN", "0522", false, true}, {"EP", "0007", true, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 2u);

    for (size_t index = 0; index < 2; ++index) {
        CciDeviceStatus status = status_struct();
        std::memset(&status.isHandUnknown, 0xff, sizeof(status) - offsetof(CciDeviceStatus, isHandUnknown));
        ASSERT_EQ(cci_get_device_listing_status(transaction, index, &status), CCI_SUCCESS);
        EXPECT_FALSE(status.isHandUnknown) << index;
        EXPECT_FALSE(status.hasStatus) << index;
        EXPECT_FALSE(status.hasBatteryPercent) << index;
        EXPECT_FALSE(status.hasTemperature) << index;
        EXPECT_FALSE(status.hasTimeToEmpty) << index;
        EXPECT_EQ(status.batteryPercent, 0u) << index;
        EXPECT_EQ(status.temperatureDeciCelsius, 0) << index;
        EXPECT_EQ(status.lastReportCode, 0u) << index;
    }
}

TEST_F(CApiDeviceStatusTest, APartialStatusHasOnlyWhatWasReported) {
    testsupport::FakeStatus batteryOnly;
    batteryOnly.batteryPercent = 4u;
    testsupport::FakeStatus temperatureOnly;
    temperatureOnly.temperatureDeciCelsius = -15;
    service->set_devices({
        {"IPN", "A", false, false, batteryOnly, true},
        {"IPN", "B", true, false, temperatureOnly, false},
        {"IPN", "C", false, false, testsupport::FakeStatus{}, true},   // a status with nothing in it yet
    });
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 3u);

    CciDeviceStatus a = status_struct(), b = status_struct(), c = status_struct();
    ASSERT_EQ(cci_get_device_listing_status(transaction, 0, &a), CCI_SUCCESS);
    ASSERT_EQ(cci_get_device_listing_status(transaction, 1, &b), CCI_SUCCESS);
    ASSERT_EQ(cci_get_device_listing_status(transaction, 2, &c), CCI_SUCCESS);

    EXPECT_TRUE(a.hasStatus);
    EXPECT_TRUE(a.hasBatteryPercent);
    EXPECT_EQ(a.batteryPercent, 4u);
    EXPECT_FALSE(a.hasTemperature);
    EXPECT_FALSE(a.hasTimeToEmpty);

    EXPECT_TRUE(b.hasStatus);
    EXPECT_FALSE(b.isHandUnknown) << "a status-only glove whose hand is known";
    EXPECT_FALSE(b.hasBatteryPercent);
    EXPECT_TRUE(b.hasTemperature);
    EXPECT_EQ(b.temperatureDeciCelsius, -15);

    EXPECT_TRUE(c.hasStatus);
    EXPECT_FALSE(c.hasBatteryPercent || c.hasTemperature || c.hasTimeToEmpty);
}

TEST_F(CApiDeviceStatusTest, RejectsBadArgumentsAndLeavesOutAlone) {
    service->set_devices({{"IPN", "A", false, false, testsupport::FakeStatus{50u, 200, 10u, 1u}, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 1u);

    CciDeviceStatus status = status_struct();
    EXPECT_EQ(cci_get_device_listing_status(transaction, 1, &status), CCI_NO_DEVICE);
    EXPECT_FALSE(status.hasStatus);
    EXPECT_EQ(cci_get_device_listing_status(transaction, 0, nullptr), CCI_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(cci_get_device_listing_status(nullptr, 0, &status), CCI_ERR_INVALID_ARGUMENT);

    status.size = CCI_DEVICE_STATUS_V1_SIZE - 1;
    EXPECT_EQ(cci_get_device_listing_status(transaction, 0, &status), CCI_ERR_INVALID_ARGUMENT);
    EXPECT_FALSE(status.hasStatus);
    status.size = 0;
    EXPECT_EQ(cci_get_device_listing_status(transaction, 0, &status), CCI_ERR_INVALID_ARGUMENT);
}

TEST_F(CApiDeviceStatusTest, ALargerCallerStructKeepsItsNewerFields) {
    // A client built against a later header, with a field this Core doesn't know
    struct Later {
        CciDeviceStatus v1;
        uint32_t newerField;
    } later{};
    later.v1.size = sizeof(later);
    later.newerField = 0xabcdef01u;

    service->set_devices({{"IPN", "A", false, false, testsupport::FakeStatus{70u, {}, {}, 0u}, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 1u);

    ASSERT_EQ(cci_get_device_listing_status(transaction, 0, &later.v1), CCI_SUCCESS);
    EXPECT_EQ(later.v1.size, sizeof(later));
    EXPECT_EQ(later.v1.batteryPercent, 70u);
    EXPECT_EQ(later.newerField, 0xabcdef01u);
}

TEST_F(CApiDeviceStatusTest, EmptyListingHasNoStatus) {
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 0u);

    CciDeviceStatus status = status_struct();
    EXPECT_EQ(cci_get_device_listing_status(transaction, 0, &status), CCI_NO_DEVICE);
}

TEST_F(CApiDeviceStatusTest, TheStatusFollowsTheServicesChanges) {
    service->set_devices({{"IPN", "A", false, false, testsupport::FakeStatus{90u, 250, {}, 0u}, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    ASSERT_EQ(fetch(s), 1u);

    service->set_devices({{"IPN", "A", false, false, testsupport::FakeStatus{89u, 262, {}, 0u}, true}});
    service->devicesChanged.set();

    EXPECT_TRUE(eventually([&] {
        if (fetch(s) != 1u)
            return false;
        CciDeviceStatus status = status_struct();
        return cci_get_device_listing_status(transaction, 0, &status) == CCI_SUCCESS &&
               status.batteryPercent == 89u && status.temperatureDeciCelsius == 262;
    }));
}

TEST_F(CApiTest, AGloveWhoseHandIsUnknownIsNeverTheLeftOrRightDevice) {
    // The Service never drives it; even if it said connected, Core wouldn't pick it for a side
    service->set_devices({{"IPN", "8813BF63E182", false, true, testsupport::FakeStatus{82u, 250, {}, 0u}, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    DeviceListingTransactionHandle transaction = cci_start_device_listing_transaction();
    size_t count = 0;
    ASSERT_EQ(cci_fetch_device_listing(s.handle, transaction, &count), CCI_SUCCESS);
    cci_end_device_listing_transaction(transaction);
    ASSERT_EQ(count, 1u);

    EXPECT_EQ(cci_get_left_device(s.handle, nullptr), CCI_NO_DEVICE);
    EXPECT_EQ(cci_get_right_device(s.handle, nullptr), CCI_NO_DEVICE);
}

// cci_set_device_hand: opcode 70 on a connection of its own, answered with opcode 71

// The wire's values (info.proto's SetDeviceHandMessage.hand)
static_assert(CCI_HAND_CLEAR == 0 && CCI_HAND_LEFT == 1 && CCI_HAND_RIGHT == 2);
static_assert(sizeof(CciHand) == sizeof(int));

class CApiSetDeviceHandTest : public CApiTest {
protected:
    // The caller's Session still lists the devices: the request didn't disturb its connection
    void expect_session_still_works(Session &s) {
        EXPECT_EQ(cci_is_session_connected(s.handle), CCI_SUCCESS);
        DeviceListingTransactionHandle transaction = cci_start_device_listing_transaction();
        size_t count = 0;
        EXPECT_EQ(cci_fetch_device_listing(s.handle, transaction, &count), CCI_SUCCESS);
        cci_end_device_listing_transaction(transaction);
        EXPECT_EQ(count, 1u);
    }

    void SetUp() override {
        CApiTest::SetUp();
        if (service)
            service->set_devices({{"IPN", "8813BF63E182", false, false, testsupport::FakeStatus{82u, 250, {}, 0u}, true}});
    }
};

TEST_F(CApiSetDeviceHandTest, SendsTheSerialAndHandAndSucceeds) {
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), CCI_SUCCESS);
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_RIGHT), CCI_SUCCESS);
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_CLEAR), CCI_SUCCESS);

    std::vector<testsupport::FakeHandRequest> expected{{"8813BF63E182", 1}, {"8813BF63E182", 2}, {"8813BF63E182", 0}};
    EXPECT_EQ(service->hand_requests(), expected);

    // Each request opened a plain Session of its own, after the caller's
    auto requests = service->session_requests();
    ASSERT_EQ(requests.size(), 4u);
    for (const auto &request : requests) {
        EXPECT_FALSE(request.isHapticSession);
        EXPECT_FALSE(request.wantsHapticWriteAccess);
    }
    expect_session_still_works(s);
}

TEST_F(CApiSetDeviceHandTest, WorksFromAHapticSessionToo) {
    Session s;
    ASSERT_EQ(cci_create_mutable_haptic_session(&s.handle), CCI_SUCCESS);
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_RIGHT), CCI_SUCCESS);
    EXPECT_EQ(service->hand_requests().size(), 1u);
}

TEST_F(CApiSetDeviceHandTest, MapsEveryResultOfTheService) {
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    const std::pair<uint32_t, CciStatus> results[] = {
        {0, CCI_SUCCESS},
        {1, CCI_NO_DEVICE},
        {2, CCI_ERR_DEVICE_NOT_SUPPORTED},
        {3, CCI_ERR_DEVICE_REFUSED},
        {4, CCI_ERR_INVALID_ARGUMENT},
        {5, CCI_UNKNOWN_ERROR},   // a result newer than this Core
    };
    for (const auto &[result, status] : results) {
        service->set_hand_reply(result, result == 0 ? "" : "why");
        EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), status) << "result " << result;
    }
    expect_session_still_works(s);
}

TEST_F(CApiSetDeviceHandTest, AServiceThatHangsUpDoesntSupportIt) {
    // A Windows Service older than opcode 70 can't parse it and closes that connection
    service->set_hand_request_handling(testsupport::HandRequestHandling::HangUp);
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), CCI_ERR_SERVICE_NOT_SUPPORTED);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(3)) << "a hang-up needs no timeout";

    EXPECT_EQ(service->hand_requests().size(), 1u);
    expect_session_still_works(s);
}

TEST_F(CApiSetDeviceHandTest, AServiceThatNeverAnswersDoesntSupportItAfterTheTimeout) {
    // A Linux Service older than opcode 70 ignores it
    service->set_hand_request_handling(testsupport::HandRequestHandling::Ignore);
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), CCI_ERR_SERVICE_NOT_SUPPORTED);
    auto waited = std::chrono::steady_clock::now() - start;
    EXPECT_GE(waited, std::chrono::milliseconds(4900));
    EXPECT_LT(waited, std::chrono::seconds(8));

    expect_session_still_works(s);

    // The Service answers again: nothing left over from the unanswered request
    service->set_hand_request_handling(testsupport::HandRequestHandling::Answer);
    service->set_hand_reply(1);
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), CCI_NO_DEVICE);
}

TEST_F(CApiSetDeviceHandTest, AServiceStuckPartwayThroughItsReplyFailsWithinTheTimeout) {
    // The reply's header comes, its body never does: the deadline covers the whole reply, not its first byte
    service->set_hand_request_handling(testsupport::HandRequestHandling::Stall);
    service->set_hand_reply(3, "why");   // a body that isn't empty, so the header alone is a partial reply
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), CCI_ERR_PIPE_FAILED_TO_READ);
    auto waited = std::chrono::steady_clock::now() - start;
    EXPECT_GE(waited, std::chrono::milliseconds(4900));
    EXPECT_LT(waited, std::chrono::seconds(8));

    EXPECT_EQ(service->hand_requests().size(), 1u);
    expect_session_still_works(s);
}

TEST_F(CApiSetDeviceHandTest, AServiceThatNeverAnswersTheSessionInitFailsWithinTheTimeout) {
    // The call's own connection is set up within the same deadline as the reply
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    service->set_ignore_session_requests(true);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", CCI_HAND_LEFT), CCI_ERR_PIPE_FAILED_TO_READ);
    auto waited = std::chrono::steady_clock::now() - start;
    EXPECT_GE(waited, std::chrono::milliseconds(4900));
    EXPECT_LT(waited, std::chrono::seconds(8));

    EXPECT_TRUE(service->hand_requests().empty()) << "nothing is sent before the session init is answered";
    service->set_ignore_session_requests(false);
    expect_session_still_works(s);
}

TEST_F(CApiSetDeviceHandTest, RejectsBadArgumentsWithoutAskingTheService) {
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    EXPECT_EQ(cci_set_device_hand(nullptr, "8813BF63E182", CCI_HAND_LEFT), CCI_ERR_SESSION_INVALID_HANDLE);
    EXPECT_EQ(cci_set_device_hand(s.handle, nullptr, CCI_HAND_LEFT), CCI_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(cci_set_device_hand(s.handle, "", CCI_HAND_LEFT), CCI_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", static_cast<CciHand>(3)), CCI_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(cci_set_device_hand(s.handle, "8813BF63E182", static_cast<CciHand>(-1)), CCI_ERR_INVALID_ARGUMENT);

    EXPECT_TRUE(service->hand_requests().empty());
    EXPECT_EQ(service->session_requests().size(), 1u) << "no connection was opened for them";
}

TEST_F(CApiSetDeviceHandTest, CallsFromSeveralThreadsAtOnce) {
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    std::vector<std::thread> threads;
    std::vector<CciStatus> statuses(4, CCI_UNKNOWN_ERROR);
    for (size_t i = 0; i < statuses.size(); ++i)
        threads.emplace_back([&, i] {
            statuses[i] = cci_set_device_hand(s.handle, "8813BF63E182", i % 2 ? CCI_HAND_RIGHT : CCI_HAND_LEFT);
        });
    // The caller's Session keeps working meanwhile
    expect_session_still_works(s);
    for (auto &thread : threads)
        thread.join();

    for (CciStatus status : statuses)
        EXPECT_EQ(status, CCI_SUCCESS);
    EXPECT_EQ(service->hand_requests().size(), statuses.size());
}

TEST_F(CApiTest, ClientListingTransaction) {
    service->set_clients({{321, "Game.exe"}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    ClientListingTransactionHandle transaction = cci_start_client_listing_transaction();
    size_t count = 0;
    ASSERT_EQ(cci_fetch_client_listing(s.handle, transaction, &count), CCI_SUCCESS);
    ASSERT_EQ(count, 1u);
    ClientDescription client{};
    cci_get_client_listing(transaction, &client);

    EXPECT_EQ(client.processID, 321u);
    EXPECT_STREQ(client.processName, "Game.exe");
    cci_end_client_listing_transaction(transaction);
}

TEST_F(CApiTest, LeftAndRightDevice) {
    service->set_devices({{"Maestro", "L-1", false, true}});
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);
    // Fetch once first: left/right come from the device monitor's first fetch.
    DeviceListingTransactionHandle transaction = cci_start_device_listing_transaction();
    size_t count = 0;
    ASSERT_EQ(cci_fetch_device_listing(s.handle, transaction, &count), CCI_SUCCESS);
    cci_end_device_listing_transaction(transaction);

    DeviceDescription left{};
    ASSERT_EQ(cci_get_left_device(s.handle, &left), CCI_SUCCESS);
    EXPECT_STREQ(left.serialNumber, "L-1");
    EXPECT_EQ(cci_get_left_device(s.handle, nullptr), CCI_SUCCESS) << "out may be null";

    DeviceDescription right{};
    EXPECT_EQ(cci_get_right_device(s.handle, &right), CCI_NO_DEVICE);
}

TEST_F(CApiTest, PlainSessionHasNoHapticState) {
    Session s;
    ASSERT_EQ(cci_create_session(&s.handle), CCI_SUCCESS);

    HapticState *left = nullptr, *right = nullptr;
    const HapticState *globalLeft = nullptr, *globalRight = nullptr;
    bool changed = false;
    EXPECT_EQ(cci_get_session_haptic_state(s.handle, &left, &right), CCI_ERR_SESSION_INVALID_HANDLE);
    EXPECT_EQ(cci_get_global_haptic_state(s.handle, &globalLeft, &globalRight), CCI_ERR_SESSION_INVALID_HANDLE);
    EXPECT_EQ(cci_signal_session_haptic_state_changed(s.handle), CCI_ERR_SESSION_INVALID_HANDLE);
    EXPECT_EQ(cci_wait_global_haptic_state_changed(s.handle, 10, &changed), CCI_ERR_SESSION_INVALID_HANDLE);
}

TEST_F(CApiTest, ReadOnlyHapticSessionReadsButCannotWrite) {
    service->globalState.left()->thumbVibrationAmplitude = 0.6f;
    Session s;
    ASSERT_EQ(cci_create_readonly_haptic_session(&s.handle), CCI_SUCCESS);

    const HapticState *left = nullptr, *right = nullptr;
    ASSERT_EQ(cci_get_global_haptic_state(s.handle, &left, &right), CCI_SUCCESS);
    EXPECT_FLOAT_EQ(left->thumbVibrationAmplitude, 0.6f);
    EXPECT_EQ(right, left + 1);

    HapticState *writeLeft = nullptr, *writeRight = nullptr;
    EXPECT_EQ(cci_get_session_haptic_state(s.handle, &writeLeft, &writeRight), CCI_ERR_SESSION_INVALID_HANDLE);
}

TEST_F(CApiTest, WaitGlobalHapticStateChanged) {
    Session s;
    ASSERT_EQ(cci_create_readonly_haptic_session(&s.handle), CCI_SUCCESS);

    bool changed = true;
    ASSERT_EQ(cci_wait_global_haptic_state_changed(s.handle, 10, &changed), CCI_SUCCESS);
    EXPECT_FALSE(changed);

    service->globalStateChanged.set();
    ASSERT_EQ(cci_wait_global_haptic_state_changed(s.handle, 10, &changed), CCI_SUCCESS);
    EXPECT_TRUE(changed);
}

TEST_F(CApiTest, MutableSessionWritesAndSignals) {
    Session s;
    ASSERT_EQ(cci_create_mutable_haptic_session(&s.handle), CCI_SUCCESS);

    HapticState *left = nullptr, *right = nullptr;
    ASSERT_EQ(cci_get_session_haptic_state(s.handle, &left, &right), CCI_SUCCESS);
    right->indexForceFeedbackAmplitude = 0.3f;
    left->middleVibrationEffect = 4;

    EXPECT_FLOAT_EQ(service->sessionState.right()->indexForceFeedbackAmplitude, 0.3f);
    EXPECT_EQ(service->sessionState.left()->middleVibrationEffect, 4);
    EXPECT_EQ(cci_signal_session_haptic_state_changed(s.handle), CCI_SUCCESS);
}

TEST_F(CApiTest, AccessDeniedReturnsItsStatus) {
    service->set_grant_access(false);
    CciSessionHandle handle = nullptr;

    EXPECT_EQ(cci_create_mutable_haptic_session(&handle), CCI_ERR_SESSION_ACCESS_DENIED);
    EXPECT_EQ(handle, nullptr);
}

TEST_F(CApiWithoutServiceTest, CreateSessionReturnsPipeFailedToOpen) {
    CciSessionHandle handle = nullptr;
    EXPECT_EQ(cci_create_session(&handle), CCI_ERR_PIPE_FAILED_TO_OPEN);
    EXPECT_EQ(handle, nullptr);
}

TEST(CApiErrorStrings, EveryStatusHasAMessage) {
    EXPECT_STREQ(cci_get_error_string(CCI_SUCCESS), "Success");
    EXPECT_STREQ(cci_get_error_string(CCI_ERR_SESSION_INVALID_HANDLE), "Invalid session handle");
    for (int status = CCI_SUCCESS; status <= CCI_ERR_DEVICE_REFUSED; ++status)
        EXPECT_NE(cci_get_error_string(static_cast<CciStatus>(status)), nullptr) << "status " << status;
    EXPECT_EQ(cci_get_error_string(static_cast<CciStatus>(CCI_ERR_DEVICE_REFUSED + 1)), nullptr);
}
