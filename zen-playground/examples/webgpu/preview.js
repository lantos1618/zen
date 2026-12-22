const unavailable = "WebGPU is unavailable. Open the local playground in a WebGPU browser with hardware acceleration enabled.";

export function bindings(mount, mailbox) {
  return {
    document, navigator, Array, Object, Float32Array, GPUBufferUsage: globalThis.GPUBufferUsage,
    preview: {
      unavailable: () => mount(() => fail(unavailable)),
      start: (canvas, context, shader, group, binding) => mount(program => {
        if (!navigator.gpu) return fail(unavailable);
        if (group > 0xffffffffn || binding > 0xffffffffn) throw RangeError("WebGPU group and binding must fit in u32.");
        launch(program, canvas, context, shader, group, binding, mailbox)
          .catch(error => fail(error.message || "WebGPU setup failed."));
      })
    }
  };
}

let device, resize, frame, inbox, closed = false;
function stop() {
  if (closed) return;
  closed = true;
  inbox?.close();
  cancelAnimationFrame(frame);
  resize?.disconnect();
  device?.destroy();
}
function fail(text) {
  if (closed) return;
  stop();
  const status = document.querySelector("[role=status]");
  status.hidden = false;
  status.textContent = text;
}

async function launch(program, canvas, context, shader, group, binding, mailbox) {
  window.addEventListener("pagehide", stop, { once: true });
  const display = program.display();
  inbox = mailbox(mail => program.display_receive(display, mail));
  const failure = program.display_completion(display, false);
  function wait(promise) {
    // Capture the expected reply now. A late reply cannot advance a later stage.
    const success = program.display_completion(display, true);
    return inbox.settle(promise, ok => ok ? success : failure);
  }
  const adapter = await wait(program.requestAdapter());
  if (closed) return;
  if (!adapter) return fail(unavailable);
  device = await wait(program.requestDevice(adapter));
  if (closed) return device.destroy();
  inbox.settle(device.lost, () => failure).then(
    () => fail("The GPU connection was lost. Press Run to reconnect."),
    error => fail(error.message)
  );
  device.onuncapturederror = event => { event.preventDefault(); fail(event.error.message); };
  device.pushErrorScope("validation");
  const module = program.prepare(device, context, new TextEncoder().encode(shader));
  const [info, error] = await Promise.all([module.getCompilationInfo?.(), device.popErrorScope()]);
  if (closed) return;
  const issue = info?.messages.find(item => item.type === "error");
  if (issue) return fail("Generated WGSL error at line " + issue.lineNum + ", column " + issue.linePos + ". " + issue.message);
  if (error) return fail(error.message);
  const pipeline = await wait(program.pipeline(device, module));
  if (closed) return;
  const renderer = program.bind(device, pipeline, group, binding, program.uniform_size());
  let camera = program.camera(), width, height;
  let playing = true, previous, dirty = false;
  function schedule() {
    dirty = true;
    if (!closed && frame == null && program.display_ready(display) && !document.hidden) frame = requestAnimationFrame(draw);
  }
  function draw(now) {
    frame = null;
    if (closed || !width || !height || document.hidden) return;
    try {
      if (playing) camera = program.tick(camera, now - (previous ?? now));
      previous = now;
      dirty = false;
      const submitted = program.render(display, device, context, renderer, width, height, camera);
      if (!submitted) return;
      wait(submitted).then(() => {
        if (dirty) schedule();
      }, error => fail(error.message || "WebGPU stopped drawing."));
      document.querySelector("[role=status]").hidden = true;
      if (playing) schedule();
    } catch (error) { fail(error.message); }
  }

  function rotate(x, y) {
    camera = program.orbit(camera, x, y);
    schedule();
  }
  let lastX, lastY;
  canvas.onpointerdown = event => {
    if (!event.isPrimary || event.button !== 0) return;
    canvas.setPointerCapture(event.pointerId);
    lastX = event.clientX;
    lastY = event.clientY;
  };
  canvas.onpointermove = event => {
    if (!canvas.hasPointerCapture(event.pointerId)) return;
    const scale = 5 / Math.min(canvas.clientWidth, canvas.clientHeight);
    rotate((event.clientX - lastX) * scale, (event.clientY - lastY) * scale);
    lastX = event.clientX;
    lastY = event.clientY;
  };
  canvas.onkeydown = event => {
    const step = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key];
    if (!step) return;
    event.preventDefault();
    rotate(0.12 * step[0], 0.12 * step[1]);
  };
  const motion = matchMedia("(prefers-reduced-motion: reduce)");
  const button = document.querySelector("button");
  function playback(run) {
    playing = run;
    previous = undefined;
    button.classList.toggle("paused", !playing);
    button.title = playing ? "Pause animation" : "Play animation";
    button.setAttribute("aria-label", button.title);
    schedule();
  }
  playback(!motion.matches);
  button.onclick = () => playback(!playing);
  motion.onchange = () => { if (motion.matches) playback(false); };
  document.addEventListener("visibilitychange", () => {
    previous = undefined;
    if (playing || dirty) schedule();
  });
  resize = new ResizeObserver(([{ contentRect: rect }]) => {
    if (closed) return;
    if (!rect.width || !rect.height) { width = height = 0; return; }
    const scale = Math.min(devicePixelRatio, Math.sqrt(900000 / (rect.width * rect.height)),
      device.limits.maxTextureDimension2D / Math.max(rect.width, rect.height));
    width = Math.max(1, Math.round(rect.width * scale));
    height = Math.max(1, Math.round(rect.height * scale));
    program.resize(canvas, BigInt(width), BigInt(height));
    schedule();
  });
  resize.observe(canvas);
}
