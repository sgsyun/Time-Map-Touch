/* Capture clean mobile screenshots through CDP. */
const fs = require('fs');
const CDP_PORT = process.env.CDP_PORT || 9224;
const APP = process.env.APP_URL || 'http://127.0.0.1:8765/';
const OUT = process.env.OUT_DIR || 'docs/images';
const sleep = ms => new Promise(r => setTimeout(r, ms));

(async () => {
  const targets = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json`)).json();
  const page = targets.find(t => t.type === 'page' && t.url.startsWith(APP));
  if (!page) throw new Error('page not found');
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  let id = 0;
  const pending = new Map();
  const exceptions = [];
  ws.onmessage = ev => {
    const m = JSON.parse(ev.data);
    if (m.id) {
      const p = pending.get(m.id);
      if (p) { pending.delete(m.id); m.error ? p.rej(new Error(JSON.stringify(m.error))) : p.res(m.result); }
    } else if (m.method === 'Runtime.exceptionThrown') {
      exceptions.push(m.params.exceptionDetails.text);
    }
  };
  const send = (method, params = {}) => new Promise((res, rej) => {
    const n = ++id; pending.set(n, { res, rej }); ws.send(JSON.stringify({ id: n, method, params }));
  });
  const evalJS = async expression => {
    const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    return r.result.value;
  };
  const shot = async (name) => {
    const r = await send('Page.captureScreenshot', { format: 'png', fromSurface: true, captureBeyondViewport: false });
    fs.writeFileSync(`${OUT}/${name}`, Buffer.from(r.data, 'base64'));
  };

  await send('Runtime.enable');
  await send('Page.enable');
  await send('Emulation.setDeviceMetricsOverride', { width: 390, height: 844, deviceScaleFactor: 1, mobile: true });
  await sleep(2000);
  await evalJS(`location.hash='dashboard'`);
  await sleep(500);
  await shot('webui-mobile-dashboard.png');

  await send('Emulation.setDeviceMetricsOverride', { width: 390, height: 2600, deviceScaleFactor: 1, mobile: true });
  await evalJS(`document.querySelector('#dashEditBtn').click()`);
  await sleep(800);
  await shot('webui-mobile-mapping.png');

  const info = await evalJS(`({
    innerWidth, scrollWidth: document.documentElement.scrollWidth,
    mappingVisible: !document.querySelector('#tab-mapping').classList.contains('hidden'),
    keys: document.querySelectorAll('.key-item').length
  })`);
  console.log(JSON.stringify({ info, exceptions }, null, 2));
  ws.close();
  process.exit(exceptions.length ? 1 : 0);
})().catch(e => { console.error('CAPTURE_FAILED', e); process.exit(2); });
