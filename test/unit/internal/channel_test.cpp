#include <gtest/gtest.h>

#include <contactci/haptic_state.h>

#include "fake_channel.h"

using testsupport::FakeChannel;

namespace {
    template <typename Action>
    CciStatus status_of(Action action) {
        try {
            action();
        } catch (const contactci::Exception &e) {
            return e.get_error_code();
        }
        return CCI_SUCCESS;
    }

    std::string session_reply(uint32_t protocolVersion) {
        SessionInitializationResponseMessage response;
        response.set_ishapticaccessgranted(true);
        response.set_protocolversion(protocolVersion);
        return response.SerializeAsString();
    }
}

// Wire format: a PacketHeader (two fixed32 fields: length, opcode) followed by
// `length` bytes of the protobuf message.

TEST(Channel, HeaderIsTenBytes) {
    FakeChannel channel;
    EXPECT_EQ(channel.HeaderSize, 10u);
}

TEST(Channel, SendDelimitedWritesHeaderThenBody) {
    FakeChannel channel;
    SessionInitializationRequestMessage message;
    message.set_ishapticsession(true);
    message.set_wantshapticwriteaccess(false);

    channel.send_delimited(OpCode::opSessionInitializationRequestMessage, message);

    PacketHeader header = channel.sent_header();
    EXPECT_EQ(header.opcode(), static_cast<uint32_t>(OpCode::opSessionInitializationRequestMessage));
    EXPECT_EQ(header.length(), message.ByteSizeLong());
    EXPECT_EQ(channel.sent.size(), channel.HeaderSize + message.ByteSizeLong());

    SessionInitializationRequestMessage decoded;
    ASSERT_TRUE(decoded.ParseFromString(channel.sent_body()));
    EXPECT_TRUE(decoded.ishapticsession());
    EXPECT_FALSE(decoded.wantshapticwriteaccess());
}

TEST(Channel, GetDeviceListSendsRequestAndParsesResponse) {
    FakeChannel channel;
    DeviceListResponseMessage response;
    auto *left = response.add_devices();
    left->set_productline("Maestro");
    left->set_serialnumber("L-1");
    left->set_isright(false);
    left->set_isconnected(true);
    auto *right = response.add_devices();
    right->set_productline("Maestro");
    right->set_serialnumber("R-1");
    right->set_isright(true);
    right->set_isconnected(false);
    channel.queue_response(OpCode::opDeviceListResponseMessage, response.SerializeAsString());

    DeviceListResponseMessage result = channel.get_device_list();

    EXPECT_EQ(channel.sent_header().opcode(), static_cast<uint32_t>(OpCode::opDeviceListRequestMessage));
    EXPECT_EQ(channel.sent_header().length(), 0u);
    ASSERT_EQ(result.devices_size(), 2);
    EXPECT_EQ(result.devices(0).serialnumber(), "L-1");
    EXPECT_TRUE(result.devices(0).isconnected());
    EXPECT_EQ(result.devices(1).serialnumber(), "R-1");
    EXPECT_TRUE(result.devices(1).isright());
    EXPECT_TRUE(channel.inbound.empty()) << "the whole response should have been consumed";
}

TEST(Channel, GetClientListSendsRequestAndParsesResponse) {
    FakeChannel channel;
    ClientListResponseMessage response;
    auto *client = response.add_clients();
    client->set_processid(1234);
    client->set_processname("Game.exe");
    channel.queue_response(OpCode::opClientListResponseMessage, response.SerializeAsString());

    ClientListResponseMessage result = channel.get_client_list();

    EXPECT_EQ(channel.sent_header().opcode(), static_cast<uint32_t>(OpCode::opClientListRequestMessage));
    ASSERT_EQ(result.clients_size(), 1);
    EXPECT_EQ(result.clients(0).processid(), 1234u);
    EXPECT_EQ(result.clients(0).processname(), "Game.exe");
}

