/* CDP check for iOS hybrid mode controls. */
const PORT = process.env.CDP_PORT || 9224;
const sleep = ms => new Promise(r => setTimeout(r, ms));
(async () => {
  const targets = await (await fetch(`http://127.0.0.1:${PORT}/json`)).json();
  const page = targets.find(t => t.type === 'page' && t.url.includes('127.0.0.1:8765'));
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  let id = 0; const pending = new Map(); const errors = [];
  ws.onmessage = ev => {
    const m = JSON.parse(ev.data);
    if (m.id) { const p = pending.get(m.id); if (p) { pending.delete(m.id); m.error ? p.rej(new Error(JSON.stringify(m.error))) : p.res(m.result); } }
    else if (m.method === 'Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.text);
  };
  const send = (method, params = {}) => new Promise((res, rej) => { const n = ++id; pending.set(n, { res, rej }); ws.send(JSON.stringify({ id:n, method, params })); });
  const ev = async expression => {
    const r = await send('Runtime.evaluate', { expression, awaitPromise:true, returnByValue:true });
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.text);
    return r.result.value;
  };
  await send('Runtime.enable');
  await send('Emulation.setDeviceMetricsOverride', { width:390, height:844, deviceScaleFactor:1, mobile:true });
  await sleep(1200);
  await ev(`document.querySelector('#targetToggle [data-target="ios"]').click()`);
  await sleep(700);
  await ev(`document.querySelector('[data-tab="mapping"]').click()`);
  await sleep(500);
  const a = await ev(`({
    hasModeSelect: !!document.querySelector('#cIosTouch'),
    max: document.querySelector('#cIosMax').value,
    warning: document.querySelector('#editorWarnings').innerText,
    target: document.querySelector('#cTarget').value
  })`);
  await ev(`document.querySelector('[data-tab="dashboard"]').click()`);
  await sleep(500);
  await ev(`document.querySelector('#dashPointerBtn').click()`);
  await sleep(500);
  const b = await ev(`({
    pointerLabel: document.querySelector('#pointerModeLabel').textContent,
    pointerDisabled: document.querySelector('#dashPointerBtn').disabled
  })`);
  console.log(JSON.stringify({ a, b, errors }, null, 2));
  ws.close();
  process.exit(errors.length ? 1 : 0);
})().catch(e => { console.error(e); process.exit(2); });
