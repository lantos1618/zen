// Browser implementations of src/browser.zh. Zen owns the opaque app state.
import { instantiate as linkProject } from "./project.js";
import { instantiate as linkApp } from "./app.js";
import { instantiate as linkEditor } from "./editor.js";

const $ = selector => document.querySelector(selector);
const input = $("#input"), canvas = $("canvas"), log = $("#log");
const dialog = $("dialog"), moduleName = $("#module");
const ctx = canvas.getContext("2d", { alpha: false });
const encoder = new TextEncoder(), decoder = new TextDecoder();
const bytes = text => encoder.encode(text), text = value => decoder.decode(value);
const examples = await fetch("/examples.json").then(response => response.json());
const projects = structuredClone(examples);
const files = (original = false) => (original ? examples : projects)[$("#example").value];
let active, worker, watchdog, nextFrame;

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
  input.value = files()[active];
  input.setSelectionRange(0, 0);
  input.scrollTop = input.scrollLeft = 0;
  repaint();
}

async function compile(id, target, emit) {
  const mode = text(target);
  for (const tab of $("#targets").children) pressed(tab, tab.dataset.mode === mode);
  $("#flag").textContent = "--emit=" + text(emit);
  try {
    const response = await fetch("/compile", {
      method: "POST", headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ files: files(), target: text(emit), opt: Number($("#opt").value) })
    });
    const { output, error, ms } = await response.json();
    app.compiled(model, id, response.ok, bytes(output ?? error), bytes(ms + " ms"));
  } catch (error) {
    app.compiled(model, id, false, bytes(error.message), bytes(""));
  }
}

function startWorker(source) {
  worker = new Worker("/runtime.js", { type: "module" });
  worker.onerror = event => app.fail(model, bytes(event.message));
  worker.onmessage = ({ data }) => app.receive(model, data.reply, data.data);
  worker.postMessage({ source }, [source.buffer]);
}

const app = linkApp({
  ...linkProject({}), ...editor,
  editor: { insert: value => document.execCommand("insertText", false, value) },
  set_layout(wide, label, href) {
    $("main").classList.toggle("wide", wide);
    icon("#expand", text(label), text(href));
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
    $("#art").hidden = !art;
    $("#generated").hidden = !code;
    $("#console").hidden = !console;
  },
  show_code(output) {
    $("#code").textContent = text(output);
    $("#code").scrollTop = $("#code").scrollLeft = 0;
  },
  compile, start_worker: startWorker,
  stop_worker() { worker?.terminate(); worker = null; },
  arm_timeout(ms) { clearTimeout(watchdog); watchdog = setTimeout(() => app.timeout(model), Number(ms)); },
  cancel_timeout: () => clearTimeout(watchdog),
  cancel_tick: () => clearTimeout(nextFrame),
  schedule_tick(ms) { nextFrame = setTimeout(() => app.tick(model), Number(ms)); },
  request_frame: frame => worker.postMessage({ frame }),
  playback: (label, href) => icon("#toggle", text(label), text(href)),
  reduced_motion: () => matchMedia("(prefers-reduced-motion: reduce)").matches,
  visible: () => !document.hidden,
  restore_files() { projects[$("#example").value] = structuredClone(files(true)); },
  file_count: () => BigInt(Object.keys(files()).length),
  file_names: original => bytes(Object.keys(files(original)).join("")),
  file_content: (original, i) => bytes(Object.values(files(original))[Number(i)]),
  current_file: () => bytes(active), show_file: showFile,
  concat: (left, right) => bytes(text(left) + text(right)),
  create_file(name, contents) { files()[text(name)] = text(contents); },
  delete_file(name) { delete files()[text(name)]; },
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
$("#snapshot").onclick = () => download($("#example").value + ".png", canvas.toDataURL());
$("#copy").onclick = async () => {
  try {
    await navigator.clipboard.writeText($("#code").textContent);
    app.copied(true);
  } catch {
    getSelection().selectAllChildren($("#code"));
    app.copied(false);
  }
};
$("#example").onchange = () => app.load(model);
$("#cancel").onclick = () => dialog.close();
$("#add").onclick = () => app.add();
$("#remove").onclick = () => app.remove();
for (const action of ["reset", "toggle", "rewind", "expand"]) $("#" + action).onclick = () => app[action](model);
$("#clear").onclick = () => log.replaceChildren();
$("#run").onclick = () => app.preview(model);
for (const tab of $("#targets").children) tab.onclick = () => app.run(model, bytes(tab.dataset.mode));
$("#opt").onchange = () => app.run(model, bytes($("#targets .active").dataset.mode));
input.oninput = () => { files()[active] = input.value; repaint(); app.edited(model); };
input.onscroll = syncScroll;
document.onselectionchange = () => editor.cursor(source, BigInt(input.selectionStart));
document.onvisibilitychange = () => app.visibility(model);
document.onkeydown = event => {
  if (!dialog.open && app.key(model, bytes(event.key), event.metaKey || event.ctrlKey,
      event.shiftKey, event.target === input)) event.preventDefault();
};
if (!navigator.platform.startsWith("Mac")) $("kbd").textContent = "Ctrl ↵";
input.disabled = $("#run").disabled = false;
app.load(model);