TEST(Channel, InitializeSessionSendsRequestedAccessAndReturnsTheResponse) {
    FakeChannel channel;
    SessionInitializationResponseMessage response;
    response.set_version("2.1.0");
    response.set_isinteractive(true);
    response.set_ishapticaccessgranted(true);
    response.set_hapticwritesharedmemoryname("Local\\write");
    response.set_protocolversion(CONTACTCI_PROTOCOL_VERSION);
    channel.queue_response(OpCode::opSessionInitializationResponseMessage, response.SerializeAsString());

    SessionInitializationResponseMessage result = channel.initialize_session(true, true);

    SessionInitializationRequestMessage request;
    ASSERT_TRUE(request.ParseFromString(channel.sent_body()));
    EXPECT_TRUE(request.ishapticsession());
    EXPECT_TRUE(request.wantshapticwriteaccess());
    EXPECT_EQ(request.protocolversion(), static_cast<uint32_t>(CONTACTCI_PROTOCOL_VERSION));
    EXPECT_EQ(result.version(), "2.1.0");
    EXPECT_TRUE(result.isinteractive());
    EXPECT_TRUE(result.ishapticaccessgranted());
    EXPECT_EQ(result.hapticwritesharedmemoryname(), "Local\\write");
}

// Contract §3, "Protocol version": the Service replies with the version Core asked for, or refuses.
TEST(Channel, InitializeSessionRefusesAnotherProtocolVersion) {
    FakeChannel channel;
    channel.queue_response(OpCode::opSessionInitializationResponseMessage, session_reply(CONTACTCI_PROTOCOL_VERSION + 1));

    EXPECT_EQ(status_of([&] { channel.initialize_session(true, true); }), CCI_ERR_SESSION_PROTOCOL_MISMATCH);
}

// 0 is a Service from before the field: every Windows Service, which means 1, and no Linux Service.
TEST(Channel, InitializeSessionReadsProtocolVersionZeroAsOneOnlyOnWindows) {
    FakeChannel channel;
    channel.queue_response(OpCode::opSessionInitializationResponseMessage, session_reply(0));

#ifdef _WIN32
    EXPECT_EQ(status_of([&] { channel.initialize_session(true, true); }), CCI_SUCCESS);
#else
    EXPECT_EQ(status_of([&] { channel.initialize_session(true, true); }), CCI_ERR_SESSION_PROTOCOL_MISMATCH);
#endif
}

// A reply that isn't opcode 45 is a broken Service, not a refusal, and its length is never trusted.
TEST(Channel, InitializeSessionRejectsAReplyWithAnotherOpcodeWithoutReadingIt) {
    FakeChannel channel;
    channel.queue_response(OpCode::opDeviceListResponseMessage, session_reply(CONTACTCI_PROTOCOL_VERSION));

    EXPECT_EQ(status_of([&] { channel.initialize_session(true, true); }), CCI_ERR_PIPE_FAILED_TO_READ);
    ASSERT_EQ(channel.receiveSizes.size(), 1u) << "only the header should have been read";
}

TEST(Channel, InitializeSessionRejectsAReplyThatDoesNotParse) {
    FakeChannel channel;
    channel.queue_response(OpCode::opSessionInitializationResponseMessage, std::string("\x0a\xff", 2));

    EXPECT_EQ(status_of([&] { channel.initialize_session(true, true); }), CCI_ERR_PIPE_FAILED_TO_READ);
}

// Regression test: the request lock used to be taken with lock()/unlock(), so a
// failed read left it held and the next request on the channel spun forever.
TEST(Channel, FailedRequestReleasesTheLock) {
    FakeChannel channel;
    channel.failNextReceive = true;
    try {
        channel.get_device_list();
        FAIL() << "a failed read should throw";
    } catch (const contactci::Exception &e) {
        EXPECT_EQ(e.get_error_code(), CCI_ERR_PIPE_FAILED_TO_READ);
    }

    ClientListResponseMessage response;
    response.add_clients()->set_processname("Next.exe");
    channel.queue_response(OpCode::opClientListResponseMessage, response.SerializeAsString());

    ClientListResponseMessage result = channel.get_client_list();   // hangs here if the lock leaked
    ASSERT_EQ(result.clients_size(), 1);
    EXPECT_EQ(result.clients(0).processname(), "Next.exe");
}

