// Browser implementations of src/browser.zh. Zen owns the opaque app state.
import { instantiate as linkProject } from "./project.js";
import { instantiate as linkApp } from "./app.js";
import { instantiate as linkEditor } from "./editor.js";
import { instantiate as linkAscii } from "./ascii.js";
import { instantiate as linkBytes } from "./bytes.js";

const $ = selector => document.querySelector(selector);
const input = $("#input"), canvas = $("canvas");
const dialog = $("#source-dialog"), moduleName = $("#module");
const ctx = canvas.getContext("2d", { alpha: false });
const encoder = new TextEncoder(), decoder = new TextDecoder();
const bytes = text => encoder.encode(text), text = value => decoder.decode(value);
const standard = { ...linkAscii(), ...linkBytes() };
const projectTools = linkProject(standard);
const picker = $("#example");
const projects = (await fetch("/examples").then(response => response.text())).trim().split("\n");
for (const option of [...picker.options]) if (!projects.includes(option.value)) option.remove();
for (const name of projects) if (![...picker.options].some(option => option.value === name)) picker.add(new Option(name, name));
const selected = [...picker.options].find(option => location.pathname === "/examples/" + option.value) ?? picker.options[0];
const slug = selected.value, base = "/examples/" + slug;
picker.value = slug;
picker.onchange = () => location.assign("/examples/" + picker.value);
window.onpageshow = () => { picker.value = slug; };
document.title = selected.text + " · Zen Playground";
if (selected.hasAttribute("data-console")) {
  const view = await fetch(base + "/index.html");
  if (!view.ok) throw Error("Could not load the console.");
  $("#log").outerHTML = await view.text();
}
const log = $("#log");
const originalFiles = await fetch(base + "/project.json").then(response => response.json());
const hostFiles = ["build.z", "index.z"].filter(name => Object.hasOwn(originalFiles, name));
const draftKey = `zen.${slug}.files.v${selected.dataset.version ?? 2}`;
let project = loadDraft() ?? structuredClone(originalFiles);
const files = (original = false) => original ? originalFiles : project;
let active, worker, watchdog, nextFrame;

function loadDraft() {
  try {
    const draft = JSON.parse(localStorage.getItem(draftKey));
    if (!draft || Object.keys(originalFiles).some(name => !Object.hasOwn(draft, name)) ||
        Object.keys(draft).length > 8) return;
    let names = "";
    for (const [file, value] of Object.entries(draft)) {
      if (typeof value !== "string" || !projectTools.available(bytes(names), bytes(file))) return;
      names += file;
    }
    // A saved draft may predate the read-only build program served today.
    for (const name of hostFiles) draft[name] = originalFiles[name];
    return draft;
  } catch { return null; }
}

function saveDraft() {
  try {
    const draft = JSON.stringify(project);
    if (draft === JSON.stringify(originalFiles)) localStorage.removeItem(draftKey);
    else localStorage.setItem(draftKey, draft);
    $("#local-save").textContent = "Saved locally";
  } catch { $("#local-save").textContent = "Unsaved"; }
}

function pressed(button, selected) {
  button.classList.toggle("active", selected);
  button.setAttribute("aria-pressed", selected);
}

function icon(selector, label, href) {
  const button = $(selector);
  button.title = label;
  button.setAttribute("aria-label", label);
  button.querySelector("use").setAttribute("href", href);
}

function append(message, style = "") {
  const row = document.createElement("div");
  row.className = style;
  row.textContent = message;
  log.append(row);
  log.scrollTop = log.scrollHeight;
}

