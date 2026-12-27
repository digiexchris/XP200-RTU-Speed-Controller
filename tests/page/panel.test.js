// SPDX-License-Identifier: MIT
"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const path = require("node:path");
const panel = require("../../web/panel.js");
const parameters = require("../../web/parameters.json");

const find = (id) => parameters.find((p) => p.id === id);
const current = () => new Map(parameters.map((p) => [p.id, p.required ?? p.default ?? 7]));

test("reads the answer to params", () => {
  const values = panel.parseParameters("Pr000 315\nPr066 -300\nPr207 2500\n3 of 208 could be read\n");
  assert.deepEqual([...values], [[0, 315], [66, -300], [207, 2500]]);
});

test("checks a value", () => {
  assert.equal(panel.checkValue(find(5), "50"), "");
  assert.equal(panel.checkValue(find(66), " -300 "), "");
  assert.equal(panel.checkValue(find(5), "0"), "Pr005 has to be from 1 to 3000");
  assert.equal(panel.checkValue(find(5), "3001"), "Pr005 has to be from 1 to 3000");
  for (const text of ["", "5.5", "abc", "1e3", "0x10", "--1"]) {
    assert.equal(panel.checkValue(find(5), text), "Pr005 has to be a whole number", text);
  }
  assert.equal(panel.checkValue(find(4), "0"), "Pr004 has to stay 1 for this panel");
  assert.equal(panel.checkValue(find(4), "1"), "");
  assert.equal(panel.checkValue(find(102), "-1"), "Pr102 can't be SON (1 or -1): the panel couldn't stop the motor any more");
  assert.equal(panel.checkValue(find(102), "-3"), "");
  assert.equal(panel.checkValue(find(2), "27"), "", "no range known");
  assert.equal(panel.checkValue(find(2), "40000"), "Pr002 has to be from -32768 to 32767");
});

test("describes the possible values", () => {
  assert.equal(panel.describeValues(find(5)), "1 to 3000");
  assert.equal(panel.describeValues(find(136)), "0 = cut the current, coast; 1 = slow down with Pr063, then cut the current");
  assert.match(panel.describeValues(find(100)), /^-21 to 21; 0 = nothing; 1 = SON/);
  assert.equal(panel.describeValues(find(4)).slice(0, 23), "0 to 8; 0 = position; 1");
  assert.equal(panel.describeValues(find(2)), "");
});

test("the CSV has everything, one line per parameter", () => {
  const csv = panel.buildCsv(parameters, new Map([[5, 60], [66, -250]]));
  const lines = csv.split("\r\n");
  assert.equal(lines[0], "Parameter,Name,Value,Unit,Possible values,Drive's default,Description");
  assert.equal(lines.length, parameters.length + 2, "ends in a line break");
  assert.equal(lines.at(-1), "");
  assert.ok(lines.includes('Pr005,Speed loop gain,60,Hz,1 to 3000,50,Higher reacts faster. Too high causes vibration and noise.'));
  assert.ok(lines.some((line) => line.startsWith('Pr066,"Torque limit, reverse",-250,%,')));
  assert.ok(lines.some((line) => line.startsWith("Pr007,Torque filter,,")), "couldn't be read");
});

test("reads any CSV", () => {
  assert.deepEqual(panel.parseCsv('a,"b, ""c""\nd",e\r\n1,,3'), [["a", 'b, "c"\nd', "e"], ["1", "", "3"]]);
  assert.deepEqual(panel.parseCsv("\uFEFFa;b\n1;2\n"), [["a", "b"], ["1", "2"]], "from Excel in many countries");
  assert.deepEqual(panel.parseCsv("a\tb\n1\t2\n"), [["a", "b"], ["1", "2"]]);
  assert.deepEqual(panel.parseCsv(""), []);
});

test("its own CSV changes nothing", () => {
  const result = panel.importCsv(panel.buildCsv(parameters, current()), parameters, current());
  assert.deepEqual([...result.changes], []);
  assert.deepEqual(result.problems, []);
});

