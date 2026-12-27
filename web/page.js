// SPDX-License-Identifier: MIT
// The page itself. What can be worked out without it is in panel.js.
"use strict";

const $ = (id) => document.getElementById(id);
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const updateMs = 500;

let key = sessionStorage.getItem("key") ?? "";
let knownPassword = ""; // only until the standard password has been changed
let state = null;
let tab = "status";

// ---- Talking to the panel, which handles one request at a time ----

class LoggedOut extends Error {}

async function send(path, body, timeoutMs) {
  for (let tries = 0; ; ++tries) {
    const answer = await fetch(path, { method: "POST", body, headers: key ? { "X-Key": key } : {}, cache: "no-store", signal: AbortSignal.timeout(timeoutMs) });
    const text = await answer.text();
    if (answer.ok) {
      return text;
    }
    if (answer.status === 401) {
      showLogin();
      throw new LoggedOut("Log in again");
    }
    // 409: still busy with another page's request.
    if (answer.status !== 409 || tries >= 20) {
      throw new Error(text || "The panel answered with error " + answer.status);
    }
    await sleep(50);
  }
}

let last = Promise.resolve();
function ask(path, body = "", timeoutMs = 20000) {
  const answer = last.then(() => send(path, body, timeoutMs));
  last = answer.catch(() => {});
  return answer;
}

const run = (command) => ask("/run", command);

function explain(error) {
  if (error instanceof LoggedOut) {
    return "";
  }
  return error instanceof TypeError || error.name === "TimeoutError" ? "The panel doesn't answer. Is this device still on its Wi-Fi?" : error.message.trim();
}

const showProblem = (text) => { $("problem").textContent = text; };

// Runs something that a button started, with the button off meanwhile.
async function during(button, task) {
  button.disabled = true;
  showProblem("");
  try {
    await task();
  } catch (error) {
    showProblem(explain(error));
  } finally {
    button.disabled = false;
    showState();
  }
}
const onClick = (id, task) => $(id).addEventListener("click", () => during($(id), task));

// The form's own button is the one that isn't type=button.
const onSubmit = (id, task) => $(id).addEventListener("submit", (event) => {
  event.preventDefault();
  during($(id).querySelector("button:not([type=button])"), task);
});

function element(tag, properties = {}, ...children) {
  const node = Object.assign(document.createElement(tag), properties);
  node.append(...children);
  return node;
}

function confirmDialog(title, okText, ...content) {
  $("dialog-title").textContent = title;
  $("dialog-ok").textContent = okText;
  $("dialog-body").replaceChildren(...content);
  $("dialog").showModal();
  return new Promise((resolve) => {
    $("dialog-ok").onclick = () => $("dialog").close("ok");
    $("dialog-cancel").onclick = () => $("dialog").close("");
    $("dialog").onclose = () => {
      resolve($("dialog").returnValue === "ok");
      $("dialog").returnValue = "";
    };
  });
}

function download(name, text, type) {
  const link = element("a", { href: URL.createObjectURL(new Blob([text], { type })), download: name });
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}

const today = () => new Date().toISOString().slice(0, 10);

// ---- Logging in ----

function show(id) {
  for (const part of ["login", "first", "app"]) {
    $(part).hidden = part !== id;
  }
}

function showLogin() {
  key = "";
  state = null;
  sessionStorage.removeItem("key");
  show("login");
}

function keepKey(newKey) {
  key = newKey;
  sessionStorage.setItem("key", key);
}

async function start() {
  await update();
  if (state.newPassword && knownPassword) {
    show("first");
    return;
  }
  show("app");
  openTab(tab);
}

$("login").addEventListener("submit", async (event) => {
  event.preventDefault();
  $("login-problem").textContent = "";
  try {
    knownPassword = $("login-password").value;
    keepKey(await ask("/login", knownPassword));
    $("login-password").value = "";
    await start();
  } catch (error) {
    $("login-problem").textContent = explain(error);
  }
});