// Keep the textarea responsible for paste, undo, selection and accessibility.
let source, fragment, offset;
const editor = linkEditor({
  ...standard,
  token(style, start, end) {
    const span = document.createElement("span");
    span.className = text(style);
    span.textContent = text(source.subarray(Number(start), Number(end)));
    fragment.append(text(source.subarray(offset, Number(start))), span);
    offset = Number(end);
  },
  position(line, column) { $("#cursor").textContent = "Ln " + line + ", Col " + column; },
  location(message, nameEnd, begin, end, detail) {
    const file = message.subarray(0, Number(nameEnd)), name = text(file);
    if (!Object.hasOwn(files(), name)) return;
    const content = bytes(files()[name]), line = editor.line_at(content, begin);
    const jump = document.createElement("button");
    jump.className = "error";
    jump.textContent = name + " · line " + line;
    jump.onclick = () => app.jump(model, file, content, begin, end, line);
    log.lastElementChild.replaceChildren(jump, "  " + text(message.subarray(Number(detail))).trimEnd());
    editor.excerpt(content, begin);
  },
  source_line(content, start, stop, column) {
    const excerpt = document.createElement("pre");
    const caret = document.createElement("span");
    caret.className = "error";
    caret.textContent = "-".repeat(Number(column)) + "^";
    excerpt.append(text(content.subarray(Number(start), Number(stop))) + "\n", caret);
    log.lastElementChild.append(excerpt);
    log.scrollTop = log.scrollHeight;
  }
});

function syncScroll() {
  $("#highlight").scrollLeft = input.scrollLeft;
  $("#highlight").scrollTop = input.scrollTop;
  $("#numbers").style.transform = "translateY(" + -input.scrollTop + "px)";
}

function repaint() {
  source = bytes(input.value);
  offset = 0;
  fragment = document.createDocumentFragment();
  editor.highlight(source);
  fragment.append(text(source.subarray(offset)) + "\n");
  $("#highlight").replaceChildren(fragment);
  const lines = Number(editor.line_at(source, BigInt(source.length)));
  $("#numbers").textContent = Array.from({ length: lines }, (_, i) => i + 1).join("\n");
  editor.cursor(source, BigInt(input.selectionStart));
  syncScroll();
}

function showFile(name, removable, canAdd) {
  active = text(name);
  $("#files").replaceChildren();
  for (const file of Object.keys(files())) {
    const tab = document.createElement("button");
    tab.innerHTML = '<svg><use href="#zen"/></svg>';
    tab.append(file);
    pressed(tab, file === active);
    tab.onclick = () => app.open_file(bytes(file));
    $("#files").append(tab);
  }
  $("#files .active").scrollIntoView({ block: "nearest", inline: "nearest" });
  $("#remove").hidden = !removable;
  $("#add").disabled = !canAdd;
  input.readOnly = hostFiles.includes(active);
  $("#manifest-note").hidden = !input.readOnly;
  $("#local-save").hidden = input.readOnly;
  input.value = files()[active];
  input.setSelectionRange(0, 0);
  input.scrollTop = input.scrollLeft = 0;
  repaint();
}

// Keep one build promise, including while the user switches tabs mid-build.
// Only compiler inputs belong in the key. The selected tab is a file read.
let revision;
async function inspect(body, target, retry = true) {
  const reused = revision?.body === body;
  if (!reused) {
    const result = body ? fetch(base + "/compile", {
      method: "POST", headers: { "Content-Type": "application/json" }, body
    }).then(async response => {
      const reply = await response.json();
      if (!response.ok && response.status !== 422) throw Error(reply.error);
      return reply;
    }) : { output: base };
    revision = { body, result };
  }
  const build = revision;
  try {
    const { output, error, ms } = await build.result;
    if (error !== undefined) return [false, bytes(error), bytes("")];
    const response = await fetch(output + "/inspect/" + target);
    if (response.status === 404) {
      // The server retains only the latest 32 edited runs.
      if (!retry || !body || !reused || revision?.body !== body) throw Error("Build output unavailable.");
      if (revision === build) revision = null;
      return inspect(body, target, false);
    }
    const value = response.ok && target === "web" ? output : await response.text();
    return [response.ok, bytes(value), bytes(body && !reused ? ms + " ms" : "")];
  } catch (error) {
    if (revision === build) revision = null;
    throw error;
  }
}

async function compile(id, target, emit) {
  const mode = text(target), backend = text(emit);
  for (const tab of $("#targets").children) pressed(tab, tab.dataset.mode === mode);
  $("#flag").textContent = backend === "web" ? "web_wasm32" : "--emit=" + backend;
  const opt = Number($("#opt").value);
  const starter = opt === 1 && JSON.stringify(project) === JSON.stringify(originalFiles);
  try {
    const sources = Object.fromEntries(Object.entries(project).filter(([name]) => !hostFiles.includes(name)));
    const body = starter ? "" : JSON.stringify({ files: sources, target: "inspect", opt });
    app.compiled(model, id, ...await inspect(body, backend));
  } catch (error) {
    app.compiled(model, id, false, bytes(error.message), bytes(""));
  }
}

