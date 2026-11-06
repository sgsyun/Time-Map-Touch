/* Minimal Chrome DevTools Protocol smoke test for the WebUI. */
const CDP_PORT = process.env.CDP_PORT || 9223;
const APP = process.env.APP_URL || 'http://127.0.0.1:8765/';

function sleep(ms) { return new Promise(r => setTimeout(r, ms)); }

(async () => {
  const targets = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json`)).json();
  const page = targets.find(t => t.type === 'page' && t.url.startsWith(APP));
  if (!page) throw new Error('WebUI target not found');
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });

  let id = 0;
  const pending = new Map();
  const exceptions = [];
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id) {
      const p = pending.get(msg.id);
      if (p) { pending.delete(msg.id); msg.error ? p.rej(new Error(JSON.stringify(msg.error))) : p.res(msg.result); }
    } else if (msg.method === 'Runtime.exceptionThrown') {
      exceptions.push(msg.params.exceptionDetails.text + ': ' + (msg.params.exceptionDetails.exception?.description || ''));
    }
  };
  const send = (method, params = {}) => new Promise((res, rej) => {
    const n = ++id;
    pending.set(n, { res, rej });
    ws.send(JSON.stringify({ id: n, method, params }));
  });
  const evalJS = async (expression) => {
    const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.text);
    return r.result.value;
  };

  await send('Runtime.enable');
  await send('Page.enable');
  await send('Emulation.setDeviceMetricsOverride', {
    width: 390, height: 844, deviceScaleFactor: 1, mobile: true,
  });
  await sleep(1800);

  const base = await evalJS(`({
    innerWidth: innerWidth,
    scrollWidth: document.documentElement.scrollWidth,
    stats: document.querySelectorAll('.stat').length,
    keyItems: document.querySelectorAll('.key-item').length,
    title: document.title,
    link: document.querySelector('#linkPill').innerText
  })`);

  await evalJS(`document.querySelector('#dashEditBtn').click()`);
  await sleep(500);
  const mapping = await evalJS(`({
    visible: !document.querySelector('#tab-mapping').classList.contains('hidden'),
    canvasWidth: document.querySelector('#screen').width,
    keyItems: document.querySelectorAll('.key-item').length,
    warnings: document.querySelector('#editorWarnings').innerText
  })`);

  const before = await evalJS(`document.querySelectorAll('.key-item').length`);
  await evalJS(`document.querySelector('#addKeyBtn').click()`);
  await sleep(300);
  const after = await evalJS(`document.querySelectorAll('.key-item').length`);

  await evalJS(`document.querySelector('#saveProfileBtn').click()`);
  await sleep(1200);
  const toast = await evalJS(`document.querySelector('#toast').innerText`);

  console.log(JSON.stringify({ base, mapping, keyItemsBefore: before, keyItemsAfter: after, toast, exceptions }, null, 2));
  ws.close();
  process.exit(exceptions.length ? 1 : 0);
})().catch(e => { console.error('CDP_TEST_FAILED', e); process.exit(2); });