async function changePassword(old, next, again) {
  if (next !== again) {
    throw new Error("The two new passwords differ");
  }
  keepKey(await ask("/password", old + "\n" + next));
  knownPassword = "";
}

$("first").addEventListener("submit", async (event) => {
  event.preventDefault();
  $("first-problem").textContent = "";
  try {
    await changePassword(knownPassword, $("first-password").value, $("first-again").value);
    await start();
  } catch (error) {
    $("first-problem").textContent = explain(error);
  }
});
$("first-later").addEventListener("click", () => {
  knownPassword = "";
  show("app");
  openTab(tab);
});

// ---- What the panel is doing ----

async function update() {
  state = JSON.parse(await ask("/state", "", 5000));
  showState();
}

const isInUse = () => ["running", "jogging", "stopping", "holding", "raw"].includes(state?.state);
const isSaving = () => state?.pending === true && state.state !== "syncfailed";

function showState() {
  if (!state) {
    return;
  }
  $("state-name").textContent = describeState(state);
  $("state-speed").textContent = state.connected ? state.speed + " rpm" : "";
  $("state-mode").textContent = state.manual ? "Manual mode at the USB console" : state.newPassword ? "Only looking: change the standard password in Settings" : "";

  $("speed").textContent = state.connected ? state.speed : "\u2013";
  $("selected").textContent = (state.state === "jogging" ? "Jog at " + state.jog + "% of " : "Selected: " + state.percent + "%, ") + state.selected + " rpm";

  const gear = gears?.list[state.gear];
  $("gear-row").hidden = !gear;
  $("gear").textContent = gear ? "Gear: " + gear.name : "";
  $("gear-previous").disabled = $("gear-next").disabled = state.newPassword;
  if (state.newPassword) {
    $("gear-save").disabled = true;
  }
  $("restart-drive").hidden = !state.restart || state.pending;
  $("restart-drive-done").disabled = state.newPassword;
  for (const button of $("unfinished").querySelectorAll("button")) {
    button.disabled = state.newPassword;
  }
  $("version").textContent = "Now: " + state.version + ". Longest pass of the control loop: " + state.longestPassMs + " ms";
  showChanges();
}

// ---- New parameters that the drive doesn't have, or doesn't use yet ----

const parameterName = (id) => nameOf(id) + " " + (parameters.find((p) => p.id === id)?.name ?? "");

async function showUnfinished() {
  const isUnfinished = state.pending && state.state === "syncfailed";
  if (isUnfinished && $("unfinished").hidden) {
    const rows = parseChanges(await run("changes"));
    $("unfinished-list").replaceChildren(...rows.map((row) => element("tr", { className: row.config === row.drive ? "" : "different" },
      element("td", { textContent: parameterName(row.id) }), element("td", { textContent: row.config }), element("td", { textContent: row.drive ?? "?" }))));
  }
  $("unfinished").hidden = !isUnfinished;
}

// The panel goes on by itself, also without this page.
async function waitUntilSaved() {
  do {
    await sleep(updateMs);
    await update();
  } while (isSaving());
  await showUnfinished();
}

for (const way of ["retry", "undo", "keep"]) {
  onClick("unfinished-" + way, async () => {
    await run(way);
    $("unfinished").hidden = true;
    await waitUntilSaved();
    edits.clear();
    await readValues();
  });
}
onClick("restart-drive-done", async () => {
  if (await confirmDialog("Has the drive been off and on?", "Yes", element("p", { textContent: "If not, the motor may run with only some of the new parameters." }))) {
    await run("restarted");
    await update();
  }
});

// ---- Status ----

async function changeGear(step) {
  await loadGears();
  if (gears.list.length > 0) {
    gears.selected = (gears.selected + step + gears.list.length) % gears.list.length;
    await ask("/gears", formatGears(gears));
    await update();
  }
}
onClick("gear-next", () => changeGear(1));
onClick("gear-previous", () => changeGear(-1));

// ---- Parameters ----

let values = null; // as read from the drive
let edits = new Map(); // text by number; only what differs from the drive

