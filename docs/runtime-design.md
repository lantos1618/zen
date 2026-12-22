# Zen bytes, memory, and concurrency

[Language reference](language-reference.md) · [Compiler reference](compiler-reference.md)

Zen's runtime design follows bytes from storage through decoding, typed computation, and output. The writer and copy examples below use the current standard library. Later sections also describe planned APIs.

## Byte I/O and typed streams

```text
Reader → bounded buffer → decoder → typed value or view → transform → encoder → Writer
```

A slice borrows storage. A reader fills storage supplied by its caller, and a writer accepts bytes from its caller. A decoder gives those bytes meaning. Each format specifies bit widths, byte order, field lengths, and validity rules independently of the target's struct layout and calling convention.

The caller chooses the endpoints and adapters. A file, TCP stream, or memory buffer can supply byte I/O. A TLS adapter can accept plaintext bytes and write encrypted records over a connection. An SSE encoder accepts events and writes their wire representation to an HTTP body. An audio stage works with typed sample frames and a bounded queue. Each adapter owns the extra rules for its format. [Linux socket I/O](https://man7.org/linux/man-pages/man7/socket.7.html) · [SSE event format](https://html.spec.whatwg.org/multipage/server-sent-events.html#parsing-an-event-stream)

### Writing to a file or socket

Import `write_all` from [std.io](../std/io.zh) for concrete writers. When the destination is chosen at runtime, [std.writer](../std/writer.zh) wraps either a file descriptor or a socket. The owner keeps the chosen endpoint open for the call.

```zen
{write_all, WriteError} = @pkg.std.io
{FileDescriptor} = @pkg.std.os
{Socket} = @pkg.std.sock
{Writer, WriterTarget} = @pkg.std.writer

send = (file: FileDescriptor, socket: Socket, network: bool, bytes: Slice<u8>) Res<void, WriteError> {
    target = network ?
        | true => WriterTarget.Network(socket)
        | false => WriterTarget.File(file);
    Writer(target: target).write_all(bytes)
}
```

When the endpoint is known, `file.write_all(bytes)` and `write_all<FileDescriptor>(file, bytes)` select the same specialization. A user-defined writer implements `WriterTrait`. Its `write_some(text, start, length)` returns `.Some(n)` for the accepted prefix or `.None()` on failure. The shared loop checks the range, skips empty writes, and rejects zero progress or a count larger than requested. `write_range_all` measures `WriteError.accepted` relative to the requested range. The current API does not distinguish a blocked writer from a permanent failure.

### Copying one chunk

```zen
{Allocation} = @pkg.std.mem
{Socket} = @pkg.std.sock
{CopyStep, copy} = @pkg.std.stream
{Writer} = @pkg.std.writer

forward = (source: Socket, destination: Writer, storage: Allocation) Res<CopyStep, Allocation> {
    source.copy(destination, storage)
}
```

[std.stream](../std/stream.zh) performs one blocking read per call. It accepts a socket or file descriptor including stdin. The caller supplies a nonempty allocation and keeps its allocator. The return value determines who holds the bytes next.

| Outcome | Next action |
| --- | --- |
| `.Err(original)` | The buffer was empty or the read failed. Reuse the original allocation or free it. |
| `.Ok(step)` with `.Copied(n)` | The writer accepted the whole chunk. Use `step.take_storage()` for the next read. |
| `.Ok(step)` with `.Eof` | Return `step.take_storage()` to its allocator. |
| `.Ok(step)` with `.WriteFailed(n)` | `step.resume(destination)` retries the suffix starting at byte `n`. To abandon the suffix, take back the storage. |

The [actor example](../tests/compiler/stream_client.z) sends a descriptor to a worker. The worker reuses an arena allocation, releases it before resetting the arena and replies on completion. The [retry test](../tests/compiler/writer_client.z) switches destinations after a short write.

### Planned formatting and buffering

A future `out.line("hash={hash:016x}")` could check interpolation at compile time and write the formatted value plus LF with the same progress rules. Buffered adapters would also need explicit flush and finalization operations.

Partial progress matters when a writer fails or would block. A nonblocking adapter can retain the pending encoded bytes and resume from the first byte the writer has yet to accept. To replace a live destination, the caller establishes a boundary, drains or finishes the old adapter, and starts the next stream. To publish a complete generated file, write to a temporary file and rename it after successful finalization. [Go writer interface](https://pkg.go.dev/io#Writer) · [Zig buffering](https://ziglang.org/download/0.15.1/release-notes.html#New-stdIoWriter-and-stdIoReader-API) · [Compiler output contract](compiler-reference.md#52-the-sink-operation)

### What to carry over

- **Erlang** makes bit widths, byte order, and lengths bound by earlier fields visible in binary patterns. Its socket API also lets a process request one delivery at a time. Zen can start with checked byte operations and a plain decoder function. [Bit syntax](https://www.erlang.org/doc/system/bit_syntax.html#matching-binaries) · [Socket delivery](https://www.erlang.org/doc/apps/kernel/gen_tcp.html)
- **Cap’n Proto** specifies a portable layout with fixed-width fields and relative pointers. Readers can access fields in the encoded buffer with bounds and traversal checks. Zen can expose a checked view where the encoding permits it and decode fields where a conversion is required. Its RPC pipelining also shows how dependent operations can travel together without an intervening round trip. [Encoding](https://capnproto.org/encoding.html) · [RPC](https://capnproto.org/rpc.html)
- **QUIC** delivers ordered bytes per stream and applies credit both per stream and across the connection. Use the same idea of receiver capacity for local queues. A slow consumer can pause the producer at a configured limit. [Streams](https://www.rfc-editor.org/rfc/rfc9000.html#section-2) · [Flow control](https://www.rfc-editor.org/rfc/rfc9000.html#section-4.1)
- **Arrow** lays out columns to suit scans and vectorized transforms. Zen should let data keep the layout that fits its computation while using the same byte I/O at the boundary. [Columnar format](https://arrow.apache.org/docs/format/Columnar.html)

## Bits and byte utilities

A byte is a `u8`. Fixed-width integers are two's-complement bit patterns with signed or unsigned interpretation. A bit index starts at zero for the least significant bit of an integer. Byte order describes how that integer is laid out in memory or on the wire.

| Operation | Proposed source rule |
| --- | --- |
| `&`, `\|`, `^`, `~` | Operate at the declared integer width and preserve it. A fitting literal can take its operand's type. Widen explicitly for mixed-width operands. |
| `<<`, `>>` | The count may be another integer type. A negative count or a count at least the operand width traps. Left shift discards high bits. Right shift fills with zeros for unsigned types and the sign bit for signed types. |
| `+`, `-`, `*` | Checked arithmetic. Use `+%`, `-%`, `*%` for modulo arithmetic at the declared width. |
| `popcount`, `clz`, `ctz` | Proposed operations in `std.bits`. Counting leading or trailing zeros on zero returns the operand width. |

`Slice<u8>` is a built-in view over borrowed immutable bytes. No import is needed. Use indexing for a byte when the index is a program invariant. The proposed checked helpers `get` and `cut(offset, length)` handle offsets derived from input. These return `Res` and allocate nothing. An empty cut at the end succeeds. Bounds checks use `offset <= len` and `length <= len - offset` before computing a new address. The same rule applies to endian loads and stores. If a fixed-width slice store fails its bounds check, it leaves the destination bytes unchanged.

The `bytes` module exports `read_u16_be` and `read_u16_le`. Both take a borrowed byte slice, accept unaligned offsets, and return `Res.None()` when fewer than two bytes remain. Select the readers from `@pkg.std.bytes` in a package build or use `--interfaces std` for single-module emission. Wider loads and stores are planned. [Byte module](../std/bytes.z) · [Standard library manifest](../std/Package.z)

Keep the scalar implementations as the reference for future SIMD utilities such as finding a byte, comparing ranges, or reducing a block with XOR. A vectorized implementation must handle the tail within the original bounds. The C emitter must preserve Zen's widths despite integer promotion and guard shift counts before executing a C shift. [IR integer semantics](compiler-reference.md#b1-values-and-arithmetic) · [C draft, sections 6.3.1.1 and 6.5.7](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf)

### A wire frame

| Byte offset | Contents |
| --- | --- |
| 0 | Three high bits for kind (1–7), then five low bits for flags |
| 1–2 | Big-endian unsigned payload length |
| 3 onward | Exactly that many payload bytes, including zero |

`a5 00 03 01 02 04` is kind 5, flags 5, and payload `01 02 04`. The complete-frame decoder checks the header, kind, and exact payload length. The stream decoder consumes one frame at a time and leaves trailing bytes available for the next frame.

On a stream, a partial header or payload asks for more bytes. After reading the header, reject a length above the configured limit before reserving payload storage. EOF with no pending bytes ends the stream. EOF partway through a frame reports truncation. A complete frame exposes its payload as a slice while the backing bytes stay live. The consumer can process that view immediately or move the backing buffer and the payload range across an actor boundary once the borrow ends.

```zen
{read_u16_be} = @pkg.std.bytes

tag_kind = (tag: u8) u8 {
    tag / 32
}

tag_flags = (tag: u8) u8 {
    tag & 0x1f
}

payload_size = (wire: Slice<u8>) Res<u16> {
    read_u16_be(wire, 1)
}
```

Dividing a byte by 32 removes the low five flag bits. The endian read bounds-checks two bytes, then combines them as `(high_u16 << 8) | low_u16`. Widen each byte before the shift. At offset 1 there is no requirement that the input has `u16` alignment. A wire header stays a byte range. Decoded fields can live in registers or ordinary typed objects whose layout follows the target.

## Where the bytes live

| Storage | Who owns it and when it ends |
| --- | --- |
| Local `Vec<u8, N>` | The activation owns its inline bytes. A view stays within the local's lifetime. The compiler can keep scalars in registers and materialize addressed storage when needed. |
| Static byte literal | The module owns immutable bytes for the program lifetime. |
| Scratch `Arena` | The scope or actor owns it. Reset releases allocations made from the arena as a group. Views must end before reset. |
| Owned `Buf` | One owner holds an allocator-backed byte buffer. A move transfers its release obligation. `bytes()` borrows its initialized prefix. |

The internal slice model is an address and an element count, with lifetime and read permission checked separately. This describes what the compiler must preserve. Storage and foreign layout for Zen slices remain open. A buffer conceptually holds a block, initialized length, and the allocator that owns the block. Writable access requires a unique borrow. A grow, reset, or ownership transfer requires overlapping borrows to have ended. A raw FFI call that writes into spare capacity must establish how many bytes it actually initialized before the buffer exposes them.

The bootstrap [memory interface](../std/mem.zh) provides a byte-only `DynVec<A>` with an owned `Block<A>`. Its `push` and `reserve` methods take ownership and return `Res<DynVec<A>, GrowFailure<A>>`. The successful result owns the updated vector. On failure, `failure.recover()` yields the original vector with the same bytes, length, and capacity. Read the initialized length with `slice().len()` or lend the view directly to a Zen call with a non-slice result. Sema requires the vector to remain live throughout that use.

### Byte access and the OS boundary

Use one `u8` per byte and contiguous storage for byte ranges. The first internal representation to try for `Slice<u8>` is a pointer and a target-sized length in bytes. For `Slice<T>`, the length counts elements. Sema checks the element type, lifetime, and access permissions. The runtime enforces dynamic bounds, and the backend turns an in-bounds byte read into a one-byte load. A borrowed view can point into an array, literal, arena block, or owned buffer.

| Zen operation | Underlying work |
| --- | --- |
| `tag & 0x1f` | Integer AND at logical width `u8`. It can run entirely in registers. |
| `bytes[i]` or a checked byte read | Establish `i < len`, then load one byte at `ptr + i`. A checked utility returns absence if the check fails. |
| `bytes.cut(offset, length)` | Check the range and return a new view of the same storage. No allocation or copy. |
| Allocate from a scratch arena | Align and advance a cursor in existing storage. Request more storage from the upstream allocator only when needed. |
| Grow an OS-backed allocator | On Linux, a private platform layer can acquire and release page mappings with `mmap` and `munmap`. A buffer allocation can reuse part of an existing mapping. |
| Read bytes from a file | The private platform layer can call Linux `read` with a writable range and its capacity. On success, expose only the number of bytes the kernel reports writing. A read can return fewer bytes than requested. |

Byte reads, masks, and endian decoding use ordinary CPU operations on memory already in the process. The OS boundary provides storage or moves bytes across I/O interfaces. Keep Linux calls behind the allocator and I/O capabilities. A platform implementation can use libc wrappers or the target's syscall ABI without changing the `mem` or `bytes` modules. [Linux `mmap` and `munmap`](https://man7.org/linux/man-pages/man2/mmap.2.html) · [Linux `read`](https://man7.org/linux/man-pages/man2/read.2.html) · [Linux syscall ABI](https://man7.org/linux/man-pages/man2/syscall.2.html)

### Allocator boundary

The [memory interface](../std/mem.zh) uses static dispatch through the allocator type.

```zen
AllocatorTrait*<A> = {
    allocate: (allocator: MutPtr<A>, layout: Layout) Res<Allocation>,
    free: (allocator: MutPtr<A>, allocation: Allocation) void
}
```

`Allocation` transfers raw storage between the allocator and its caller. Low-level callers must return it to the same allocator. `allocate_block<A>` pairs that storage with the allocator after the allocation call. Consuming `Block<A>.release()` returns each nonempty allocation once. Empty blocks have no address to return. Sema checks moves, unreleased owners and ownership at control-flow joins.

**System allocator.** [SystemAllocator](../std/mem.z) uses C11 `aligned_alloc` and `free` through `stdlib.h`. Alignment must be a nonzero power of two. The physical allocation rounds up to a multiple of the alignment. The block exposes only the requested byte count. Invalid layouts, overflow and allocation failure return `None`. A valid zero-size request succeeds with an empty block.

**Bootstrap bulk append.** `DynVec.append` borrows a mutable vector and returns `Res<AppendError>`. It copies only the new bytes when spare capacity is available. On growth failure the same vector keeps its allocation, initialized bytes, length, and capacity. `append_owned` and `append_range` take ownership and return it through either the success value or `GrowFailure`. [Memory interface](../std/mem.zh)

**Arena.** [arena(capacity)](../std/arena.z) creates a fixed-size region. Copies of `owner.allocator()` share a cursor. Each allocation advances it by the required padding and size. Returning a block reduces the live count. `owner.reset()` rewinds the cursor only when no nonempty blocks remain. `owner.release()` disables new allocations immediately. The region stays alive until the last outstanding block is returned.

Each allocator copy carries a direct slot address and a generation. Zen locks only that slot and checks the generation before accessing the region. Opening an arena and returning its last allocation after close use an atomic stack of reusable slots. The byte buffer is freed on final release. Eight machine words per slot stay allocated up to peak demand so a stale handle can safely check its generation. A slot is retired before its generation could wrap.

[Zen](../std/arena.z) manages alignment, capacity, slot reuse and lifetimes. It binds `malloc` and `free` directly. The [native operations](../std/native/atomic_words.c) provide stable atomic words and pointer conversions for the FFI. Run `make check-stdlib` for [arena lifetime and growth](../tests/compiler/arena_client.z) and [concurrent use](../tests/compiler/check-arena.c). Run `make check-host-buffer` for system allocation and vector checks.

### Text and string builders

`Utf8` is a proof that a range of bytes is valid UTF-8. Validation borrows the bytes and allocates nothing. `StringBuilder` owns a `Buf` from an explicit allocator and preserves that proof on each append. Its first operations append a validated `Utf8` view, an encoded Unicode scalar, or ASCII produced by numeric formatting. Arbitrary bytes can be added to a `Buf` and then validated as text. A builder uses byte length and capacity and does not add a trailing zero. An append that fails leaves the previous text intact.

```zen
format_kind = (builder: MutPtr<StringBuilder>, label: Utf8, tag: u8) Res<void, AllocError> {
    builder.append_utf8(label).try();
    builder.append_decimal(tag >> 5)
}
```

`builder.text()` borrows the initialized bytes as `Utf8`. Use that view for synchronous output while the builder is live. To pass the line to another actor or retain it for an asynchronous write, move the owning buffer if its allocator permits transfer, or copy the bytes with an explicitly supplied transfer allocator. End any active text borrow before further mutation or moving the buffer.

## Crossing an actor boundary

For this example the reader borrows the incoming frame and decodes it synchronously. It copies the validated payload once with `Buf.copy(payload, transfer_alloc)`. If the network layer already supplies a transferable buffer, the reader can move that buffer with its decoded payload range and skip the copy. The worker receives ownership, borrows the bytes for an XOR reduction, and builds a text line in worker-local scratch storage. For the example frame the line is `kind=5 flags=5 bytes=3 xor=7`. After synchronous use of the line, the worker releases the message buffer and can reset its scratch arena.

```text
worker.try_send(consume job) -> Accepted | Rejected { reason, job }
reason = Full | Closed
```

The proposed job mailbox has a fixed capacity and is allocated during setup. Sending transfers ownership only on acceptance. A full or closed mailbox returns the original job intact. On `Full`, the reader can pause further reads, retain a bounded number of pending jobs, and retry when it has capacity credit. A capacity notification is a wakeup. Another sender may use the slot first, so a retry can still see `Full`. Actor handlers run one message at a time and yield between messages. They do not sleep waiting for a mailbox slot.

Enqueue publishes the sender's writes before dequeue allows the receiver to read them. Start with a lock around mailbox state and a scheduler wakeup. Make the capacity check, ownership transfer, and publication one operation under that lock. Accepted messages are ordered per sender. Closing rejects new submissions. A graceful close drains accepted messages. Cancellation drops any remaining queued buffers exactly once, after closing further sends. Runtime trap, restart, and scheduler fairness need their own contracts. [C++ synchronization and visibility](https://eel.is/c++draft/intro.races)

### Working example

[Mailbox](../std/mailbox.zh) provides a single reader and a shareable address for nonnegative `i32` messages. `send_address` and `receive_address` pass a borrowed address. `send_descriptor` consumes an [`OwnedDescriptor`](../std/os.zh) for a process-local file or socket. A successful send moves the owner to `receive_descriptor`. A failed send returns the owner in `.Err` for retry or close. Zen rejects a second use of the moved owner. The mailbox tags words, addresses and descriptors, and closing an inbox reclaims queued descriptors. Raw `FileDescriptor` views and `adopt_descriptor_unchecked` remain explicit escape hatches. A copied raw handle does not duplicate the OS resource. Senders must finish using an address before its mailbox closes. [Actor](../std/actor.zh) starts a detached POSIX thread with its own inbox and calls `actor_main* = (actor: Actor) void`. It closes the inbox on return. Direct mailbox receive waits for a message. [Actor client](../tests/compiler/actor_client.z)

[`std.reactor`](../std/reactor.zh) registers the actor inbox and socket descriptors with [`std.events`](../std/events.zh). Each wait reports a message, socket readiness, timeout or failure. Call `nonblocking` before using `Socket.try_read` or `Socket.try_write`. The [playground listener](../zen-playground/server/workers.z) sets its listener and accepted sockets nonblocking, then hands each accepted `OwnedDescriptor` to an actor. Two detached actors each maintain two connection slots and reusable allocator-backed buffers in [connection.z](../zen-playground/server/connection.z). A partially received request or response keeps its slot while other ready sockets run. Each compile job still runs synchronously within its actor, so simultaneous compile jobs can occupy both actors. A general actor scheduler, supervision and transferable allocation API remain design work. [Playground guide](../zen-playground/README.md#where-the-code-runs)

## Implementation order

1. Run the frame decoder and formatter on one thread. Decode from a slice and from a reader that splits the same data into chunks. Write the summary to memory and to a file through the same writer interface. Use this scalar version as the reference for later optimizations and actor handoff.
2. Supply a bounded scratch arena backed by caller storage, then add spill pages from an upstream allocator. Use a separate longer-lived allocator for queued buffers. Track which allocations are required by decoding, formatting, and transfer. The decoder should allocate zero bytes.
3. Run the same worker function from a mailbox on a host thread. Separate readiness waiting in the worker loop from message handling. This exposes the ownership, publication, and shutdown requirements before adding a scheduler.
4. Move the worker loop into the actor runtime. Give the runtime an explicit allocator for actor state, mailbox slots, and the ready queue. The scheduler may run different actors concurrently, but each actor has at most one active handler. Publish a mailbox or capacity wakeup to the scheduler, and join the worker threads before destroying allocator state they can still use. The first platform boundary only needs thread start and join, and a way to park and wake idle workers.

## Checks for the first implementation

| Layer | Check |
| --- | --- |
| Bit operations | Compile a narrow bit operation without leaking elevated C integer width. Test shift counts zero, width minus one, width, and a negative count. |
| Bytes | Read big- and little-endian golden vectors at offset 1. Check empty and truncated ranges, oversized offsets, and preservation of the destination when a fixed-width store falls outside its slice. |
| Framing | Decode the golden frame whole and at every possible split point. Decode two frames in one chunk. Reject an oversized length and distinguish clean EOF from truncation. |
| Writer | Compare memory and file output. Use a writer that accepts short prefixes and can fail after a prefix. Check progress, the reported error, and the final LF. |
| Allocator and storage | Test over-alignment, allocation failure, alias rejection during grow, and arena reset with address reuse. Reject escape of the reader's borrowed slice. |
| Text | Validate both valid and malformed UTF-8. Test allocation failure during append and reject escapes of a borrowed builder view. |
| Mailbox | Fill it, check that the rejected job keeps its ownership, then drain in order. Check closed sends, release on the worker, cancellation, and a producer racing close. |