test("takes the changed values from a CSV", () => {
  const values = current();
  values.set(5, 60).set(66, -250);
  const result = panel.importCsv(panel.buildCsv(parameters, values), parameters, current());
  assert.deepEqual([...result.changes], [[5, 60], [66, -250]]);
  assert.deepEqual(result.problems, []);
});

test("only needs the columns for the number and the value, in any order", () => {
  const result = panel.importCsv("value;PARAMETER\n60;Pr005\n61;pr6\n62;9\n", parameters, current());
  assert.deepEqual([...result.changes], [[5, 60], [6, 61], [9, 62]]);
});

test("says what it can't use, and takes the rest", () => {
  const text = "Parameter,Value\nPr005,9999\nPr004,0\nPr008,1\nPr006,\nPr003,1\nPr137,500\nPr009,55\nPr009,56\nfoo,1\n";
  const result = panel.importCsv(text, parameters, current());
  assert.deepEqual([...result.changes], [[9, 55]]);
  assert.deepEqual(result.problems, [
    "Pr005 has to be from 1 to 3000",
    "Pr004 has to stay 1 for this panel",
    "Pr008 isn't a parameter that this panel knows",
    "Pr003 can't be changed",
    "Pr009 is there twice; the first one counts",
    'Line 10: "foo" isn\'t a parameter',
  ], "an empty value and what the panel controls itself are left alone");
});

test("a value that is already wrong in the drive isn't a problem", () => {
  const values = current();
  values.set(4, 0);
  assert.deepEqual(panel.importCsv("Parameter,Value\nPr004,0\n", parameters, values).problems, []);
});

test("refuses another file", () => {
  assert.throws(() => panel.importCsv("Name,Phone\nA,1\n", parameters, current()), /columns Parameter and Value/);
  assert.throws(() => panel.importCsv("", parameters, current()), /columns Parameter and Value/);
});

test("gears there and back", () => {
  const text = "3,5,1\nLow,1,4\nHigh,1,1\n";
  const gears = panel.parseGears(text);
  assert.deepEqual(gears, { output: 3, input: 5, selected: 1, list: [{ name: "Low", output: 1, input: 4 }, { name: "High", output: 1, input: 1 }] });
  assert.equal(panel.formatGears(gears), text);
  assert.deepEqual(panel.parseGears("1,1,0\n").list, []);
});

test("checks gears as the panel does", () => {
  const make = (gear) => ({ output: 3, input: 5, selected: 0, list: [gear] });
  assert.equal(panel.checkGears(make({ name: "Low", output: 1, input: 4 })), "");
  assert.match(panel.checkGears(make({ name: "", output: 1, input: 4 })), /1 to 8/);
  assert.match(panel.checkGears(make({ name: "Very low 1", output: 1, input: 4 })), /1 to 8/);
  assert.match(panel.checkGears(make({ name: "a,b", output: 1, input: 4 })), /1 to 8/);
  assert.match(panel.checkGears(make({ name: "Low", output: 0, input: 4 })), /1 to 1000/);
  assert.match(panel.checkGears(make({ name: "Low", output: 1.5, input: 4 })), /1 to 1000/);
  assert.match(panel.checkGears(make({ name: "Low", output: 1, input: 1001 })), /1 to 1000/);
  assert.match(panel.checkGears({ output: 0, input: 5, selected: 0, list: [] }), /1 to 1000/);
});

test("splits the log from the next position", () => {
  assert.deepEqual(panel.parseLog("[1] a\n[2] b\n\n123"), { text: "[1] a\n[2] b\n", next: 123 });
  assert.deepEqual(panel.parseLog("\n0"), { text: "", next: 0 });
});

test("explains an alarm", () => {
  assert.equal(panel.describeAlarm(12), "Alarm 12: overcurrent");
  assert.equal(panel.describeAlarm(99), "Alarm 99");
});

