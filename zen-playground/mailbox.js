// A Zen receive is synchronous. A microtask delivers each envelope after
// the current export returns, so a callback never re-enters its Wasm arena.
export function mailbox(receive) {
  let open = true;
  function deliver(mail) {
    if (!open) throw Error("Mailbox closed.");
    if (!receive(mail)) throw Error("Message rejected by receive().");
  }
  function send(mail) {
    const envelope = { ...mail };
    return Promise.resolve().then(() => deliver(envelope));
  }
  function settle(promise, completion) {
    return Promise.resolve(promise).then(
      value => { if (open) deliver(completion(true)); return value; },
      error => { if (open) deliver(completion(false)); throw error; }
    );
  }
  return { send, settle, close() { open = false; } };
}
