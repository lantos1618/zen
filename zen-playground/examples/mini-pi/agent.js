import { record_usage } from "./usage.js";

// The page owns the connection. Only chat messages, agent names and Zen's
// instructions are part of model context. The preview worker has no network.
export const providers = {
  local: { name: "Ollama", url: "http://127.0.0.1:11434/v1/chat/completions", model: "qwen3:8b" },
  morph: { name: "Morph", url: "/examples/mini-pi/morph", model: "morph-dsv41flash-1214", key: true },
  router: { name: "OpenRouter", url: "https://openrouter.ai/api/v1/chat/completions", model: "deepseek/deepseek-v4.1-flash-1214", key: true }
};

export class AuthenticationError extends Error {}

const usageKey = "zen.mini-pi.tokens.v1";
const counters = ["total", "input", "output", "calls", "missing"];
const validCount = n => Number.isSafeInteger(n) && n >= 0;
const optionalCount = n => validCount(n) ? BigInt(n) : null;

// Store only cumulative counters. Restoring a transcript never makes a call.
export function createMeter(display) {
  let counts = { total: 0, input: 0, output: 0, calls: 0, missing: 0 };
  let persistent = true;
  function refresh() {
    if (!persistent) return;
    try {
      const saved = JSON.parse(localStorage.getItem(usageKey));
      if (saved && counters.every(k => validCount(saved[k])) && saved.calls >= counts.calls &&
          saved.missing <= saved.calls && saved.input + saved.output <= saved.total) counts = saved;
    } catch { /* Keep counting even when browser storage is unavailable. */ }
  }
  function record(usage) {
    refresh();
    const updated = record_usage(counters.map(k => BigInt(counts[k])), optionalCount(usage?.total_tokens),
      optionalCount(usage?.prompt_tokens), optionalCount(usage?.completion_tokens));
    counts = Object.fromEntries(counters.map((key, i) => [key, Number(updated[i])]));
    try { localStorage.setItem(usageKey, JSON.stringify(counts)); }
    catch { persistent = false; }
    display(counts, persistent);
  }
  refresh();
  display(counts, persistent);
  globalThis.addEventListener?.("storage", event => {
    if (event.key === usageKey) { refresh(); display(counts, persistent); }
  });
  // Serialize increments when two tabs finish a model request at once.
  const locks = globalThis.navigator?.locks;
  return usage => locks ? locks.request(usageKey, () => record(usage)) : record(usage);
}

const textField = { type: "string" };
const nameField = { name: textField };
const actions = [
  ["CreateAgent", "spawn_agent", "Create a child. Optionally send its first message and wait for a reply.",
    { ...nameField, instructions: textField, message: textField }],
  ["ReadAgent", "read_agent", "Inspect an agent's settings.", nameField],
  ["ListAgents", "list_agents", "List agents in this room.", {}],
  ["UpdateAgent", "update_agent", "Edit a child's name, instructions or grants.",
    { ...nameField, new_name: textField, instructions: textField }],
  ["DeleteAgent", "delete_agent", "Stop a child and close its mailbox.", nameField],
  ["SendMessage", "send_message", "Send a message to a peer and wait for its reply.", { ...nameField, message: textField }]
];

function toolsFor(room, actor) {
  return actions.filter(([right]) => room.can(actor, right)).map(([, name, description, fields]) => {
    const properties = { ...fields };
    if (fields.instructions && room.can(actor, "Delegate")) {
      properties.capabilities = { type: "array", items: { type: "string", enum: actor.capabilities }, uniqueItems: true };
    }
    const required = name === "send_message" ? ["name", "message"] : fields.name ? ["name"] : [];
    const parameters = { type: "object", properties, required, additionalProperties: false };
    return { type: "function", function: { name, description, parameters } };
  });
}

function argsFor(fn, tools) {
  const spec = tools.find(t => t.function.name === fn?.name)?.function.parameters;
  if (!spec) throw Error("Tool not granted to this agent.");
  const args = typeof fn.arguments === "string" ? JSON.parse(fn.arguments) : fn.arguments;
  if (!args || typeof args !== "object" || Array.isArray(args) || spec.required.some(k => !Object.hasOwn(args, k)))
    throw Error("Missing tool arguments.");
  for (const [key, value] of Object.entries(args)) {
    const field = spec.properties[key];
    if (!Object.hasOwn(spec.properties, key) || !(field.type === "array" ?
      Array.isArray(value) && value.every(v => field.items.enum.includes(v)) : typeof value === "string"))
      throw Error("Invalid tool argument: " + key);
  }
  if (args.message !== undefined && !args.message.trim()) throw Error("Empty message.");
  return args;
}

