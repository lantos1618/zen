#include "cpp_packet_mailbox.hpp"
#include "../../src/runtime/mailbox.hpp"

#include <algorithm>
#include <cassert>
#include <charconv>
#include <cstdio>
#include <iterator>
#include <limits>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>

namespace zen_example {

std::optional<std::uint16_t> read_u16_be(Bytes bytes, std::size_t offset) {
    if (offset > bytes.size || bytes.size - offset < 2) {
        return std::nullopt;
    }
    const auto high = static_cast<std::uint32_t>(bytes.data[offset]);
    const auto low = static_cast<std::uint32_t>(bytes.data[offset + 1]);
    return static_cast<std::uint16_t>((high << 8) | low);
}

std::variant<Frame, DecodeError> decode(Bytes wire) {
    constexpr std::size_t header_size = 3;
    const auto length = read_u16_be(wire, 1);
    if (!length) {
        return DecodeError::ShortHeader;
    }
    const auto kind = static_cast<std::uint8_t>(wire.data[0] >> 5);
    const auto flags = static_cast<std::uint8_t>(wire.data[0] & 0x1f);
    if (kind == 0) {
        return DecodeError::InvalidKind;
    }
    if (*length != wire.size - header_size) {
        return DecodeError::LengthMismatch;
    }
    return Frame{kind, flags, {wire.data + header_size, *length}};
}

std::uint8_t xor_bytes(Bytes bytes) {
    std::uint8_t value = 0;
    for (std::size_t index = 0; index < bytes.size; ++index) {
        value ^= bytes.data[index];
    }
    return value;
}

std::optional<Buf> copy_bytes(Bytes bytes, std::pmr::memory_resource& resource) {
    try {
        Buf buffer(&resource);
        if (bytes.size != 0) {
            buffer.assign(bytes.data, bytes.data + bytes.size);
        }
        return buffer;
    } catch (const std::bad_alloc&) {
        return std::nullopt;
    }
}

StringBuilder::StringBuilder(std::pmr::memory_resource& resource) : bytes_(&resource) {}

void StringBuilder::append_ascii(std::string_view ascii) {
    if (ascii.empty()) {
        return;
    }
    if (std::any_of(ascii.begin(), ascii.end(), [](unsigned char byte) { return byte > 0x7f; })) {
        throw std::invalid_argument("append_ascii needs ASCII");
    }
    bytes_.insert(bytes_.end(), ascii.begin(), ascii.end());
}

void StringBuilder::append_decimal(unsigned value) {
    char digits[std::numeric_limits<unsigned>::digits10 + 1];
    const auto result = std::to_chars(digits, digits + sizeof(digits), value);
    append_ascii({digits, static_cast<std::size_t>(result.ptr - digits)});
}

std::string_view StringBuilder::text() const {
    if (bytes_.empty()) {
        return {};
    }
    return {reinterpret_cast<const char*>(bytes_.data()), bytes_.size()};
}

}

static void check_builder() {
    std::array<std::uint8_t, 16> storage;
    std::pmr::monotonic_buffer_resource scratch(
        storage.data(), storage.size(), std::pmr::null_memory_resource());
    zen_example::StringBuilder builder(scratch);
    assert(builder.text().empty());
    builder.append_ascii("ok");

    bool rejected_encoding = false;
    try {
        builder.append_ascii("\xff");
    } catch (const std::invalid_argument&) {
        rejected_encoding = true;
    }
    assert(rejected_encoding && builder.text() == "ok");

    bool exhausted = false;
    try {
        builder.append_ascii("this will not fit in sixteen bytes");
    } catch (const std::bad_alloc&) {
        exhausted = true;
    }
    assert(exhausted && builder.text() == "ok");
}

