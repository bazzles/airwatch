// Draws the review page (static/index.html) for a receiver with two cars and
// made-up answers, and checks that no internal drive number (the car's index x
// 1,000,000 + its own number) is shown: the Drives list calls it "Beta 4".
// No browser: a stub page that keeps what the script would have shown.
// Run by test_smoke.py (when node is installed).
const fs = require("fs"), path = require("path"), vm = require("vm"), assert = require("assert");
const html = fs.readFileSync(path.join(__dirname, "static", "index.html"), "utf8");
const script = [...html.matchAll(/<script>([\s\S]*?)<\/script>/g)].map(m => m[1]).join("\n");

const shown = [], els = new Map(), listeners = {};
function el(name) {
  if (els.has(name)) return els.get(name);
  const e = {
    value: "", checked: true, style: {}, dataset: {}, rows: [], tBodies: [],
    classList: { add() {}, remove() {}, toggle() {}, contains: () => false },
    set innerHTML(v) { this._h = v; shown.push(v); }, get innerHTML() { return this._h || ""; },
    set outerHTML(v) { shown.push(v); },
    querySelector: s => el(name + " " + s), querySelectorAll: () => [],
    addEventListener() {}, insertAdjacentHTML: (_, v) => shown.push(v), dispatchEvent() {},
  };
  els.set(name, e);
  return e;
}

const A = 4, B = 1000004, B2 = 1000003;      // one car's drive 4, the other's 4 and 3
const cars = [{ key: "", index: 0, label: "Alpha", name: "Alpha", first_drive: 1 },
              { key: "beta", index: 1, label: "Beta", name: "Beta", first_drive: 1000001 }];
const at = "2026-12-01T12:00:00Z", mac = "00:0B:A5:00:00:01";
const answers = {
  "api/cars": cars,
  "api/summary": { by_kind: {}, files: 1, drives: 3 },
  "api/firmware": { cars },
  "api/drops": [], "api/channels": [], "api/fixed": [], "api/quiet": [], "api/marks": [],
  "api/resets": [{ uploaded: at, line: `CRASH drive=${B} uptime=5s` }],
  "api/homelog": [{ uploaded: at, line: `drive=${B2} up=40s joining` }],
  "api/drives": [{ drive: B, first: at, last: at }, { drive: B2, first: at, last: at }, { drive: A, first: at, last: at }],
  "api/arrivals": [{ at, drive: B }, { at, drive: null }],
  "api/finder": { candidates: [], baseline_snapshots: 0, police_snapshots: 0 },
  "api/autoquiet": { auto: [], keep: [], sites: [], units: [], forgotten: [],
                     spots: [{ days: [`drive ${B}`, "2026-12-02"], presses: 2, drives: [B] }] },
  "api/moves": [{ mac, radio: "Wi-Fi", places: 3, hint: true, drives: [A, B2, B], with_you: [{ drive: B, km: 2 }], last: at }],
  "api/fleet": [],
};

const ctx = {
  console, setTimeout, requestAnimationFrame: f => f(), URL, URLSearchParams,
  document: { querySelector: el, querySelectorAll: () => [], getElementById: id => el("#" + id), createElement: t => el("new " + t),
              addEventListener: (t, f) => (listeners[t] = listeners[t] || []).push(f), body: el("body") },
  window: { addEventListener() {} }, navigator: {},
  location: { hash: "#none", reload() {} }, history: { replaceState() {} },
  localStorage: { getItem: k => k === "aw_seen_map" ? '{"0":3,"1":1000002}' : null, setItem() {} },
  MutationObserver: class { observe() {} },
  fetch: async u => {
    const k = u.split("?")[0];
    return { ok: true, status: 200, json: async () => answers[k] ?? [] };
  },
};
vm.createContext(ctx);
vm.runInContext(script + "\n;globalThis.page={LOADERS,spotTag,summaryLine};", ctx);

// What a person reads: tags (and their attributes: links and data-v carry the internal number) taken out.
const text = h => h.replace(/<[^>]*>/g, " ").replace(/\s+/g, " ");

(async () => {
  await new Promise(r => setTimeout(r, 20));      // api/cars, then the first route
  const bad = [];
  const look = (what, h) => {
    const found = text(h).match(/.{0,40}\b100000\d\b.{0,20}/g);
    if (found) bad.push(`${what}: ${found.join(" | ")}`);
  };
  for (const view of ["home", "board", "fixed"]) {
    shown.length = 0;
    await ctx.page.LOADERS[view]();
    look(view, shown.join(" "));
  }
  look("a mark's heard table, moves", ctx.page.spotTag({ moves: true, drive: B2, m: 3400 }));
  look("an alert's summary", ctx.page.summaryLine({ summary: { where: "moves", equipment: "x", evidence: "y", strength: "possible",
    where_note: `heard in 3 places, went 1.2 mi with you on drive ${B}` } }));
  assert.deepStrictEqual(bad, [], "internal drive numbers on the page:\n" + bad.join("\n"));
  // Drives and Marks were opened, then a drive and a mark upload: Home announces them, so the
  // lists it links to must have them too.
  const run = code => vm.runInContext(code, ctx);
  await run("loaded.drives=false;DRV=null;driveView()");
  await run("loaded.marks=true;LOADERS.marks()");
  await run("LOADERS.home()");
  assert.strictEqual(run("loaded.marks"), true, "Marks is not redrawn when nothing is new");
  answers["api/drives"] = [{ drive: 9, first: at, last: at }, ...answers["api/drives"]];
  answers["api/marks"] = [{ drive: 9, mark: 1, kind: "hit", time: at, alerting: "none" }];
  const all = ctx.document.querySelectorAll;
  ctx.document.querySelectorAll = s => s === "#marks .fixtext" ? [{ value: "half a note" }] : [];
  await run("LOADERS.home()");
  assert.strictEqual(run("loaded.marks"), true, "a note being typed in Marks is not drawn over");
  ctx.document.querySelectorAll = all;
  await run("LOADERS.home()");
  assert.strictEqual(run("loaded.marks"), undefined, "Marks is to be asked for again");
  shown.length = 0;
  await run("driveView()");
  assert(shown.join(" ").includes('data-d="9"'), "Drives list lacks the drive Home announced");
  console.log("review page, two cars: drives shown by car and own number");
})().catch(e => { console.error(e.message); process.exit(1); });