// Documents current behaviour (see SECURITY.md): the body length comes from
// the peer's header and is read as-is - the header first, then exactly that
// many bytes. Nothing bounds it.
TEST(Channel, ReceiveDelimitedReadsTheLengthTheHeaderDeclares) {
    FakeChannel channel;
    channel.queue_response(OpCode::opDeviceListResponseMessage, std::string(1000, '\0'));

    std::string body = channel.receive_delimited();

    ASSERT_EQ(channel.receiveSizes.size(), 2u);
    EXPECT_EQ(channel.receiveSizes[0], channel.HeaderSize);
    EXPECT_EQ(channel.receiveSizes[1], 1000u);
    EXPECT_EQ(body.size(), 1000u);
}

// Known defect, pinned (see SECURITY.md): ParseFromString's result is ignored.
// A truncated response is not rejected - protobuf's partial parse leaves a
// phantom, empty device behind, and the library returns it as if the service
// had sent it. When the library starts rejecting malformed responses, this
// test fails on purpose - update it.
TEST(Channel, KnownDefect_MalformedResponseIsSilentlyAccepted) {
    const std::string malformed("\x0a\xff", 2);   // field 1 (devices), declared 255 bytes long, none present
    DeviceListResponseMessage probe;
    ASSERT_FALSE(probe.ParseFromString(malformed)) << "test input must really be malformed";

    FakeChannel channel;
    channel.queue_response(OpCode::opDeviceListResponseMessage, malformed);

    DeviceListResponseMessage result;
    EXPECT_NO_THROW(result = channel.get_device_list());
    ASSERT_EQ(result.devices_size(), 1) << "the partial parse's phantom device";
    EXPECT_EQ(result.devices(0).serialnumber(), "");
    EXPECT_FALSE(result.devices(0).isconnected());
}

// SetDeviceHandMessage (opcode 70) and its reply (opcode 71)

TEST(Channel, SetDeviceHandSendsSerialAndHandAndParsesTheReply) {
    FakeChannel channel;
    SetDeviceHandReply reply;
    reply.set_result(3);
    reply.set_message("write failed");
    channel.queue_response(OpCode::opSetDeviceHandReply, reply.SerializeAsString());

    std::optional<SetDeviceHandReply> answer = channel.set_device_hand("8813BF63E182", 2, std::chrono::seconds(1));

    EXPECT_EQ(channel.sent_header().opcode(), static_cast<uint32_t>(OpCode::opSetDeviceHandMessage));
    SetDeviceHandMessage sent;
    ASSERT_TRUE(sent.ParseFromString(channel.sent_body()));
    EXPECT_EQ(sent.serialnumber(), "8813BF63E182");
    EXPECT_EQ(sent.hand(), 2u);

    ASSERT_TRUE(answer.has_value());
    EXPECT_EQ(answer->result(), 3u);
    EXPECT_EQ(answer->message(), "write failed");
}

TEST(Channel, SetDeviceHandWithNoReplyIsEmpty) {
    FakeChannel channel;
    EXPECT_FALSE(channel.set_device_hand("A", 1, std::chrono::milliseconds(10)).has_value());
}

TEST(Channel, SetDeviceHandOnAConnectionTheServiceClosedIsEmpty) {
    FakeChannel channel;
    channel.failNextReceive = true;
    EXPECT_FALSE(channel.set_device_hand("A", 1, std::chrono::milliseconds(10)).has_value());
}

TEST(Channel, SetDeviceHandRejectsAReplyWithAnotherOpcode) {
    FakeChannel channel;
    channel.queue_response(OpCode::opDeviceListResponseMessage, "");
    EXPECT_EQ(status_of([&] { channel.set_device_hand("A", 1, std::chrono::seconds(1)); }), CCI_ERR_PIPE_FAILED_TO_READ);
}

TEST(Channel, SetDeviceHandRejectsAReplyThatDoesNotParse) {
    FakeChannel channel;
    channel.queue_response(OpCode::opSetDeviceHandReply, std::string("\x0a\xff", 2));
    EXPECT_EQ(status_of([&] { channel.set_device_hand("A", 1, std::chrono::seconds(1)); }), CCI_ERR_PIPE_FAILED_TO_READ);
}
