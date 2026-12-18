// Browser host for the generated preview worker. Zen constructs every reply.
import { instantiate } from "./worker.js";

const decode = new TextDecoder(), encode = new TextEncoder();
const post = (reply, data) => postMessage({ reply, data });
let program;
const worker = instantiate({
  has_export: (name, arity) => {
    const fn = program[decode.decode(name)];
    return typeof fn === "function" && fn.length === Number(arity);
  },
  call_main() {
    const value = program.main();
    const text = value == null ? "()" : typeof value === "object"
      ? JSON.stringify(value, (_, v) => typeof v === "bigint" ? String(v) : v) : String(value);
    return encode.encode(text);
  },
  call_pixel(x, y, frame) {
    const value = program.pixel(x, y, frame);
    if (typeof value !== "bigint" || value < 0n) throw TypeError("pixel must return an unsigned integer.");
    return value;
  },
  allocate_frame: size => new Uint8ClampedArray(Number(size)),
  post_frame: (reply, data) => postMessage({ reply, data }, [data.buffer]),
  reject_frame: post,
  post
});

const sink = worker.new_console(), limit = Number(worker.line_limit());
const log = value => worker.log(sink, encode.encode(String(value).slice(0, limit)));
self.onmessage = async ({ data }) => {
  try {
    if (data.frame !== undefined) return worker.render(data.frame);
    const url = URL.createObjectURL(new Blob([data.source], { type: "text/javascript" }));
    try {
      const module = await import(url);
      program = module.instantiate({ console: { log } });
    } finally {
      URL.revokeObjectURL(url);
    }
    worker.start();
  } catch (error) {
    worker.failed(encode.encode(error.message));
  }
};