async function readValues() {
  $("parameters-note").textContent = "Reading...";
  try {
    values = parseParameters(await run("params"));
    $("parameters-note").textContent = values.size + " parameters read. Changes only reach the drive when you save them.";
  } catch (error) {
    $("parameters-note").textContent = "";
    throw error;
  }
  showParameters();
}

const isLocked = (p) => p.fixed || p.controlled || state?.newPassword || !values?.has(p.id) || (p.required !== undefined && values.get(p.id) === p.required);

function setEdit(p, text) {
  if (text.trim() === String(values.get(p.id))) {
    edits.delete(p.id);
  } else {
    edits.set(p.id, text.trim());
  }
}

function makeInput(p, text) {
  const isList = p.values && Object.keys(p.values).length === p.max - p.min + 1;
  const attributes = { id: "p" + p.id, disabled: isLocked(p), title: p.name };
  if (!isList) {
    return element("input", { ...attributes, type: "text", inputMode: p.min < 0 ? "text" : "numeric", value: text, autocomplete: "off" });
  }
  const select = element("select", attributes, ...Object.entries(p.values).map(([value, name]) => element("option", { value, textContent: value + ": " + name })));
  if (!(text in p.values)) {
    select.prepend(element("option", { value: text, textContent: text }));
  }
  select.value = text;
  return select;
}

function makeParameter(p) {
  const card = element("div", { className: "parameter" });
  const input = makeInput(p, edits.get(p.id) ?? String(values.get(p.id) ?? ""));
  const was = element("p", { className: "was" });
  const undo = element("button", { type: "button", textContent: "Undo" });
  const refresh = () => {
    const isChanged = edits.has(p.id);
    const problem = isChanged ? checkValue(p, edits.get(p.id)) : "";
    card.classList.toggle("changed", isChanged);
    was.textContent = problem || (isChanged ? "In the drive: " + values.get(p.id) : "");
    was.classList.toggle("problem", problem !== "");
    was.hidden = undo.hidden = !isChanged;
    showChanges();
  };
  input.addEventListener("input", () => { setEdit(p, input.value); refresh(); });
  undo.addEventListener("click", () => { edits.delete(p.id); input.value = values.get(p.id); refresh(); });

  const notes = [
    p.controlled && "Can't be changed here: the panel writes it while it works.",
    p.fixed && "Can't be changed.",
    p.required !== undefined && "This panel only works with " + p.required + ".",
    p.motor && "Has to match the motor. A wrong value can damage it or make it run away.",
    p.restart && "Works after the drive has been off and on again.",
    values && !values.has(p.id) && "The drive didn't let the panel read it.",
  ].filter(Boolean).join(" ");
  card.append(
    element("div", { className: "top" }, element("label", { className: "name", htmlFor: input.id }, element("span", { className: "id", textContent: nameOf(p.id) }), p.name), input, element("span", { textContent: p.unit }), undo),
    was,
    element("p", { className: "note", textContent: [p.text, notes].filter(Boolean).join(" ") }),
    element("p", { className: "note", textContent: [describeValues(p) && "Possible: " + describeValues(p) + ".", p.default !== null && "Drive's default: " + p.default + "."].filter(Boolean).join(" ") }));
  refresh();
  return card;
}

function showParameters() {
  if (!values) {
    return;
  }
  const words = $("filter").value.toLowerCase().split(/\s+/);
  const shown = parameters.filter((p) => {
    const text = (nameOf(p.id) + " " + p.name + " " + p.text).toLowerCase();
    return words.every((word) => text.includes(word)) && (edits.has(p.id) || ((!$("only-speed").checked || p.modes.includes("S")) && !$("only-changed").checked));
  });
  $("list").replaceChildren(...shown.map(makeParameter));
}

function showChanges() {
  const isWrong = [...edits].some(([id, text]) => checkValue(parameters.find((p) => p.id === id), text) !== "");
  $("save-bar").hidden = edits.size === 0;
  $("change-count").textContent = edits.size + (edits.size === 1 ? " change" : " changes") + " not in the drive yet" + (isWrong ? ". Correct what is marked first" : isInUse() ? ". Turn the panel's switch to Off to save" : state?.pending ? ". Finish the last ones first" : "");
  $("review").disabled = isWrong || isInUse() || !state?.connected || state.pending;
}