const container = $("#example-preview");
let preview;
if (selected.hasAttribute("data-preview")) {
  const css = document.createElement("link");
  css.rel = "stylesheet";
  css.href = base + "/preview.css";
  document.head.append(css);
  const { mount } = await import(base + "/preview.js");
  preview = await mount(container, command => {
    app.session_command();
    worker.postMessage({ command });
  });
}

// A DOM program gets a fresh document without access to this page or its storage.
// Send the public modules over a private port so the frame needs no network access.
const framed = selected.hasAttribute("data-frame");
let frameModules;
async function loadProgram(root) {
  async function read(file) {
    const response = await fetch(root + "/" + file);
    if (!response.ok) throw Error("Could not load " + file + ". Run the project again.");
    return response.arrayBuffer();
  }
  const [source, wasm] = await Promise.all([read("main.js"), read("main.wasm")]);
  return {source, wasm};
}

function startFrame(root) {
  const frame = document.createElement("iframe");
  frame.sandbox = "allow-scripts";
  frame.title = selected.textContent + " preview";
  const { port1, port2 } = new MessageChannel();
  port1.terminate = () => { port1.close(); frame.remove(); };
  frame.onload = async () => {
    frame.onload = null;
    try {
      frameModules ??= Promise.all(["/worker", "/ascii", "/bytes", "/stdout_web", "/stdout", "/mailbox", base + "/preview"]
        .map(async name => {
          const response = await fetch(name + ".js", { cache: "no-store" });
          if (!response.ok) throw Error("Could not load " + name);
          return response.blob();
        }));
      const [modules, program] = await Promise.all([frameModules, loadProgram(root)]);
      if (worker === port1) frame.contentWindow.postMessage({ ...program, modules }, "*", [port2, program.source, program.wasm]);
    } catch (error) {
      frameModules = null;
      if (worker === port1) app.fail(model, bytes(error.message));
    }
  };
  frame.src = root + "/index.html";
  container.replaceChildren(frame);
  return port1;
}

async function startWorker(directory) {
  const root = text(directory);
  const instance = worker = framed ? startFrame(root) : new Worker("/runtime.js", { type: "module" });
  worker.onerror = event => { if (worker === instance) app.fail(model, bytes(event.message)); };
  worker.onmessage = ({ data }) => {
    if (worker !== instance) return;
    if (data.error) return app.fail(model, bytes(data.error));
    if (!Object.hasOwn(data, "payload")) return app.receive(model, data.reply, data.data);
    app.session_reply(model);
    try { preview?.receive(data.payload); }
    catch (error) { app.fail(model, bytes(error.message)); }
  };
  if (framed) return;
  try {
    const program = await loadProgram(root);
    if (worker === instance) instance.postMessage({ ...program, example: preview ? slug : null }, [program.source, program.wasm]);
  } catch (error) {
    if (worker === instance) app.fail(model, bytes(error.message));
  }
}

