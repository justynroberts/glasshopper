// MIT License - Copyright (c) fintonlabs.com
// Installs the firmware over USB from the page, with Espressif's esptool-js.
// Only the firmware areas are written: settings and projects stay.
const $ = (id) => document.getElementById(id);
const install = $("install-key"), restart = $("restart-key"), bar = $("install-bar"), text = $("install-text");
const ESPRESSIF = 0x303a;
let busy = false, release = null;

const say = (message, state = "") => {
  text.textContent = message;
  text.dataset.state = state;
};

class Problem extends Error {}

async function loadRelease() {
  const reply = await fetch("firmware/manifest.json", { cache: "no-cache" });
  if (!reply.ok) throw new Problem("The firmware list didn't load. Check your connection and reload the page.");
  return reply.json();
}

async function fetchParts(manifest) {
  return Promise.all(manifest.parts.map(async (part) => {
    const reply = await fetch(`firmware/${part.file}?${part.md5}`);
    if (!reply.ok) throw new Problem("The firmware didn't download. Check your connection and try again.");
    const data = new Uint8Array(await reply.arrayBuffer());
    if (data.length !== part.size) throw new Problem("The firmware download was cut short. Try again.");
    return { data, address: part.address };
  }));
}

// A plain reset leaves this board's USB stuck; its watchdog restarts everything.
async function watchdogReset(loader) {
  const base = 0x60008000, key = 0x50d83aa1;
  await loader.writeReg(base + 0xb0, key);
  await loader.writeReg(base + 0x9c, 2000);
  await loader.writeReg(base + 0x98, ((1 << 31) | (5 << 28) | (1 << 8) | 2) >>> 0);
  await loader.writeReg(base + 0xb0, 0);
}

async function run() {
  let port;
  try {
    port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF }] });
  } catch (e) {
    if (e.name !== "NotFoundError") throw e;
    throw new Problem("No board was picked. If the list was empty, unplug the board, hold BOOT and plug it back in.");
  }
  say("Downloading the firmware");
  const [{ ESPLoader, Transport }, files] = await Promise.all([import("./flash/esptool-js.js"), fetchParts(release)]);

  say("Connecting to the board");
  const transport = new Transport(port, false);
  let writing = false;
  try {
    const loader = new ESPLoader({ transport, baudrate: 115200, romBaudrate: 115200 });
    try {
      await loader.main();
    } catch (e) {
      console.error(e);
      throw new Problem("The board didn't answer. Unplug it, hold BOOT, plug it back in and try again.");
    }
    if (loader.chip.CHIP_NAME !== release.chip) throw new Problem(`This is an ${loader.chip.CHIP_NAME} board. Glasshopper needs the ESP32-S3 in the Guition JC3248W535. Nothing was changed.`);
    const size = await loader.detectFlashSize();
    if (size !== release.flash) throw new Problem(`This board has ${size || "an unknown amount of"} flash and the JC3248W535 has ${release.flash}, so it's a different board. Nothing was changed.`);

    const total = files.reduce((n, f) => n + f.data.length, 0);
    const before = files.map((_, i) => files.slice(0, i).reduce((n, f) => n + f.data.length, 0));
    bar.hidden = false;
    writing = true;
    await loader.writeFlash({
      fileArray: files, flashMode: "keep", flashFreq: "keep", flashSize: "keep", eraseAll: false, compress: true,
      reportProgress: (i, done, of) => {
        bar.value = (before[i] + (done / of) * files[i].data.length) / total;
        say(`Installing, ${Math.round(bar.value * 100)}%. Leave the board plugged in.`);
      },
      // The board reads back what it stored; it has to match the release.
      calculateMD5Hash: (image) => release.parts.find((p) => p.size === image.length).md5,
    });
    say("Restarting the board");
    await watchdogReset(loader);
  } catch (e) {
    if (e instanceof Problem || !writing) throw e;
    console.error(e);
    throw new Problem("The install was interrupted. The board isn't harmed: hold BOOT while plugging it in, then install again.");
  } finally {
    await transport.disconnect().catch(() => {});
  }
}

install.addEventListener("click", async () => {
  if (busy) return;
  busy = true;
  install.disabled = restart.disabled = true;
  bar.hidden = true;
  bar.value = 0;
  try {
    release ??= await loadRelease();
    await run();
    bar.value = 1;
    say(`Glasshopper ${release.version} is installed. The board is starting up.`, "good");
  } catch (e) {
    bar.hidden = true;
    if (!(e instanceof Problem)) console.error(e);
    say(e instanceof Problem ? e.message : `That didn't work: ${e.message}`, "bad");
  }
  busy = false;
  install.disabled = restart.disabled = false;
});

// A board already running Glasshopper restarts itself when asked over MIDI.
restart.addEventListener("click", async () => {
  try {
    const midi = await navigator.requestMIDIAccess({ sysex: true });
    const outputs = [...midi.outputs.values()].filter((o) => o.name.includes("CYDSynth"));
    if (!outputs.length) return say("No running Glasshopper was found. Hold BOOT while plugging the board in instead.", "bad");
    outputs[0].send([0xf0, 0x7d, 0x43, 0x59, 0x44, 0x01, 0xf7]);
    say("The board is in update mode, with a blank or frozen screen. Now press Install.", "good");
  } catch {
    say("The browser didn't allow MIDI. Hold BOOT while plugging the board in instead.", "bad");
  }
});

addEventListener("beforeunload", (e) => { if (busy) e.preventDefault(); });

if (!("serial" in navigator)) {
  install.disabled = true;
  restart.disabled = true;
  say("This browser can't reach USB devices. Open this page in Chrome or Edge on a computer.", "bad");
}
loadRelease().then((r) => {
  release = r;
  install.textContent = `Install ${r.version}`;
}, () => {});
