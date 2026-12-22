# Mini Pi

Open [Mini Pi](http://127.0.0.1:7331/examples/mini-pi) in the [Zen Playground](../../README.md). A fresh room has only Pi, an empty conversation and an empty board. Choose **Skip for now** to use the editor, agent settings and board offline.

## Agents and permissions

Choose **Spawn agent** to set a name, instructions and grants. Select an agent and open **Settings** to inspect it, change its grants, rename it or delete it. Pi is read-only. Renaming updates board assignments. Deleting closes the mailbox and unassigns issues. Historical messages keep the original names.

| Grant | Effect |
| --- | --- |
| `CreateAgent` | Create a child with `spawn_agent`. The optional first message starts a conversation. |
| `ReadAgent` | Inspect settings and status with `read_agent`. |
| `ListAgents` | See the roster with `list_agents`. |
| `UpdateAgent` | Rename, change instructions or adjust permissions with `update_agent`. |
| `DeleteAgent` | Close a child's mailbox with `delete_agent`. |
| `SendMessage` | Send mail and call `send_message`. Receiving is intrinsic to the actor. |
| `Delegate` | Pass along permissions the parent holds. |
| `Inference` | Request a model response. Chat also requires `SendMessage`. |

Pi starts with all eight grants. A new child defaults to `SendMessage` and `Inference`. A parent manages its own children and Pi can manage the whole room. Revoke dependent grants or remove children before taking those permissions away from their parent. A model cannot use a peer with broader permissions or invoke an agent already handling its request.

## Connect a model

Choose the provider and enter a fresh API key in the password field. The page holds it in memory until you disconnect or reload. **Connect** configures the tab. The first message makes the first model request. A turn can use up to six requests, including replies from spawned agents. Cloud providers may charge for each one.

| Connection | Default model | Request path |
| --- | --- | --- |
| Morph | `morph-dsv41flash-1214` | The page sends the authorization header and JSON to the local Zen server. It forwards them over HTTPS to the fixed Morph chat completions endpoint. |
| OpenRouter | `deepseek/deepseek-v4.1-flash-1214` | The page connects directly to OpenRouter. |
| Ollama | `qwen3:8b` | The page connects to an installed model at `127.0.0.1:11434`. No key is required. |

The two cloud defaults pin DeepSeek V4.1 Flash 1214. Other models must support tool calls. See [Morph's model directory](https://docs.morphllm.com/sdk/components/fast-models) and [OpenRouter's model page](https://openrouter.ai/deepseek/deepseek-v4.1-flash-1214). There is no automatic provider fallback.

Messages can include agent names, your chat text, the selected agent's recent conversation, agent settings retrieved by tools, system instructions from the running Zen program and replies from its peers. Enter secrets only in the key field. Keep them out of source files, tickets and chat.

## Chat and board

You can also use **Spawn agent**, then select a name above the conversation to message that agent directly. Each child has a separate conversation and can reply to its sender. Up to eight agents can share a room. Agents have no access to project files, commands or board controls.

Use **New issue** or **Add issue** to create a ticket. Drag a card between lanes or open it to change the title, status, priority or assignee. **Discuss** drafts a message addressed to the assignee, or to Pi for an unassigned issue. Review it before sending.

Source drafts, issues, agent settings and the last 100 chat messages stay in browser storage for this address and port. Reloading restores the visible conversation and asks for a connection again. Connecting starts fresh model context. The app never replays stored messages to a provider.

Expand **Total tokens** above the message box for input and output counts. The total covers Pi and every spawned agent across providers, including follow-up requests after tool calls. It accumulates locally at this address and port from the first tracked response and survives reloads and source resets. Earlier conversations cannot be counted retroactively.

[usage.z](usage.z) prefers the provider's total and falls back to the sum of prompt and completion tokens. It counts cached input once. A ≥ sign marks a partial total when a response lacks usage. Requests that fail before returning a successful response are outside this count. Only numeric counters are saved for usage tracking.

## Try the Zen code

Choose **Show code** to edit the example.

[build.z](build.z) imports the board and chat controls from [index.z](index.z) and emits `index.html`. The playground loads that fragment in the page and runs the editable code in a worker.

| Editable file | Responsibility |
| --- | --- |
| [main.z](main.z) | `main() void` registers Pi through `room.start`. `Agent` owns spawn and update. `Agent.impl(ActorTrait, …)` defines send and receive. |
| [agent.z](agent.z) | Grants, delegation checks, instructions, name validation and room limits. |
| [ui.z](ui.z) | Labels for the chat controls, board lanes and priorities. |

[std/actor.zh](../../../std/actor.zh) defines the portable `ActorTrait<T>` and `Mail` record. The server uses the native `Actor` with its own mailbox. In the browser, each agent has a FIFO mailbox inside a worker. Only the page has access to the model connection. The worker cannot make network requests.

The [integration suite](../../check) exercises delivery with the compiled actor and no live model connection.

`send` creates a message envelope. The [browser mailbox](../../mailbox.js) resolves the delivery promise when the recipient accepts it. Only `receive` changes the recipient's state. It rejects a wrong address, a self-send or a repeated or older message ID.

[worker.js](worker.js) delivers envelopes. [preview.js](preview.js) and [board.js](board.js) bind the room to the DOM and local storage. [agent.js](agent.js) handles provider requests and dispatches authorized tools. The page also runs a trusted copy of the bundled [agent.z](agent.z) policy. Source edits can further limit permissions.

The [Morph relay](../../server/morph.z) at `/examples/mini-pi/morph` requires a matching browser origin and a single bearer token. Zen opens and closes the libcurl session, builds the authorization header and owns the response buffer. [https.c](../../server/https.c) handles TLS startup, single-transfer admission, variadic options and the streaming callback. The relay accepts one transfer at a time, with a 512 KiB request, 1 MiB reply and 80-second timeout. It does not follow redirects or write credentials to files.
