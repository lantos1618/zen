// The worker handles envelopes and one FIFO mailbox per actor. Message text,
// custom instructions, model requests and credentials stay on the page.
const decode = new TextDecoder(), encode = new TextEncoder();

export function bindings(mount, mailbox) {
  // The host gets named fields. Zen exports accept records in declaration order.
  const start = pi => mount((program, reply) => openRoom(Object.values(pi), program, reply, mailbox));
  return { room: { start } };
}

function openRoom(pi, program, reply, mailbox) {
  if (!pi || !program.agent_spawn || !program.agent_update || !program.agent_receive)
    throw Error("Mini Pi needs the Agent example. Download any edits before using Reset to load it.");
  const inboxes = new Map();
  const error = message => reply({ error: message });

  function attach(agent, parent) {
    const inbox = mailbox(mail => program.agent_receive(agent, mail));
    inboxes.set(agent[0], { agent, parent, ...inbox });
  }

  if (pi[0] !== 1n) throw Error("Unexpected Pi address.");
  attach(pi, 0n);
  reply({
    grants: pi[1], defaults: program.worker_grants(),
    instructions: decode.decode(program.instructions(pi[0])),
    defaultInstructions: decode.decode(program.instructions(2n)),
    ui: {
      title: decode.decode(program.title()), hint: decode.decode(program.hint()),
      spawn: decode.decode(program.spawn_label()),
      lanes: [0n, 1n, 2n, 3n].map(i => decode.decode(program.lane(i))),
      priorities: [0n, 1n, 2n].map(i => decode.decode(program.priority(i)))
    }
  });

  return ({ action, from, to, name, grants, message }) => {
    const sender = inboxes.get(BigInt(from))?.agent, target = BigInt(to);
    const inbox = inboxes.get(target);
    if (from && !sender) return error("Unknown sender.");
    if (action === "spawn") {
      if (!sender || inbox) return error("Invalid actor address.");
      const child = program.agent_spawn(sender, target, encode.encode(name), grants);
      if (child[0] !== target || child[1] !== grants) return error("Spawn rejected by Zen.");
      attach(child, sender[0]);
      return reply({ id: to, grants });
    }
    if (to && !inbox) return error("Unknown recipient.");
    if (action === "send") {
      const sequence = BigInt(message);
      const mail = sender ? program.agent_send(sender, target, sequence) : program.submit(target, sequence);
      if (mail[0] !== BigInt(from) || mail[1] !== target || mail[2] !== sequence)
        return error("Invalid message envelope.");
      if (!to) return reply({ delivered: message });
      return inbox.send(mail).then(() => reply({ delivered: message }), cause => error(cause.message));
    }
    if (!sender || !inbox || !program.can_manage(sender[0], inbox.parent))
      return error("Cannot manage this agent.");
    if (action === "update" && program.valid_name(encode.encode(name)) &&
        program.agent_update(inbox.agent, sender, grants) && inbox.agent[1] === grants)
      return reply({ id: to, grants });
    if (action === "delete" && program.can_remove(sender[1])) {
      inbox.close();
      inboxes.delete(target);
      return reply({ id: to });
    }
    error("Operation rejected by Zen.");
  };
}
