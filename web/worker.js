// Runs the converter: Python (Pyodide) with the package `earthling`, away from the page itself.
let py, page, engine, game = null;

const unpack = async (text, gzipped) => {
  const raw = atob(text), bytes = new Uint8Array(raw.length);
  for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
  if (!gzipped) return bytes;
  // Not by way of a Blob's stream: WebKit can't read that in a page opened from a file.
  const { writable, readable } = new DecompressionStream("gzip"), writer = writable.getWriter();
  const [out] = await Promise.all([new Response(readable).arrayBuffer(), writer.write(bytes), writer.close()]);
  return new Uint8Array(out);
};
const bytesOf = (data) => {          // Python's `bytes`
  const view = py.toPy(new Uint8Array(data)), bytes = view.tobytes();
  view.destroy();
  return bytes;
};

async function start(parts) {
  const text = async (name) => new TextDecoder().decode(await unpack(parts[name], true));
  // Pyodide asks for its files by name; they are all in the page already.
  const files = {
    "pyodide.asm.wasm": ["application/wasm", await unpack(parts["pyodide.asm.wasm"], true)],
    "python_stdlib.zip": ["application/zip", await unpack(parts["python_stdlib.zip"], false)],
    "pyodide-lock.json": ["application/json", await unpack(parts["pyodide-lock.json"], true)],
  };
  self.fetch = async (what) => {
    const name = String(what.url || what).split("/").pop().split("?")[0];
    if (!files[name]) throw new Error("not in the page: " + name);
    return new Response(files[name][1], { headers: { "Content-Type": files[name][0] } });
  };
  (0, eval)(await text("pyodide.js"));
  (0, eval)(await text("pyodide.asm.js") + "\n;globalThis._createPyodideModule = _createPyodideModule;");
  py = await self.loadPyodide({ indexURL: "https://in.the.page/" });
  py.FS.writeFile("/earthling.zip", await unpack(parts["earthling.zip"], false));
  py.runPython("import sys; sys.path.insert(0, '/earthling.zip')");
  page = py.pyimport("earthling.page");
  engine = bytesOf(await unpack(parts["engine.gb"], true));
}

const jobs = {
  start: ({ parts }) => start(parts),
  identify({ data }) {
    const file = bytesOf(data);
    try {
      const found = page.identify(file);
      game?.destroy();
      game = found;
    } finally { file.destroy(); }
  },
  build({ soft }) {
    const rom = page.make(game, engine, soft, (done, what) => postMessage({ tell: { done, what } }));
    try { return { rom: rom.toJs() }; } finally { rom.destroy(); }
  },
};
const failure = (e) => {             // the words of a RomError are meant for the player
  const details = String(e.message || e), last = details.trim().split("\n").pop();
  const words = /^earthling\.ines\.RomError: (.*)/.exec(last);
  return { error: words ? words[1] : "Something went wrong inside the builder.", details };
};

let line = Promise.resolve();        // one thing at a time
onmessage = ({ data: { id, job, ...rest } }) => {
  line = line.then(async () => {
    try { postMessage({ id, ...await jobs[job](rest) }); }
    catch (e) { postMessage({ id, ...failure(e) }); }
  });
};