int main() {
    using namespace zen_example;
    using Mailbox = zen::runtime::Mailbox<Job, 2>;
    check_builder();
    const std::uint8_t packet[] = {0xa5, 0, 3, 1, 2, 4};
    const std::uint8_t endian[] = {0, 0xab, 0xcd};
    const std::uint8_t invalid_kind[] = {0, 0, 0};
    const std::uint8_t empty[] = {0x20, 0, 0};
    const std::uint8_t trailing[] = {0x20, 0, 0, 1};

    assert(read_u16_be({endian, sizeof(endian)}, 1) == 0xabcd);
    assert(!read_u16_be({endian, sizeof(endian)}, std::numeric_limits<std::size_t>::max()));
    for (std::size_t length = 0; length < 3; ++length) {
        assert(std::get<DecodeError>(decode({packet, length})) == DecodeError::ShortHeader);
    }
    assert(std::get<DecodeError>(decode({invalid_kind, 3})) == DecodeError::InvalidKind);
    assert(std::get<DecodeError>(decode({packet, 5})) == DecodeError::LengthMismatch);
    assert(std::get<DecodeError>(decode({trailing, 4})) == DecodeError::LengthMismatch);
    assert(std::get<Frame>(decode({empty, 3})).payload.size == 0);
    assert(xor_bytes({nullptr, 0}) == 0);

    std::pmr::synchronized_pool_resource transfer;
    std::array<std::uint8_t, 32> reader_storage;
    auto* const deny = std::pmr::null_memory_resource();
    std::pmr::monotonic_buffer_resource reader_scratch(
        reader_storage.data(), reader_storage.size(), deny);
    auto decode_and_copy = [&]() {
        Buf wire(std::begin(packet), std::end(packet), &reader_scratch);
        const auto frame = std::get<Frame>(decode({wire.data(), wire.size()}));
        assert(!copy_bytes(frame.payload, *deny));
        auto payload = copy_bytes(frame.payload, transfer);
        assert(payload.value().get_allocator().resource() == &transfer);
        return Job{frame.kind, frame.flags, std::move(payload.value())};
    };
    auto first = decode_and_copy();
    reader_scratch.release();
    auto second = decode_and_copy();
    reader_scratch.release();
    auto rejected = decode_and_copy();
    reader_scratch.release();
    auto after_close = decode_and_copy();
    reader_scratch.release();
    reader_storage.fill(0xff);

    const auto* first_address = first.payload.data();
    const auto* second_address = second.payload.data();
    const auto* rejected_address = rejected.payload.data();
    const auto* after_close_address = after_close.payload.data();
    const std::array expected_addresses{first_address, second_address, rejected_address};
    Mailbox mailbox;
    assert(!mailbox.try_receive());
    const auto sent_first = mailbox.try_send(first);
    const auto sent_second = mailbox.try_send(second);
    const auto overflow = mailbox.try_send(rejected);
    assert(sent_first == Mailbox::Send::Accepted && sent_second == Mailbox::Send::Accepted);
    assert(overflow == Mailbox::Send::Full && rejected.payload.data() == rejected_address);

    struct PacketProcessed {
        std::size_t bytes;
        std::uint8_t checksum;
    };
    zen::runtime::Mailbox<PacketProcessed, expected_addresses.size()> completions;
    std::thread worker([&] {
        std::array<std::uint8_t, 128> worker_storage;
        std::pmr::monotonic_buffer_resource scratch(worker_storage.data(), worker_storage.size(), deny);
        for (std::size_t index = 0; index < expected_addresses.size(); ++index) {
            {
                auto job = mailbox.wait_receive().value();
                assert(job.payload.data() == expected_addresses[index]);
                PacketProcessed processed{job.payload.size(), xor_bytes({job.payload.data(), job.payload.size()})};
                StringBuilder line(scratch);
                line.append_ascii("kind=");
                line.append_decimal(job.kind);
                line.append_ascii(" flags=");
                line.append_decimal(job.flags);
                line.append_ascii(" bytes=");
                line.append_decimal(static_cast<unsigned>(job.payload.size()));
                line.append_ascii(" xor=");
                line.append_decimal(processed.checksum);
                assert(line.text() == "kind=5 flags=5 bytes=3 xor=7");
                const auto sent = completions.try_send(processed);
                assert(sent == decltype(completions)::Send::Accepted);
            }  // The worker releases the message before reusing its scratch space.
            scratch.release();
        }
        const auto end = mailbox.wait_receive();
        assert(!end);
        completions.close();
    });
    const auto first_reply = completions.wait_receive().value();
    assert(first_reply.bytes == 3 && first_reply.checksum == 7);
    const auto retried = mailbox.try_send(rejected);
    assert(retried == Mailbox::Send::Accepted);
    mailbox.close();
    const auto closed = mailbox.try_send(after_close);
    assert(closed == Mailbox::Send::Closed && after_close.payload.data() == after_close_address);
    worker.join();
    for (std::size_t index = 1; index < expected_addresses.size(); ++index) {
        const auto reply = completions.try_receive().value();
        assert(reply.bytes == first_reply.bytes && reply.checksum == first_reply.checksum);
    }
    assert(!completions.try_receive());
    Mailbox polled;
    const auto polled_send = polled.try_send(after_close);
    assert(polled_send == Mailbox::Send::Accepted);
    polled.close();
    const auto pending = polled.try_receive();
    assert(pending && pending->payload.data() == after_close_address);
    assert(!polled.try_receive());
    std::puts("Frame, byte storage, mailbox ownership, and string builder checks passed.");
}