for (const [id, event] of [["filter", "input"], ["only-speed", "change"], ["only-changed", "change"]]) {
  $(id).addEventListener(event, showParameters);
}
onClick("read", readValues);
onClick("discard", async () => { edits.clear(); $("import-problems").replaceChildren(); showParameters(); });
onClick("download", async () => {
  await readValues();
  download("xp200-parameters-" + today() + ".csv", buildCsv(parameters, values), "text/csv");
});
$("upload").addEventListener("click", () => $("upload-file").click());
$("upload-file").addEventListener("change", () => during($("upload"), async () => {
  const [file] = $("upload-file").files;
  $("upload-file").value = "";
  if (!file) {
    return;
  }
  const text = await file.text();
  await readValues();
  const { changes, problems } = importCsv(text, parameters, values);
  edits = new Map([...changes].map(([id, value]) => [id, String(value)]));
  $("import-problems").replaceChildren(...problems.map((problem) => element("li", { textContent: problem })));
  $("only-changed").checked = changes.size > 0;
  $("parameters-note").textContent = file.name + ": " + (changes.size > 0 ? changes.size + " of its values differ from the drive. Check them below, then save them." : "nothing differs from the drive.");
  showParameters();
}));

onClick("review", async () => {
  const changes = [...edits].map(([id, text]) => [parameters.find((p) => p.id === id), Number(text)]).sort(([a], [b]) => a.id - b.id);
  const table = element("table", {}, ...changes.map(([p, value]) => element("tr", {}, element("td", { textContent: nameOf(p.id) + " " + p.name }), element("td", { textContent: values.get(p.id) + " → " + value + " " + p.unit }))));
  const warnings = [
    changes.some(([p]) => p.motor) && "Some of these have to match the motor. A wrong value can damage it or make it run away.",
    changes.some(([p]) => p.restart) && "Some only work after the drive has been off and on again.",
    "The panel's switch has to be at Off. The motor can't run while they are saved, which takes about " + Math.ceil(6 + changes.length / 3) + " seconds.",
  ].filter(Boolean);
  if (!(await confirmDialog("Save to the drive?", "Save", table, ...warnings.map((textContent) => element("p", { textContent }))))) {
    return;
  }
  // All at once. The panel keeps them until the drive has them.
  await ask("/parameters", changes.map(([p, value]) => p.id + "," + value + "\n").join(""));
  $("parameters-note").textContent = "Saving. Leave the drive's power on...";
  await waitUntilSaved();
  $("only-changed").checked = false;
  $("import-problems").replaceChildren();
  edits.clear();
  await readValues();
  if (state.pending) {
    $("parameters-note").textContent = "The drive didn't take all of them. See above.";
    return;
  }
  const wrong = changes.filter(([p, value]) => values.get(p.id) !== value);
  if (wrong.length > 0) {
    throw new Error("The drive didn't keep " + wrong.map(([p]) => nameOf(p.id)).join(", "));
  }
  $("parameters-note").textContent = "Saved in the drive.";
});

// ---- Gears ----

let gears = null;

async function loadGears() {
  gears = parseGears(await ask("/gears"));
  showState();
}

function makeGearLine(gear) {
  const line = element("div", { className: "gear-line" },
    element("input", { className: "gear-name", value: gear.name, maxLength: 8, placeholder: "Name", ariaLabel: "Name" }),
    element("input", { className: "gear-output", type: "number", min: 1, max: 1000, value: gear.output, ariaLabel: "Turns out" }), ":",
    element("input", { className: "gear-input", type: "number", min: 1, max: 1000, value: gear.input, ariaLabel: "Turns in" }),
    element("button", { type: "button", textContent: "\u2715", title: "Remove", ariaLabel: "Remove", onclick: () => { line.remove(); showGearCount(); } }));
  return line;
}

const showGearCount = () => { $("gear-add").disabled = $("gear-list").children.length >= 8; };

