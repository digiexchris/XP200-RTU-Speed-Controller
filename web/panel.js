// SPDX-License-Identifier: MIT
// What the page works out itself. Doesn't touch the page or the network, so that it can be
// tested with Node.js: tests/page.
"use strict";

const minValue = -32768;
const maxValue = 32767;
const firmwarePartSize = 4096;

// From chapter 6 of the drive's manual.
const alarms = {
  1: "too fast", 2: "supply voltage too high", 3: "supply voltage too low", 4: "position error too large", 5: "position pulses too fast",
  6: "motor blocked, or wrong motor wiring", 7: "limit switch inputs", 9: "encoder signal ABZ", 10: "encoder signal UVW", 11: "power module",
  12: "overcurrent", 13: "overload", 14: "brake resistor overloaded", 20: "the drive's memory", 21: "the drive's logic", 23: "reference voltage",
  24: "measuring circuit", 29: "torque too high for too long (Pr070 to Pr072)", 30: "encoder Z signal lost", 31: "encoder Z signal disturbed",
  32: "encoder UVW signals", 33: "encoder start-up signals",
};

const nameOf = (id) => "Pr" + String(id).padStart(3, "0");
const describeAlarm = (code) => "Alarm " + code + (alarms[code] ? ": " + alarms[code] : "");

// What the panel is doing, and what the operator has to do next.
function describeState(state) {
  const direction = state.reversed ? ", reverse" : ", forward";
  const names = {
    stopped: "Stopped", holding: "Holding the position", running: "Running" + direction, jogging: "Jogging" + direction, stopping: "Stopping",
    interlocked: "Not ready", estopped: "E-stop", alarm: describeAlarm(state.detail), disconnected: "The drive doesn't answer",
    mismatch: "Someone changed the drive's settings", refused: "The drive refuses what the panel tells it", consolelost: "The console fell silent while the motor ran",
    setup: "Setup: the motor can't run", synchronizing: "Saving the drive's new parameters", restartneeded: "Switch the drive off and on again",
    syncfailed: state.detail ? "The drive didn't take " + nameOf(state.detail) : "The drive couldn't store its new parameters",
    raw: "Messages by hand at the USB console: the motor may run",
  };
  const advice = {
    release: "Release it.", cable: "Check its power and its cable.", off: "Turn the switch to Off.", wait: "Wait a moment.", clear: "Press the alarm clear button.",
  }[state.advice];
  return (names[state.state] ?? state.state) + (advice ? ". " + advice : "");
}

// The answer to the command changes. The drive's value is null if it can't be read.
function parseChanges(text) {
  return [...text.matchAll(/^Pr(\d{3}) (-?\d+) (-?\d+|\?)$/gm)].map((match) => ({ id: Number(match[1]), config: Number(match[2]), drive: match[3] === "?" ? null : Number(match[3]) }));
}

// The answer to the command params.
function parseParameters(text) {
  return new Map([...text.matchAll(/^Pr(\d{3}) (-?\d+)$/gm)].map((match) => [Number(match[1]), Number(match[2])]));
}

// Returns what is wrong, or an empty text.
function checkValue(parameter, text) {
  const name = nameOf(parameter.id);
  if (!/^-?\d+$/.test(text.trim())) {
    return name + " has to be a whole number";
  }
  const value = Number(text);
  const min = parameter.min ?? minValue;
  const max = parameter.max ?? maxValue;
  if (parameter.required !== undefined && value !== parameter.required) {
    return name + " has to stay " + parameter.required + " for this panel";
  }
  if (value < min || value > max) {
    return name + " has to be from " + min + " to " + max;
  }
  if (parameter.id >= 101 && parameter.id <= 105 && Math.abs(value) === 1) {
    return name + " can't be SON (1 or -1): the panel couldn't stop the motor any more";
  }
  return "";
}

function describeValues(parameter) {
  const values = Object.entries(parameter.values ?? {});
  const range = parameter.min === null ? "" : parameter.min + " to " + parameter.max;
  const isRangeShown = values.length !== parameter.max - parameter.min + 1;
  return [...(isRangeShown && range ? [range] : []), ...values.map(([value, text]) => value + " = " + text)].join("; ");
}

