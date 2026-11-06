/* CDP smoke test: click blank canvas -> add-key card -> choose key -> add. */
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
  await ev(`document.querySelector('[data-tab="mapping"]').click()`);
  await sleep(500);
  const countBefore = await ev(`document.querySelectorAll('#keyList .key-item').length`);
  await ev(`(() => {
    const c = document.querySelector('#screen'); const r = c.getBoundingClientRect();
    c.dispatchEvent(new PointerEvent('pointerdown', { bubbles:true, button:0,
      clientX:r.left+r.width*0.95, clientY:r.top+r.height*0.06 }));
  })()`);
  await sleep(300);
  const card = await ev(`({
    visible: !document.querySelector('#addKeyCard').classList.contains('hidden'),
    options: document.querySelector('#addKeySelect').options.length,
    position: document.querySelector('#addKeyPos').textContent
  })`);
  await ev(`document.querySelector('#addKeySelect').value='G'; document.querySelector('#addKeyConfirm').click()`);
  await sleep(400);
  const after = await ev(`({ count: document.querySelectorAll('#keyList .key-item').length, cardHidden: document.querySelector('#addKeyCard').classList.contains('hidden'), last: document.querySelector('#keyList .key-item:last-child .kname button')?.textContent, width: document.querySelector('#cvW').value, height: document.querySelector('#cvH').value })`);
  console.log(JSON.stringify({ countBefore, card, after, errors }, null, 2));
  ws.close();
  process.exit(errors.length ? 1 : 0);
})().catch(e => { console.error(e); process.exit(2); });