function showGears() {
  $("reduction-output").value = gears.output;
  $("reduction-input").value = gears.input;
  $("gear-list").replaceChildren(...gears.list.map(makeGearLine));
  showGearCount();
}
$("gear-add").addEventListener("click", () => {
  $("gear-list").append(makeGearLine({ name: "", output: 1, input: 1 }));
  showGearCount();
});
onClick("gear-save", async () => {
  const list = [...$("gear-list").children].map((line) => ({
    name: line.querySelector(".gear-name").value.trim(), output: Number(line.querySelector(".gear-output").value), input: Number(line.querySelector(".gear-input").value),
  }));
  const next = { output: Number($("reduction-output").value), input: Number($("reduction-input").value), selected: Math.min(state.gear, Math.max(list.length - 1, 0)), list };
  const problem = checkGears(next);
  if (problem) {
    throw new Error(problem);
  }
  await ask("/gears", formatGears(next));
  await loadGears();
  showGears();
  $("gears-note").textContent = "Saved.";
});

// ---- Log and commands ----

let logPosition = 0;

async function updateLog() {
  const { text, next } = parseLog(await ask("/log", String(logPosition)));
  if (text) {
    const box = $("log-text");
    box.textContent = (box.textContent + text).slice(-200000);
    if ($("log-follow").checked) {
      box.scrollTop = box.scrollHeight;
    }
  }
  logPosition = next;
}
onClick("log-download", async () => download("panel-log-" + today() + ".txt", $("log-text").textContent, "text/plain"));

async function runCommand(command) {
  const box = $("command-text");
  box.textContent += "> " + command + "\n";
  try {
    box.textContent += await run(command);
  } catch (error) {
    box.textContent += explain(error) + "\n";
  }
  box.scrollTop = box.scrollHeight;
}
for (const button of document.querySelectorAll("[data-command]")) {
  button.addEventListener("click", () => during(button, () => runCommand(button.dataset.command)));
}
onSubmit("command-form", async () => {
  const command = $("command").value.trim();
  $("command").value = "";
  if (command) {
    await runCommand(command);
  }
});

// ---- Settings ----

let networks = []; // in range when the panel started

async function showNetwork() {
  const answer = await ask("/network");
  networks = parseNetworks(await ask("/networks"));
  $("network-now").textContent = describeNetwork(answer);
  $("network-name").value = answer.split("\n")[2];
  $("network-choice").hidden = networks.length === 0;
  $("network-list").replaceChildren(element("option", { value: "", textContent: "Choose one, or type its name below" }),
    ...networks.map((network) => element("option", { value: network.name, textContent: describeSignal(network) })));
}

// Without its password, the panel would take it for an open network.
function choose(network) {
  $("network-password").required = network !== undefined && !network.open;
}
$("network-list").addEventListener("change", () => {
  const network = networks.find((item) => item.name === $("network-list").value);
  $("network-name").value = network ? network.name : "";
  $("network-password").value = "";
  choose(network);
});
$("network-name").addEventListener("input", () => {
  $("network-list").value = "";
  choose(undefined);
});

async function restart(message) {
  await ask("/restart");
  showLogin();
  $("login-problem").textContent = message;
}

async function setNetwork(name, password, message) {
  await ask("/network", name + "\n" + password);
  if (await confirmDialog("Restart the panel now?", "Restart", element("p", { textContent: message }))) {
    await restart(message);
  }
}
onSubmit("network-form", () => setNetwork($("network-name").value, $("network-password").value, "The panel joins " + $("network-name").value + ". It is then usually at http://xp200.local. To see its address on the display, hold alarm clear and then both jog buttons. If it can't join, it makes its own network again after about half a minute."));
onClick("network-none", () => setNetwork("", "", "The panel makes its own network, XP200-panel. Its address there is http://192.168.4.1."));
onSubmit("access-form", async () => {
  await ask("/access-point", $("access-password").value);
  $("access-form").reset();
  if (await confirmDialog("Restart the panel now?", "Restart", element("p", { textContent: "The new password works after a restart." }))) {
    await restart("Join XP200-panel with its new password.");
  }
});
onSubmit("password-form", async () => {
  await changePassword($("password-old").value, $("password-new").value, $("password-again").value);
  $("password-form").reset();
  await update();
  showProblem("");
  await confirmDialog("Changed", "OK", element("p", { textContent: "Other devices have been logged out." }));
});

