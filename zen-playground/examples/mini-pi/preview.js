import { AuthenticationError, createMeter, providers, talk } from "./agent.js";
import * as policy from "./policy.js";
import { createBoard } from "./board.js";

const $ = selector => document.querySelector(selector);
const storageKey = "zen.mini-pi.chat.v1";
const secret = /\bsk-[\w-]{16,}/;
const clean = s => typeof s === "string" && s.trim() && !secret.test(s);
const normalize = name => name.toLowerCase();

// The page compiles its authority checks from the bundled agent.z. Editing
// the preview cannot add a tool or grant access to a provider credential.
const bits = new Map(), encoder = new TextEncoder(), decoder = new TextDecoder();
const available = policy.orchestrator_grants();
for (let bit = 1n; bit <= available; bit <<= 1n) {
  const name = decoder.decode(policy.capability_name(bit));
  if (name) bits.set(name, bit);
}
const names = mask => [...bits].filter(([, bit]) => policy.has(mask, bit)).map(([name]) => name);
function maskOf(grants) {
  if (!Array.isArray(grants) || grants.some(name => !bits.has(name))) throw Error("Unknown capability.");
  return grants.reduce((mask, name) => mask | bits.get(name), 0n);
}

export function createRoom(initial, exchange, publish) {
  const { grants, defaults, defaultInstructions } = initial;
  if (typeof grants !== "bigint" || typeof defaults !== "bigint" ||
      !policy.has(available, grants) || !policy.has(grants, defaults)) throw Error("Invalid agent grants.");
  const user = { id: 0, name: "You" };
  const pi = { id: 1, name: "Pi", instructions: initial.instructions, history: [], grants, capabilities: names(grants) };
  const agents = [pi], log = [];
  let sequence = 0;
  const find = name => agents.find(a => normalize(a.name) === normalize(name));
  const can = (actor, right) => agents.includes(actor) && policy.has(actor.grants, bits.get(right));
  const canChat = actor => can(actor, "Inference") && can(actor, "SendMessage");
  function requireRight(actor, right) {
    if (!can(actor, right)) throw Error("Missing capability: " + right);
  }

  function settingsFor(name, instructions, capabilities, current) {
    if (typeof name !== "string" || secret.test(name) || !policy.valid_name(encoder.encode(name)))
      throw Error("Invalid agent name.");
    const taken = find(name);
    if ((taken && taken !== current) || normalize(name) === "you") throw Error("That name is taken.");
    if (typeof instructions !== "string" || secret.test(instructions) || instructions.length > 1500)
      throw Error("Use up to 1500 characters without credentials.");
    const custom = instructions.trim(), grants = maskOf(capabilities);
    return { name, grants, capabilities: names(grants), custom, instructions: custom || defaultInstructions };
  }

  async function spawn(name, options = {}, parent = pi) {
    requireRight(parent, "CreateAgent");
    const { instructions = "", capabilities = can(parent, "Delegate") ? names(defaults) : [] } = options;
    const config = settingsFor(name, instructions, capabilities);
    let id = 2;
    while (agents.some(a => a.id === id)) id++;
    if (!policy.can_spawn(parent.grants, BigInt(id), encoder.encode(name), config.grants))
      throw Error("Room full or parent cannot delegate these capabilities.");
    const reply = await exchange({ action: "spawn", from: parent.id, to: id, name, grants: config.grants });
    if (reply.id !== id || reply.grants !== config.grants) throw Error("Invalid actor response.");
    const agent = { ...config, id, parent, history: [] };
    agents.push(agent);
    publish();
    return agent;
  }

  function manage(actor, agent, right) {
    requireRight(actor, right);
    if (!agents.includes(agent) || agent === pi || !policy.can_manage(BigInt(actor.id), BigInt(agent.parent.id)))
      throw Error("Choose a child agent you manage.");
  }
  async function update(agent, changes, actor = pi) {
    manage(actor, agent, "UpdateAgent");
    const {name = agent.name, instructions = agent.custom, capabilities = agent.capabilities} = changes;
    const config = settingsFor(name, instructions, capabilities, agent);
    if (!policy.can_update(actor.grants, agent.grants, config.grants) ||
        !policy.can_delegate(agent.parent.grants, config.grants))
      throw Error("Cannot delegate these capabilities.");
    if (agents.some(a => a.parent === agent && !policy.can_spawn(config.grants, BigInt(a.id), encoder.encode(a.name), a.grants)))
      throw Error("Remove dependent child grants first.");
    const reply = await exchange({ action: "update", from: actor.id, to: agent.id, name, grants: config.grants });
    if (reply.id !== agent.id || reply.grants !== config.grants) throw Error("Update rejected.");
    const before = agent.name;
    Object.assign(agent, config, { history: [] });
    publish(before === name ? undefined : { before, after: name });
    return agent;
  }
  async function remove(agent, actor = pi) {
    manage(actor, agent, "DeleteAgent");
    if (agents.some(a => a.parent === agent)) throw Error("Remove child agents first.");
    const reply = await exchange({ action: "delete", from: actor.id, to: agent.id });
    if (reply.id !== agent.id) throw Error("Delete rejected.");
    agents.splice(agents.indexOf(agent), 1);
    agent.history = [];
    publish({ before: agent.name, after: "" });
  }
  async function send(sender, recipient, text) {
    if (sender !== user) requireRight(sender, "SendMessage");
    if (recipient !== user && !agents.includes(recipient)) throw Error("Unknown recipient.");
    if (!clean(text)) throw Error("Enter a message. Put API keys in Model settings only.");
    const message = ++sequence;
    const { delivered } = await exchange({ action: "send", from: sender.id, to: recipient.id, message });
    if (delivered !== message) throw Error("Message delivery failed.");
    log.push({ from: sender.name, to: recipient.name, text });
    if (log.length > 100) log.shift();
    publish();
  }
  return { user, pi, agents, find, log, spawn, send, update, remove, can, canChat,
    defaults: names(defaults), defaultInstructions };
}