test("finds out which board a firmware is for", () => {
  const encode = (text) => new TextEncoder().encode(text);
  const file = encode("\u0001junk spindle-panel \0spindle-panel esp32s3_devkitc 0.2.0\0more");
  assert.deepEqual(panel.findVersion(file), { board: "esp32s3_devkitc", version: "0.2.0" });
  assert.equal(panel.findVersion(encode("something else")), null);
});

test("a firmware is sent in parts that start with their position", () => {
  const file = new Uint8Array(4096 + 10).fill(7);
  const parts = panel.splitFirmware(file);
  assert.deepEqual(parts.map((part) => part.length), [8 + 4096, 8 + 10]);
  assert.equal(new TextDecoder().decode(parts[1].slice(0, 8)), "00001000");
  assert.equal(parts[1][8], 7);
});

test("explains what the panel is doing", () => {
  const show = (state) => panel.describeState({ state: "stopped", advice: "", detail: 0, reversed: false, connected: true, ...state });
  assert.equal(show({}), "Stopped");
  assert.equal(show({ state: "running" }), "Running, forward");
  assert.equal(show({ state: "jogging", reversed: true }), "Jogging, reverse");
  assert.equal(show({ state: "alarm", detail: 12, advice: "clear" }), "Alarm 12: overcurrent. Press the alarm clear button.");
  assert.equal(show({ state: "alarm", detail: 12, advice: "off" }), "Alarm 12: overcurrent. Turn the switch to Off.");
  assert.equal(show({ state: "estopped", advice: "release" }), "E-stop. Release it.");
  assert.equal(show({ state: "disconnected", advice: "cable" }), "The drive doesn't answer. Check its power and its cable.");
  assert.equal(show({ state: "refused", advice: "wait" }), "The drive refuses what the panel tells it. Wait a moment.");
  assert.equal(show({ state: "syncfailed", detail: 75 }), "The drive didn't take Pr075");
  assert.equal(show({ state: "syncfailed" }), "The drive couldn't store its new parameters");
  assert.equal(show({ state: "something new" }), "something new");
});

test("reads the answer to changes", () => {
  assert.deepEqual(panel.parseChanges("Parameter Config Drive\nPr061 200 200\nPr066 -300 ?\n"), [{ id: 61, config: 200, drive: 200 }, { id: 66, config: -300, drive: null }]);
  assert.deepEqual(panel.parseChanges("No changes are waiting\n"), []);
});

test("reads the networks in range", () => {
  const networks = panel.parseNetworks("-45,secured,Shop\n-70,open,Cafe, next door\n-85,secured,Far\n");
  assert.deepEqual(networks, [{ name: "Shop", signal: -45, open: false }, { name: "Cafe, next door", signal: -70, open: true }, { name: "Far", signal: -85, open: false }]);
  assert.deepEqual(networks.map(panel.describeSignal), ["Shop (strong)", "Cafe, next door (fair, no password)", "Far (weak)"]);
  assert.deepEqual(panel.parseNetworks(""), []);
});

test("explains which network the panel is on", () => {
  assert.equal(panel.describeNetwork("joined\n10.0.0.12\nShop"), "The panel has joined Shop. Its address is http://10.0.0.12.");
  assert.equal(panel.describeNetwork("joined\n\nShop"), "The panel has joined Shop, but has no address yet.");
  assert.equal(panel.describeNetwork("joining\n\nShop"), "The panel is trying to join Shop.");
  assert.equal(panel.describeNetwork("access point\n192.168.4.1\nShop"), "The panel has its own network now, XP200-panel, because it couldn't join Shop. It tries again when nobody has used this page for 5 minutes.");
  assert.equal(panel.describeNetwork("access point\n192.168.4.1\n"), "The panel has its own network now, XP200-panel.");
  assert.equal(panel.describeNetwork("starting\n\n"), "Wi-Fi is starting.");
  assert.equal(panel.describeNetwork("none\n\n"), "This firmware has no Wi-Fi, or it doesn't work.");
});
