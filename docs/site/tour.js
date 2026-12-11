// MIT License - Copyright (c) fintonlabs.com
// A tour of the real screens: each "page" is a capture from the board, with
// buttons laid over the keys that lead somewhere. Coordinates are the
// firmware's own, on its 480 x 320 screen.
(() => {
  const root = document.documentElement;
  const screen = document.getElementById("screen");
  const note = document.getElementById("note");
  const calm = matchMedia("(prefers-reduced-motion: reduce)");
  const THEMES = ["glass", "flat", "studio"];
  const TEXT = {
    pads: ["Pads", "Sixteen steps to a bar. Tap to switch them on; hold one to edit it."],
    notes: ["Notes", "A chord track, in A minor. Up to four notes on each step."],
    velocity: ["Velocity", "How hard each step hits. Draw it with a finger."],
    automate: ["Automate", "A filter sweep drawn across the bar, sent as control changes."],
    track: ["Track", "Channel, program, length, speed and swing."],
    tools: ["Tools", "Even spreads, random, double and shift."],
    key: ["Key", "Pick a key and the notes grid hides everything outside it."],
    arp: ["Arp", "Eight note orders, or a rhythm. Tap the rhythm for the library."],
    rhythms: ["Rhythms", "96 patterns and riffs, for chords and single notes."],
    tracks: ["Tracks", "Sixteen of them. Select, mute, solo or rename."],
    song: ["Song", "Sixteen patterns above, the running order below."],
    files: ["Files", "Sixteen projects on a memory card."],
    setup: ["Setup", "Tap theme and this whole page changes with it."],
    step: ["Step editor", "Note, velocity, length, chance and repeat for one step."],
    tempo: ["Tempo", "Big keys, so a stray finger can't change anything else."],
    menu: ["Menu", "Tap a page, or hold and slide to it. The middle goes back."],
  };
  const WHEEL = ["pads", "notes", "velocity", "automate", "track", "tools", "arp", "tracks", "song", "files", "setup"];
  let page = "pads", back = "pads";

  const pads = Array.from({ length: 16 }, (_, i) => ({ to: "step", label: `Edit step ${i + 1}`, r: [6 + (i % 4) * 104, 60 + (i >> 2) * 66, 96, 58] }));
  const cells = Array.from({ length: 16 }, (_, i) => ({ to: "back", label: `Pick track ${i + 1}`, r: [6 + (i % 4) * 119, 60 + (i >> 2) * 51, 111, 47] }));
  const lanes = [{ to: "velocity", label: "Velocity lane", r: [6, 60, 96, 50] }, { to: "automate", label: "Cutoff lane", r: [110, 60, 96, 50] }];
  const SPOTS = {
    pads, velocity: lanes, automate: lanes, tracks: cells,
    track: [{ to: "key", label: "Key", r: [85, 190, 74, 126] }, { to: "tools", label: "Tools", r: [322, 190, 74, 126] }],
    tools: [{ to: "track", label: "Done", r: [360, 246, 112, 70] }],
    key: [{ to: "notes", label: "Done", r: [346, 272, 130, 44] }],
    arp: [{ to: "rhythms", label: "Rhythm library", r: [68, 60, 344, 62] }],
    rhythms: [{ to: "arp", label: "Done", r: [363, 270, 111, 46] }],
    files: [{ to: "setup", label: "Setup", r: [354, 258, 120, 58] }],
    step: [{ to: "pads", label: "Done", r: [384, 222, 92, 94] }],
    tempo: [{ to: "back", label: "Done", r: [243, 188, 112, 128] }],
    setup: [{ to: "theme", label: "Change theme", r: [244, 132, 98, 72] }, { to: "back", label: "Close", r: [340, 244, 108, 52] }],
    menu: [
      ...WHEEL.map((to, i) => {
        const a = (i * Math.PI) / 6;
        return { to, label: TEXT[to][0], round: true, r: [240 + 126 * Math.sin(a) - 31, 160 - 126 * Math.cos(a) - 31, 62, 62] };
      }),
      { to: "back", label: "Close the menu", round: true, r: [180, 100, 120, 120] },
    ],
  };
  const BAR = [
    { to: "tempo", label: "Tempo", r: [76, 4, 90, 50] },
    { to: "tracks", label: "Tracks", r: [172, 4, 146, 50] },
    { to: "menu", label: "Open the menu", r: [324, 4, 152, 50] },
  ];

  const src = (theme, name) => `site/${theme}/${name}.png`;
  const theme = () => root.dataset.theme;

  // The new picture opens in a circle from where you tapped, as on the device.
  let latest = 0;
  async function paint(x = 240, y = 160) {
    const mine = ++latest;
    const img = new Image(480, 320);
    img.className = "pixels";
    img.alt = `${TEXT[page][0]} page, ${theme()} theme`;
    img.src = src(theme(), page);
    try { await img.decode(); } catch { /* shown anyway, with its alt text */ }
    if (mine !== latest) return; // a newer tap has already moved on
    const old = [...screen.querySelectorAll("img")];
    old.at(-1).after(img);
    const done = () => old.forEach((o) => o.remove());
    if (calm.matches) return done();
    const at = `${(x / 480) * 100}% ${(y / 320) * 100}%`;
    img.animate([{ clipPath: `circle(4% at ${at})` }, { clipPath: `circle(125% at ${at})` }], { duration: 280, easing: "cubic-bezier(.2,.7,.3,1)" }).finished.then(done, done);
  }

  // Fetch a theme's screens ahead of the taps.
  const ready = {};
  function preload(name) {
    ready[name] ??= Object.keys(TEXT).map((view) => Object.assign(new Image(), { src: src(name, view) }));
  }

  function spots(refocus) {
    screen.querySelectorAll(".spot").forEach((s) => s.remove());
    const list = [...(page === "menu" || page === "setup" ? [] : BAR), ...SPOTS[page] || []];
    for (const s of list) {
      const b = document.createElement("button");
      b.type = "button";
      b.className = s.round ? "spot round" : "spot";
      b.setAttribute("aria-label", s.label);
      const [x, y, w, h] = s.r;
      b.style.cssText = `left:${x / 4.8}%;top:${y / 3.2}%;width:${w / 4.8}%;height:${h / 3.2}%`;
      b.addEventListener("click", () => go(s.to, x + w / 2, y + h / 2));
      screen.append(b);
    }
    if (refocus) screen.querySelector(".spot")?.focus({ preventScroll: true });
  }

  function describe() {
    note.replaceChildren();
    const strong = document.createElement("strong"), span = document.createElement("span");
    strong.textContent = TEXT[page][0];
    span.textContent = TEXT[page][1];
    note.append(strong, " ", span);
  }

  function go(to, x, y) {
    if (to === "theme") return setTheme(THEMES[(THEMES.indexOf(theme()) + 1) % 3], x, y);
    const keyboard = document.activeElement?.matches(".spot:focus-visible");
    if (to === "back") to = back;
    if (to === page) return;
    if (!["menu", "tempo", "tracks", "setup", "step"].includes(page)) back = page;
    page = to;
    paint(x, y);
    spots(keyboard);
    describe();
  }

  function setTheme(name, x, y) {
    root.dataset.theme = name;
    try { localStorage.setItem("glasshopper-theme", name); } catch { /* storage blocked */ }
    document.querySelectorAll("[name=theme]").forEach((r) => (r.checked = r.value === name));
    document.querySelectorAll("[data-pick]").forEach((b) => b.setAttribute("aria-pressed", b.dataset.pick === name));
    document.querySelectorAll("img[data-view]").forEach((i) => (i.src = src(name, i.dataset.view)));
    paint(x, y);
    preload(name);
  }

  document.querySelectorAll("[name=theme]").forEach((r) => r.addEventListener("change", () => setTheme(r.value)));
  document.querySelectorAll("[data-pick]").forEach((b) => b.addEventListener("click", () => setTheme(b.dataset.pick)));
  document.querySelectorAll("[data-compare]").forEach((b) =>
    b.addEventListener("click", () => {
      document.querySelectorAll("[data-compare]").forEach((o) => o.setAttribute("aria-pressed", o === b));
      document.querySelectorAll("[data-pick]").forEach((p) => {
        const img = p.querySelector("img");
        img.src = src(p.dataset.pick, b.dataset.compare);
        img.alt = `${b.textContent} page, ${p.dataset.pick} theme`;
      });
    }),
  );

  // A tap on something that isn't linked, or the button below, shows what is.
  let timer;
  const hint = () => {
    screen.classList.add("show-spots");
    clearTimeout(timer);
    timer = setTimeout(() => screen.classList.remove("show-spots"), 900);
  };
  screen.addEventListener("click", (e) => { if (!e.target.closest(".spot")) hint(); });
  document.getElementById("hint").addEventListener("click", hint);

  document.getElementById("copy").addEventListener("click", async (e) => {
    try {
      await navigator.clipboard.writeText(document.getElementById("commands").textContent.trim());
      e.target.textContent = "Copied";
    } catch {
      e.target.textContent = "Select the text to copy it";
    }
    setTimeout(() => (e.target.textContent = "Copy commands"), 1800);
  });

  setTheme(theme());
  spots();
  describe();
})();