export function save(room) {
  const agents = room.agents.slice(1).map(({name, parent, custom, capabilities}) =>
    ({ name, parent: parent.name, instructions: custom, capabilities }));
  try { localStorage.setItem(storageKey, JSON.stringify({ agents, log: room.log })); }
  catch { $("#local-save").textContent = "Storage full"; }
}

export async function restore(room, signal) {
  let saved;
  try { saved = JSON.parse(localStorage.getItem(storageKey)); } catch { return; }
  if (!Array.isArray(saved?.log)) return;
  // A name-only room from an earlier version had no management grants.
  const children = Array.isArray(saved.agents) ? saved.agents :
    Array.isArray(saved.names) ? saved.names.map(name => ({ name, parent: room.pi.name, capabilities: room.defaults })) : [];
  for (const child of children.slice(0, 7)) {
    if (signal?.aborted) return;
    if (typeof child?.parent !== "string" || !Array.isArray(child.capabilities)) continue;
    const parent = room.find(child.parent);
    if (!parent) continue;
    try { await room.spawn(child.name, child, parent); }
    catch { /* A changed policy can reject a saved agent. Keep the transcript. */ }
  }
  for (const row of saved.log.slice(-100)) {
    if (clean(row?.text) && clean(row.from) && clean(row.to)) room.log.push(row);
  }
}

function settings(onChange) {
  const dialog = $("#connection"), key = $("#api-key"), provider = $("#provider"), model = $("#model");
  const button = $("#connect");
  let connected = false;
  function mode() {
    const route = providers[provider.value];
    key.value = "";
    key.disabled = $("#key-row").hidden = !route.key;
    $("#key-label").textContent = route.name + " API key";
    model.value = route.model;
    model.oninput = () => {
      $("#model-label").textContent = route.key && model.value === route.model ? "Model · DeepSeek V4.1 Flash 1214" : "Model";
    };
    model.oninput();
    $("#provider-note").textContent = route.key ?
      "The key stays in this tab until you disconnect or reload. Sending a message shares chat context with " +
      route.name + (provider.value === "morph" ? " via the local Zen server" : "") +
      ". Up to six paid requests per message." :
      "Use an installed tool-capable model on this computer at 127.0.0.1:11434.";
  }
  function open(error = "") {
    if (error) set(null);
    $("#connection-error").textContent = error;
    $("#disconnect").hidden = !connected;
    $("#later").textContent = connected ? "Cancel" : "Skip for now";
    dialog.showModal();
    (key.disabled ? model : key).focus();
  }
  function set(connection) {
    connected = !!connection;
    button.querySelector("span").textContent = connected ? providers[connection.provider].name : "Connect model";
    button.classList.toggle("connected", connected);
    onChange(connection);
    dialog.close();
  }
  button.onclick = () => open();
  provider.onchange = mode;
  $("#later").onclick = () => dialog.close();
  $("#disconnect").onclick = () => set(null);
  dialog.onclose = () => { key.value = ""; };
  dialog.onsubmit = event => {
    event.preventDefault();
    if (!clean(model.value)) return model.focus();
    if (!key.disabled && !key.value.trim()) return key.focus();
    const token = key.disabled ? "" : key.value.trim();
    key.value = "";
    set({ provider: provider.value, model: model.value.trim(), key: token });
  };
  mode();
  return open;
}