function buildCsv(parameters, values) {
  const quote = (field) => (/[",;\r\n]/.test(field) ? '"' + field.replaceAll('"', '""') + '"' : field);
  const rows = parameters.map((p) => [nameOf(p.id), p.name, values.get(p.id) ?? "", p.unit, describeValues(p), p.default ?? "", p.text]);
  const header = ["Parameter", "Name", "Value", "Unit", "Possible values", "Drive's default", "Description"];
  return [header, ...rows].map((row) => row.map((field) => quote(String(field))).join(",") + "\r\n").join("");
}

// Spreadsheets separate the columns by commas, semicolons or tabs, depending on the country.
function parseCsv(text) {
  const all = text.replace(/^\uFEFF/, "");
  const firstLine = all.split(/\r?\n/, 1)[0];
  const separator = [",", ";", "\t"].reduce((best, next) => (firstLine.split(next).length > firstLine.split(best).length ? next : best));
  const rows = [];
  let row = [];
  let field = "";
  let isQuoted = false;
  for (let i = 0; i < all.length; ++i) {
    const character = all[i];
    if (isQuoted) {
      if (character !== '"') {
        field += character;
      } else if (all[i + 1] === '"') {
        field += character;
        ++i;
      } else {
        isQuoted = false;
      }
    } else if (character === '"') {
      isQuoted = true;
    } else if (character === separator) {
      row.push(field);
      field = "";
    } else if (character === "\n") {
      rows.push([...row, field]);
      row = [];
      field = "";
    } else if (character !== "\r") {
      field += character;
    }
  }
  return field !== "" || row.length > 0 ? [...rows, [...row, field]] : rows;
}

// Returns the values that differ from the current ones, and what can't be used.
function importCsv(text, parameters, current) {
  const [header = [], ...rows] = parseCsv(text);
  const names = header.map((name) => name.trim().toLowerCase());
  const idColumn = names.indexOf("parameter");
  const valueColumn = names.indexOf("value");
  if (idColumn < 0 || valueColumn < 0) {
    throw new Error("This file doesn't have the columns Parameter and Value");
  }
  const changes = new Map();
  const problems = [];
  const seen = new Set();
  rows.forEach((row, index) => {
    const idText = (row[idColumn] ?? "").trim();
    const value = (row[valueColumn] ?? "").trim();
    if (idText === "" && value === "") {
      return;
    }
    const match = /^(?:pr)?(\d{1,3})$/i.exec(idText);
    if (!match) {
      problems.push("Line " + (index + 2) + ': "' + idText + "\" isn't a parameter");
      return;
    }
    const id = Number(match[1]);
    const parameter = parameters.find((p) => p.id === id);
    if (!parameter) {
      problems.push(nameOf(id) + " isn't a parameter that this panel knows");
    } else if (seen.has(id)) {
      problems.push(nameOf(id) + " is there twice; the first one counts");
    } else if (value !== "" && !parameter.controlled && value !== String(current.get(id))) {
      const problem = parameter.fixed ? nameOf(id) + " can't be changed" : checkValue(parameter, value);
      if (problem) {
        problems.push(problem);
      } else if (Number(value) !== current.get(id)) {
        changes.set(id, Number(value));
      }
    }
    seen.add(id);
  });
  return { changes, problems };
}

function parseGears(text) {
  const [first, ...lines] = text.trim().split("\n").map((line) => line.split(","));
  return {
    output: Number(first[0]), input: Number(first[1]), selected: Number(first[2]),
    list: lines.map(([name, output, input]) => ({ name, output: Number(output), input: Number(input) })),
  };
}

function formatGears(gears) {
  return [[gears.output, gears.input, gears.selected], ...gears.list.map((gear) => [gear.name, gear.output, gear.input])].map((line) => line.join(",") + "\n").join("");
}

function checkGears(gears) {
  const isTurns = (value) => Number.isInteger(value) && value >= 1 && value <= 1000;
  if (![gears, ...gears.list].every((gear) => isTurns(gear.output) && isTurns(gear.input))) {
    return "The turns have to be whole numbers from 1 to 1000";
  }
  return gears.list.every((gear) => /^[ -+\--~]{1,8}$/.test(gear.name)) ? "" : "A gear's name has 1 to 8 plain characters, and no comma";
}

function parseLog(answer) {
  const end = answer.lastIndexOf("\n");
  return { text: answer.slice(0, end), next: Number(answer.slice(end + 1)) };
}

// Lines of "SIGNAL,open|secured,NAME".
function parseNetworks(text) {
  return text.split("\n").filter((line) => line).map((line) => {
    const [signal, security] = line.split(",");
    return { name: line.slice(signal.length + security.length + 2), signal: Number(signal), open: security === "open" };
  });
}

function describeSignal(network) {
  const strength = network.signal >= -60 ? "strong" : network.signal >= -75 ? "fair" : "weak";
  return network.name + " (" + strength + (network.open ? ", no password" : "") + ")";
}

// How the panel is connected, its address, and the network that it is set to join.
function describeNetwork(answer) {
  const [mode, address, name] = answer.split("\n");
  const own = "The panel has its own network now, XP200-panel";
  const texts = {
    starting: "Wi-Fi is starting.",
    joining: "The panel is trying to join " + name + ".",
    joined: "The panel has joined " + name + (address ? ". Its address is http://" + address + "." : ", but has no address yet."),
    "access point": own + (name ? ", because it couldn't join " + name + ". It tries again when nobody has used this page for 5 minutes." : "."),
  };
  return texts[mode] ?? "This firmware has no Wi-Fi, or it doesn't work.";
}

// Every firmware contains "spindle-panel BOARD VERSION", followed by a 0.
function findVersion(bytes) {
  const match = /spindle-panel ([\w-]+) ([\w.+-]+)\0/.exec(new TextDecoder("latin1").decode(bytes));
  return match ? { board: match[1], version: match[2] } : null;
}

function splitFirmware(bytes) {
  const parts = [];
  for (let position = 0; position < bytes.length; position += firmwarePartSize) {
    const data = bytes.subarray(position, position + firmwarePartSize);
    const part = new Uint8Array(8 + data.length);
    part.set(new TextEncoder().encode(position.toString(16).padStart(8, "0")));
    part.set(data, 8);
    parts.push(part);
  }
  return parts;
}

if (typeof module !== "undefined") {
  module.exports = {
    nameOf, describeAlarm, parseParameters, checkValue, describeValues, buildCsv, parseCsv, importCsv, parseGears, formatGears, checkGears, parseLog,
    findVersion, splitFirmware, describeState, parseChanges, parseNetworks, describeSignal, describeNetwork,
  };
}