onSubmit("firmware-form", async () => {
  const bytes = new Uint8Array(await $("firmware-file").files[0].arrayBuffer());
  const found = findVersion(bytes);
  const [, board, version] = state.version.split(" ");
  if (!found) {
    throw new Error("This isn't a firmware for this panel");
  }
  if (found.board !== board) {
    throw new Error("This firmware is for the board " + found.board + ", but this one is " + board);
  }
  if (!(await confirmDialog("Install this firmware?", "Install", element("p", { textContent: "Version " + found.version + ", in place of " + version + ". The motor can't run meanwhile." })))) {
    return;
  }
  const parts = splitFirmware(bytes);
  const bar = $("firmware-progress");
  bar.hidden = false;
  try {
    for (const [index, part] of parts.entries()) {
      if (index % 20 === 0) {
        await run("setup on"); // it ends by itself after a minute
      }
      await ask("/firmware", part);
      bar.value = (index + 1) / parts.length;
    }
    await ask("/firmware-end");
  } catch (error) {
    await run("setup off").catch(() => {});
    throw error;
  } finally {
    bar.hidden = true;
  }
  await restart("The new firmware starts, which takes up to a minute. Then log in to keep it.");
});
onClick("restart", async () => {
  if (await confirmDialog("Restart the panel?", "Restart")) {
    await restart("The panel restarts. Log in again in a few seconds.");
  }
});
onClick("logout", async () => { await ask("/logout"); showLogin(); });

// ---- Tabs and the clock ----

// Nobody can type in these fields until they show what the panel has.
async function fill(ids, load) {
  ids.forEach((id) => { $(id).disabled = true; });
  await load();
  ids.forEach((id) => { $(id).disabled = false; });
  showState();
}

const openers = {
  parameters: async () => { if (!values && state.connected) { await readValues(); } },
  gears: () => fill(["reduction-output", "reduction-input", "gear-add", "gear-save"], async () => { await loadGears(); $("gears-note").textContent = ""; showGears(); }),
  log: updateLog,
  settings: () => fill(["network-list", "network-name", "network-password"], showNetwork),
};

async function openTab(name) {
  tab = name;
  for (const button of document.querySelectorAll("[data-tab]")) {
    button.setAttribute("aria-selected", String(button.dataset.tab === name));
    $(button.dataset.tab).classList.toggle("open", button.dataset.tab === name);
  }
  showProblem("");
  try {
    await openers[name]?.();
  } catch (error) {
    showProblem(explain(error));
  }
}
for (const button of document.querySelectorAll("[data-tab]")) {
  button.addEventListener("click", () => openTab(button.dataset.tab));
}

async function tick() {
  let isLost = false;
  let lastUpdate = 0;
  let lastLog = 0;
  for (;;) {
    await sleep(updateMs / 2);
    if (!key || $("app").hidden || document.hidden) {
      continue;
    }
    try {
      if (Date.now() - lastUpdate >= updateMs) {
        const gear = state?.gear;
        await update();
        await showUnfinished();
        lastUpdate = Date.now();
        if (!gears || state.gear !== gear) {
          await loadGears();
        }
      }
      if (tab === "log" && Date.now() - lastLog >= 1000) {
        await updateLog();
        lastLog = Date.now();
      }
      if (isLost) {
        isLost = false;
        showProblem("");
      }
    } catch (error) {
      if (!(error instanceof LoggedOut)) {
        isLost = true;
        showProblem(explain(error));
        await sleep(1000);
      }
    }
  }
}

if (window.top === window.self) {
  if (key) {
    start().catch(() => { showLogin(); });
  } else {
    showLogin();
  }
  tick();
}