const app = linkApp({
  ...standard, ...projectTools, ...editor,
  editor: { insert: value => document.execCommand("insertText", false, value) },
  start_wide: () => selected.hasAttribute("data-wide"),
  set_layout(wide, label, href) {
    $("main").classList.toggle("wide", wide);
    icon("#expand", text(label), text(href));
    $("#expand span").textContent = text(label);
  },
  select_range(start, end, top) {
    input.focus();
    input.setSelectionRange(Number(start), Number(end));
    input.scrollTop = Number(top) * parseFloat(getComputedStyle(input).lineHeight);
    syncScroll();
  },
  paint(frame, data, width, height) {
    ctx.putImageData(new ImageData(data, Number(width), Number(height)), 0, 0);
    $("#frame").textContent = "Frame " + frame;
  },
  status(label, style) {
    $("#status").textContent = text(label);
    $("#status").className = text(style);
  },
  line: (prefix, body, style) => append(text(prefix) + text(body), text(style)),
  clear_console: () => log.replaceChildren(),
  panels(art, code, console) {
    container.hidden = art || code || console;
    $("#art").hidden = !art;
    $("#generated").hidden = !code;
    $("#console").hidden = !console;
  },
  show_code(output) {
    $("#code").textContent = text(output);
    $("#code").scrollTop = $("#code").scrollLeft = 0;
  },
  compile, start_worker: startWorker,
  stop_worker() { worker?.terminate(); worker = null; preview?.stop(); container.hidden = true; },
  arm_timeout(ms) { clearTimeout(watchdog); watchdog = setTimeout(() => app.timeout(model), Number(ms)); },
  cancel_timeout: () => clearTimeout(watchdog),
  cancel_tick: () => clearTimeout(nextFrame),
  schedule_tick(ms) { nextFrame = setTimeout(() => app.tick(model), Number(ms)); },
  request_frame: frame => worker.postMessage({ frame }),
  playback: (label, href) => icon("#toggle", text(label), text(href)),
  reduced_motion: () => matchMedia("(prefers-reduced-motion: reduce)").matches,
  visible: () => !document.hidden,
  restore_files() {
    project = structuredClone(originalFiles);
    saveDraft();
  },
  file_count: () => BigInt(Object.keys(files()).length),
  file_names: original => bytes(Object.keys(files(original)).join("")),
  file_content: (original, i) => bytes(Object.values(files(original))[Number(i)]),
  original_file: name => Object.hasOwn(originalFiles, text(name)),
  current_file: () => bytes(active), show_file: showFile,
  concat: (left, right) => bytes(text(left) + text(right)),
  create_file(name, contents) { files()[text(name)] = text(contents); saveDraft(); },
  delete_file(name) { delete files()[text(name)]; saveDraft(); },
  ask(action, title, button, needsName) {
    $("#question").textContent = text(title);
    $("#apply").textContent = text(button);
    $("#warning").textContent = "";
    moduleName.hidden = !needsName;
    moduleName.value = moduleName.defaultValue;
    dialog.onsubmit = event => {
      event.preventDefault();
      if (app.submit(model, action, bytes(moduleName.value.trim()))) dialog.close();
    };
    dialog.showModal();
    if (needsName) moduleName.select();
  },
  warn(message) { $("#warning").textContent = text(message); moduleName.select(); }
});
const model = app.init();

function download(name, url) {
  const a = document.createElement("a");
  a.href = url;
  a.download = name;
  a.click();
}

$("#save").onclick = () => {
  const url = URL.createObjectURL(new Blob([files()[active]], { type: "text/plain" }));
  download(active, url);
  setTimeout(() => URL.revokeObjectURL(url), 1000);
};
$("#snapshot").onclick = () => download("preview.png", canvas.toDataURL());
$("#copy").onclick = async () => {
  try {
    await navigator.clipboard.writeText($("#code").textContent);
    app.copied(true);
  } catch {
    getSelection().selectAllChildren($("#code"));
    app.copied(false);
  }
};
$("#cancel").onclick = () => dialog.close();
$("#add").onclick = () => app.add();
$("#remove").onclick = () => app.remove();
for (const action of ["reset", "toggle", "rewind", "expand"]) $("#" + action).onclick = () => app[action](model);
$("#clear").onclick = () => log.replaceChildren();
$("#run").onclick = () => app.preview(model);
for (const tab of $("#targets").children) tab.onclick = () => app.run(model, bytes(tab.dataset.mode), false);
$("#opt").onchange = () => app.run(model, bytes($("#targets .active").dataset.mode), true);
input.oninput = () => { files()[active] = input.value; saveDraft(); repaint(); app.edited(model); };
input.onscroll = syncScroll;
document.onselectionchange = () => editor.cursor(source, BigInt(input.selectionStart));
document.onvisibilitychange = () => app.visibility(model);
document.onkeydown = event => {
  if (!$("dialog[open]") && app.key(model, bytes(event.key), event.metaKey || event.ctrlKey,
      event.shiftKey, event.target === input && !input.readOnly)) event.preventDefault();
};
if (!navigator.platform.startsWith("Mac")) $("kbd").textContent = "Ctrl ↵";
input.disabled = $("#run").disabled = false;
app.load(model);
