// Workers load modules directly. An isolated document receives the same modules as blobs.
async function loadModule(blob) {
  const url = URL.createObjectURL(blob);
  try { return await import(url); }
  finally { URL.revokeObjectURL(url); }
}

async function runtime(channel, modules) {
  const [workerModule, ascii, bytes, stdoutWeb, stdout, { mailbox }, frame] = await Promise.all(modules
    ? modules.map(loadModule)
    : ["worker", "ascii", "bytes", "stdout_web", "stdout", "mailbox"].map(name => import(`./${name}.js`)));
  const decode = new TextDecoder(), encode = new TextEncoder();
  const post = (reply, data) => channel.postMessage({ reply, data });
  const reply = payload => channel.postMessage({ payload });
  const failed = error => worker.failed(encode.encode(error.message));
  let program, dispatch, mounted;

  function mount(start) {
    if (mounted) throw Error("The preview is already mounted.");
    mounted = start;
  }

  const worker = workerModule.instantiate({
    has_export: (name, arity) => {
      const fn = program[decode.decode(name)];
      return typeof fn === "function" && fn.length === Number(arity);
    },
    mounted: () => Boolean(mounted),
    call_main() {
      const value = program.main();
      if (value === undefined) return new Uint8Array();
      if (value instanceof Uint8Array) return value;
      const text = typeof value === "object"
        ? JSON.stringify(value, (_, v) => typeof v === "bigint" ? String(v) : v) : String(value);
      return encode.encode(text);
    },
    call_pixel(x, y, frame) {
      const value = program.pixel(x, y, frame);
      if (typeof value !== "bigint" || value < 0n) throw TypeError("pixel must return an unsigned integer.");
      return value;
    },
    allocate_frame: size => new Uint8ClampedArray(Number(size)),
    post_frame: (reply, data) => channel.postMessage({ reply, data }, [data.buffer]),
    reject_frame: post,
    post
  });

  const sink = worker.new_console(), limit = Number(worker.line_limit());
  const log = value => worker.log(sink, encode.encode(String(value).slice(0, limit)));
  return async ({ data }) => {
    try {
      if (data.command) return dispatch(data.command);
      if (data.frame !== undefined) return worker.render(data.frame);
      mounted = dispatch = null;
      const adapter = data.example ? await import(`./examples/${data.example}/worker.js`) : frame;
      const module = await loadModule(new Blob([data.source], { type: "text/javascript" }));
      const host = { console: { log }, ...adapter?.bindings(mount, mailbox) };
      const provider = stdoutWeb.instantiate(host);
      const imports = { ...ascii.instantiate(), ...bytes.instantiate(), ...provider, ...stdout.instantiate(host, provider) };
      program = await module.instantiate(host, imports, data.wasm);
      worker.start();
      // Initialize actor inboxes only after main has left the Wasm arena.
      if (mounted) {
        dispatch = mounted(program, reply);
        if (frame) reply({});
      }
    } catch (error) { failed(error); }
  };
}

if (typeof document === "undefined") {
  const ready = runtime(self);
  self.onmessage = async event => (await ready)(event);
} else {
  self.onmessage = async event => {
    if (event.source !== parent || !event.ports.length) return;
    self.onmessage = null;
    const [port] = event.ports;
    try {
      port.onmessage = await runtime(port, event.data.modules);
      await port.onmessage(event);
    } catch (error) { port.postMessage({ error: error.message }); }
  };
}