function element(tag, value, style) {
  const el = document.createElement(tag);
  el.textContent = value;
  el.className = style;
  return el;
}

function showUsage({ total, input, output, calls, missing }, saved) {
  const format = n => n.toLocaleString();
  const noReports = missing && missing === calls;
  $("#token-total").textContent = noReports ? "Unavailable" : (missing ? "≥ " : "") + format(total);
  $("#token-calls").textContent = format(calls) + (calls === 1 ? " call" : " calls");
  const other = total - input - output;
  $("#token-split").textContent = noReports ? "" :
    format(input) + " input · " + format(output) + " output" + (other ? " · " + format(other) + " without breakdown" : "");
  $("#token-note").textContent = [
    missing ? "Usage unavailable for " + format(missing) + (missing === 1 ? " call." : " calls.") : "",
    saved ? "" : "New usage is only available in this tab."
  ].filter(Boolean).join(" ");
}

export async function mount(container, dispatch) {
  const response = await fetch(new URL("./index.html", import.meta.url));
  if (!response.ok) throw Error("Unable to load Mini Pi.");
  container.innerHTML = await response.text();
  $("#example-actions").append($("#connect"));
  const meter = createMeter(showUsage);
  const input = $("#command"), composer = $("#composer"), status = $("#chat-status");
  const editor = $("#new-agent"), conversation = $("#conversation");
  let connection, room, selected, ui, pending, current, restoring, prompted;
  const connect = settings(next => {
    connection = next;
    if (room) for (const agent of room.agents) agent.history = [];
    status.textContent = "";
  });
  const board = createBoard(() => room.agents.map(a => a.name), (name, text) => {
    select(room.find(name) ?? room.pi);
    input.value = text;
    input.focus();
  });

  function select(agent) {
    if (!current && selected !== agent) status.textContent = "";
    selected = agent;
    input.placeholder = ui.hint + " " + agent.name;
    $("#agent-settings").title = "Settings for " + agent.name;
    $("#agents").replaceChildren(...room.agents.map(a => {
      const button = element("button", "", "recipient");
      button.append(element("span", a.name, ""));
      button.title = a.name;
      button.classList.toggle("restricted", !room.canChat(a));
      button.setAttribute("aria-pressed", a === agent);
      button.onclick = () => { select(a); input.focus(); };
      return button;
    }));
    $('#agents [aria-pressed="true"]').scrollIntoView({ block: "nearest", inline: "nearest" });
  }

  function render() {
    if (restoring) return;
    select(room.agents.includes(selected) ? selected : room.pi);
    conversation.replaceChildren(...room.log.map(({ from, to, text }) => {
      const row = element("div", "", "entry" + (from === "You" ? " outgoing" : ""));
      row.append(element("strong", from + " → " + to, "sender"), element("div", text, "message"));
      return row;
    }));
    conversation.scrollTop = conversation.scrollHeight;
  }

  function exchange(command) {
    return new Promise((resolve, reject) => {
      if (pending) return reject(Error("A delivery is in progress."));
      pending = { resolve, reject };
      dispatch(command);
    });
  }

  function busy(active) {
    $("#spawn").disabled = active;
    $("#agent-settings").disabled = active;
    editor.querySelector("form").inert = active;
    $("#connect").disabled = active;
    composer.querySelector("button").disabled = active;
  }

  async function run(action, errors = status) {
    if (current) return;
    const job = current = new AbortController();
    busy(true);
    status.textContent = "";
    try {
      await action(job.signal);
      if (!job.signal.aborted) status.textContent = "";
    } catch (error) {
      if (job.signal.aborted) return;
      errors.textContent = error.message;
      if (error instanceof AuthenticationError) connect(error.message);
    } finally {
      if (current === job) { busy(false); current = null; }
    }
  }

  function receive(data) {
    if (!data.ui) {
      const waiting = pending;
      pending = null;
      if (data.error) waiting?.reject(Error(data.error));
      else waiting?.resolve(data);
      return;
    }
    ui = data.ui;
    $("#chat-title").textContent = ui.title;
    $("#spawn span").textContent = ui.spawn;
    room = createRoom(data, exchange, change => {
      if (restoring) return;
      save(room);
      if (change) board.reassign(change);
      render();
    });
    selected = room.pi;
    run(async signal => {
      restoring = true;
      try { await restore(room, signal); }
      finally {
        if (!signal.aborted) {
          restoring = false;
          render();
          board.start(ui);
          if (!prompted && !connection) { prompted = true; connect(); }
        }
      }
    });
  }

  function editAgent(agent) {
    if (current) return;
    const pi = agent === room.pi, parent = agent?.parent ?? room.pi;
    const name = $("#agent-name"), instructions = $("#agent-instructions"), error = $("#agent-error");
    const grants = agent?.capabilities ?? room.defaults;
    $("#spawn-title").textContent = pi ? "Pi settings · Read only" : agent ? "Agent settings" : ui.spawn;
    name.value = agent?.name ?? "";
    instructions.value = pi ? agent.instructions : agent?.custom ?? "";
    instructions.placeholder = room.defaultInstructions;
    name.readOnly = instructions.readOnly = pi;
    $("#name-note").hidden = $("#instructions-note").hidden = pi;
    $("#agent-permissions").replaceChildren(...room.pi.capabilities.map(capability => {
      const label = element("label", capability, "");
      const check = document.createElement("input");
      check.type = "checkbox";
      check.name = "capabilities";
      check.value = capability;
      check.checked = grants.includes(capability);
      check.disabled = pi || !parent.capabilities.includes("Delegate") || !parent.capabilities.includes(capability);
      label.prepend(check);
      return label;
    }));
    $("#grant-note").textContent = parent === room.pi ? "" : parent.capabilities.includes("Delegate") ?
      "Only " + parent.name + "’s permissions are available." : parent.name + " needs Delegate to grant permissions.";
    $("#delete-agent").hidden = !agent || pi;
    $("#cancel-spawn").textContent = pi ? "Close" : "Cancel";
    $("#save-agent").hidden = pi;
    $("#save-agent").textContent = agent ? "Save changes" : "Spawn";
    error.textContent = "";

    function change(action) {
      error.textContent = "";
      run(async signal => {
        const created = await action();
        if (signal.aborted) return;
        if (!agent) select(created);
        editor.close();
        input.focus();
      }, error);
    }
    $("#delete-agent").onclick = () => {
      if (!agent || pi || current) return;
      if (confirm("Delete " + agent.name + "? Its issues will become unassigned.")) change(() => room.remove(agent));
    };
    editor.onsubmit = event => {
      event.preventDefault();
      if (pi || current) return;
      const next = name.value.trim(), text = instructions.value.trim();
      if (connection?.key && (next.includes(connection.key) || text.includes(connection.key))) {
        error.textContent = "Put API keys in Model settings only.";
        return;
      }
      const capabilities = new FormData(event.target).getAll("capabilities");
      const options = { instructions: text, capabilities };
      change(() => agent ? room.update(agent, { name: next, ...options }) : room.spawn(next, options));
    };
    editor.showModal();
  }
  $("#spawn").onclick = () => editAgent();
  $("#agent-settings").onclick = () => editAgent(selected);
  $("#cancel-spawn").onclick = () => editor.close();
  editor.oncancel = event => { if (current) event.preventDefault(); };
  composer.onsubmit = event => {
    event.preventDefault();
    if (current || !input.value.trim()) return;
    if (!room.canChat(selected)) {
      status.textContent = "Enable SendMessage and Inference in " + selected.name + "’s settings to chat.";
      return;
    }
    if (!connection) return connect();
    const text = input.value.trim();
    if (!clean(text) || (connection.key && text.includes(connection.key))) {
      status.textContent = "Put API keys in Model settings only.";
      return;
    }
    const recipient = selected;
    input.value = "";
    run(async signal => {
      status.textContent = "Waiting for " + recipient.name + "…";
      await talk(connection, room, recipient, text, signal, meter);
    });
  };
  input.onkeydown = event => {
    if (event.key !== "Enter" || event.shiftKey || event.isComposing) return;
    event.preventDefault();
    composer.requestSubmit();
  };
  return { receive, stop() {
    current?.abort();
    current = null;
    pending?.reject(Error("Chat stopped."));
    pending = null;
    busy(false);
    board.stop();
    editor.close();
    $("#connection").close();
  } };
}