export async function complete(provider, model, key, { messages, tools }, signal, meter) {
  const route = providers[provider];
  const headers = { "Content-Type": "application/json" };
  if (route.key) {
    if (!key) throw Error("Enter a " + route.name + " API key.");
    headers.Authorization = "Bearer " + key;
  }
  const body = JSON.stringify({ model, messages, tools, stream: false, max_tokens: 4096 });
  if (new TextEncoder().encode(body).length > 512 * 1024) throw Error("Model context is too large. Reconnect to clear it.");
  const timeout = AbortSignal.timeout(90000);
  let response;
  try {
    response = await fetch(route.url, {
      method: "POST", headers, body, signal: AbortSignal.any([signal, timeout]), credentials: "omit", redirect: "error",
      referrerPolicy: "no-referrer", cache: "no-store"
    });
  } catch {
    if (timeout.aborted) throw Error("The model timed out.");
    throw Error("Cannot reach " + route.name + ". Check the connection and try again.");
  }
  if (!response.ok) {
    if (route.key && [401, 403].includes(response.status))
      throw new AuthenticationError("Check your " + route.name + " key and model permissions.");
    if (response.status === 429) throw Error("Rate limited. Check your quota and try later.");
    if (response.status === 504) throw Error("The model timed out.");
    throw Error(route.name + " request failed (HTTP " + response.status + ").");
  }
  const data = await response.json().catch(() => null);
  // Truncated answers and invalid tool calls still consume model tokens.
  await meter?.(data?.usage);
  const choice = data?.choices?.[0], reply = choice?.message;
  if (!reply || reply.role !== "assistant" || reply.refusal || !["stop", "tool_calls"].includes(choice.finish_reason))
    throw Error("The model did not return a complete reply.");
  return reply;
}

// A pending caller needs one more model response to consume its tool results.
export async function talk(connection, room, recipient, text, signal, meter) {
  let budget = 6;
  const active = new Set();
  const { provider, model, key } = connection;

  async function invoke(actor, name, args) {
    if (name === "list_agents") return JSON.stringify(room.agents.map(a => a.name));
    const child = name === "spawn_agent" ? await room.spawn(args.name, args, actor) : room.find(args.name);
    if (!child) throw Error("Unknown agent.");
    if (name === "read_agent") return JSON.stringify({
      name: child.name, instructions: child.instructions, capabilities: child.capabilities,
      status: active.has(child) ? "busy" : "idle"
    });
    if (active.has(child)) throw Error("Agent is already handling this request.");
    if (name === "delete_agent") {
      await room.remove(child, actor);
      return "Deleted " + child.name;
    }
    if (name === "update_agent") {
      await room.update(child, { ...args, name: args.new_name }, actor);
      return "Updated " + child.name;
    }
    if (args.message === undefined) return "Created " + child.name;
    if (!child.capabilities.every(right => room.can(actor, right)))
      throw Error("Cannot invoke an agent with additional capabilities.");
    return ask(child, actor, args.message);
  }

  async function ask(agent, sender, content) {
    signal.throwIfAborted();
    if (!room.canChat(agent)) throw Error("Chat requires SendMessage and Inference.");
    if (budget <= active.size) throw Error("Reached the six-call limit for this message.");
    active.add(agent);
    await room.send(sender, agent, content);
    const system = agent.instructions + "\nYour name is " + agent.name + ". Sender: " + sender.name;
    const messages = [{ role: "system", content: system }, ...agent.history, { role: "user", content }];
    while (budget >= active.size) {
      signal.throwIfAborted();
      if (!room.canChat(agent)) throw Error("Chat permissions changed.");
      budget--;
      const tools = toolsFor(room, agent);
      const reply = await complete(provider, model, key, { messages, tools }, signal, meter);
      signal.throwIfAborted();
      const calls = reply.tool_calls ?? [];
      if (!Array.isArray(calls) || calls.length > 8) throw Error("Invalid tool calls.");
      if (!calls.length) {
        if (typeof reply.content !== "string" || !reply.content.trim()) throw Error("Empty model reply.");
        await room.send(agent, sender, reply.content);
        agent.history.push({ role: "user", content }, { role: "assistant", content: reply.content });
        agent.history = agent.history.slice(-12);
        active.delete(agent);
        return reply.content;
      }
      if (budget < active.size) break;
      messages.push(reply);
      for (const { id, function: fn } of calls) {
        if (!id) throw Error("Missing tool call ID.");
        const args = argsFor(fn, tools);
        const result = await invoke(agent, fn.name, args);
        messages.push({ role: "tool", tool_call_id: id, content: result });
      }
    }
    throw Error("Reached the six-call limit for this message.");
  }

  return ask(recipient, room.user, text);
}
