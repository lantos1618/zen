// The board belongs to the user. Only Discuss can draft text in chat.
const storageKey = "zen.mini-pi.issues.v1";
const $ = selector => document.querySelector(selector);

function el(tag, style, text = "") {
  const node = document.createElement(tag);
  node.className = style;
  node.textContent = text;
  return node;
}

function load({ lanes, priorities }) {
  try {
    const issues = JSON.parse(localStorage.getItem(storageKey));
    if (Array.isArray(issues) && issues.every(({ id, title, stage, priority, assignee }, index) =>
      id === index + 1 && typeof title === "string" && title.trim() && title.length <= $("#issue-title").maxLength &&
      Number.isInteger(stage) && lanes[stage] && Number.isInteger(priority) && priorities[priority] &&
      typeof assignee === "string")) return issues;
  } catch { /* Keep the board usable without browser storage. */ }
  return [];
}

function field(name) {
  const label = el("label", "", name);
  const select = document.createElement("select");
  label.append(select);
  $("#destinations").append(label);
  return select;
}

export function createBoard(agents, discuss) {
  const dialog = $("#issue-dialog"), title = $("#issue-title"), lanes = $("#lanes");
  const status = field("Status"), priority = field("Priority"), assignee = field("Assignee");
  const draft = el("button", "discuss", "Discuss");
  $("#issue-action").after(draft);
  let ui, issues, dragging;

  function listAssignees(name) {
    assignee.replaceChildren(new Option("Unassigned", ""), ...agents().map(agent => new Option(agent)));
    assignee.value = name;
    if (assignee.selectedIndex < 0) assignee.selectedIndex = 0;
  }

  function edit(issue, stage = 0) {
    $("#issue-heading").textContent = issue ? "Edit PI-" + issue.id : "New issue";
    $("#issue-action").textContent = issue ? "Save changes" : "Create issue";
    title.value = issue?.title ?? "";
    status.selectedIndex = issue?.stage ?? stage;
    priority.selectedIndex = issue?.priority ?? 1;
    listAssignees(issue?.assignee ?? "");
    draft.hidden = !issue;
    draft.textContent = "Discuss";
    dialog.oninput = () => { draft.textContent = "Save & discuss"; };
    dialog.onsubmit = event => {
      event.preventDefault();
      if (!title.value.trim()) return title.focus();
      const id = issue?.id ?? issues.length + 1;
      const updated = { id, title: title.value.trim(), stage: status.selectedIndex,
        priority: priority.selectedIndex, assignee: assignee.value };
      issues[id - 1] = updated;
      dialog.close();
      save(updated);
      if (event.submitter === draft) discuss(updated.assignee || "Pi", "Let's discuss PI-" + id + " — " + updated.title);
    };
    dialog.showModal();
    title.focus();
  }

  function save(issue) {
    render();
    try { localStorage.setItem(storageKey, JSON.stringify(issues)); }
    catch { $("#completion").append(" · Not saved"); }
    if (issue) lanes.querySelector('[data-id="' + issue.id + '"]').scrollIntoView({ block: "nearest", inline: "nearest" });
  }

  function card(issue) {
    const button = el("button", "ticket");
    button.dataset.id = issue.id;
    const key = el("span", "ticket-key", "PI-" + issue.id);
    const meta = el("span", "meta");
    const rank = el("span", "priority priority-" + issue.priority, ui.priorities[issue.priority]);
    rank.prepend(el("i", "signal"));
    const owner = el("span", "owner", issue.assignee || "Unassigned");
    owner.title = owner.textContent;
    meta.append(rank, owner);
    button.append(key, el("span", "ticket-title", issue.title), meta);
    button.onclick = () => edit(issue);
    button.draggable = true;
    button.ondragstart = event => {
      dragging = issue;
      event.dataTransfer.effectAllowed = "move";
      event.dataTransfer.setData("text/plain", key.textContent);
    };
    button.ondragend = () => {
      dragging = null;
      lanes.querySelector(".drop")?.classList.remove("drop");
    };
    return button;
  }

  function lane(label, index) {
    const column = el("section", "lane stage-" + index);
    const heading = el("h3", "", label);
    const items = issues.filter(issue => issue.stage === index);
    heading.prepend(el("span", "marker"));
    heading.append(el("span", "count", items.length));
    const add = el("button", "add-issue", "+ Add issue");
    add.setAttribute("aria-label", "Add issue in " + label);
    add.onclick = () => edit(null, index);
    column.append(heading, ...items.map(card), add);
    column.ondragover = event => {
      if (!dragging || dragging.stage === index) return;
      event.preventDefault();
      column.classList.add("drop");
    };
    column.ondragleave = event => {
      if (!column.contains(event.relatedTarget)) column.classList.remove("drop");
    };
    column.ondrop = event => {
      event.preventDefault();
      if (!dragging || dragging.stage === index) return;
      dragging.stage = index;
      save(dragging);
      dragging = null;
    };
    return column;
  }

  function render() {
    lanes.replaceChildren(...ui.lanes.map(lane));
    const done = issues.filter(issue => issue.stage === ui.lanes.length - 1).length;
    const progress = $(".sprint progress");
    progress.max = issues.length || 1;
    progress.value = done;
    $("#completion").textContent = issues.length ? done + " of " + issues.length + " done" : "0 issues";
  }

  $("#new-issue").onclick = () => edit();
  $("#dismiss").onclick = () => dialog.close();
  return {
    start(labels) {
      ui = labels;
      issues ??= load(ui);
      status.replaceChildren(...ui.lanes.map(name => new Option(name)));
      priority.replaceChildren(...ui.priorities.map(name => new Option(name)));
      render();
    },
    reassign({ before, after }) {
      // The model can rename or delete an agent while a ticket is being edited.
      if (dialog.open) listAssignees(assignee.value === before ? after : assignee.value);
      const affected = issues.filter(issue => issue.assignee === before);
      for (const issue of affected) issue.assignee = after;
      if (affected.length) save();
    },
    stop() { dragging = null; dialog.close(); }
  };
}
