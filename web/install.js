import { BOOT, NORMAL, RESET_DATA, RESET_REPORT_ID, buildReports, sha256Hex, upload } from './flasher-core.js';

const digest = '8ebe4e7072fa298cab08a64838607ea897945f125aca13f201dca2c9d67d8e7f';
const VIAL = { vendorId: 0x1209, productId: 2, usagePage: 0xff60, usage: 0x61 };
const STOCK = { vendorId: NORMAL.vendorId, productId: NORMAL.productId, usagePage: NORMAL.usagePage, usage: NORMAL.usage };
const LOADER = { ...BOOT, usagePage: 0xff02, usage: 2 };
const $ = id => document.getElementById(id);
const button = $('go'), agree = $('agree'), status = $('status'), bar = $('progress');
const log = message => { $('log').textContent += message + '\n'; };
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
let stage = 0, busy = false, loader, reports;
$('digest').textContent = digest;

function matches(device, filter, id, bytes, input = false) {
  const has = list => list.some(r => r.reportId === id &&
    r.items.reduce((n, item) => n + item.reportSize * item.reportCount, 0) === bytes * 8);
  return device.vendorId === filter.vendorId && device.productId === filter.productId &&
    device.collections.some(c => c.usagePage === filter.usagePage && c.usage === filter.usage &&
      has(c.outputReports) && (!input || has(c.inputReports)));
}

function transport(device) {
  const queue = [];
  let waiter;
  function receiveEvent(e) {
    const bytes = new Uint8Array(e.data.byteLength + 1);
    bytes[0] = e.reportId;
    bytes.set(new Uint8Array(e.data.buffer, e.data.byteOffset, e.data.byteLength), 1);
    if (waiter) {
      const current = waiter;
      waiter = null;
      clearTimeout(current.timer);
      current.resolve(bytes);
    } else queue.push(bytes);
  }
  device.addEventListener('inputreport', receiveEvent);
  return {
    send: r => device.sendReport(r[0], r.subarray(1)),
    receive: ms => queue.length ? Promise.resolve(queue.shift()) : new Promise((resolve, reject) => {
      waiter = { resolve, timer: setTimeout(() => {
        waiter = null;
        reject(new Error('Device response timed out.'));
      }, ms) };
    }),
    dispose: () => device.removeEventListener('inputreport', receiveEvent)
  };
}

async function verify() {
  const response = await fetch('flow84.bin', {cache: 'no-store'});
  if (!response.ok) throw new Error('Cannot download the firmware.');
  const bytes = new Uint8Array(await response.arrayBuffer());
  if (bytes.length !== 71616 || await sha256Hex(bytes) !== digest)
    throw new Error('Firmware verification failed. Reload the page.');
  reports = buildReports(bytes);
  log('Firmware checksum and container verified.');
}

function refresh() {
  document.querySelectorAll('.steps li').forEach((item, index) => {
    item.classList.toggle('done', index < stage);
    if (stage === index) item.setAttribute('aria-current', 'step');
    else item.removeAttribute('aria-current');
  });
  agree.disabled = busy || stage === 3;
  button.disabled = busy || !agree.checked || stage === 3 || !navigator.hid;
  button.textContent = busy ? 'Working…' : ['Choose keyboard', 'Choose bootloader', 'Install firmware', 'Upload complete'][stage];
}

async function select() {
  const [device] = await navigator.hid.requestDevice({ filters: stage ? [LOADER] : [STOCK, VIAL, LOADER] });
  if (!device) return;
  status.textContent = 'Checking the firmware and USB interface…';
  await verify();
  if (matches(device, LOADER, 6, 48, true)) {
    loader = device;
    stage = 2;
    status.textContent = 'Selected ' + (device.productName || 'USB loader') + ' (3554:F800). Confirm this is your Flow84 before installing.';
    return;
  }
  const stock = device.productName === NORMAL.product && matches(device, STOCK, RESET_REPORT_ID, 16);
  const vial = device.productName === 'Flow84 Vial' && matches(device, VIAL, 0, 32, true);
  if (stage || !(stock || vial)) throw new Error('Unexpected device. Check the keyboard model and switch.');
  await device.open();
  try {
    if (stock) await device.sendReport(RESET_REPORT_ID, RESET_DATA);
    else await device.sendReport(0, Uint8Array.from([11,70,56,52,...Array(28).fill(0)]));
    await delay(1100);
  } finally { await device.close().catch(() => {}); }
  stage = 1;
  status.textContent = 'Select the new USB device that appeared in update mode.';
}

async function install() {
  await loader.open();
  const io = transport(loader);
  try {
    bar.hidden = false;
    bar.value = 0;
    status.textContent = 'Erasing. Keep the keyboard connected…';
    await upload(io, reports, log, value => {
      bar.value = value;
      status.textContent = value === 1 ? 'Waiting for verification…' : 'Writing firmware · ' + Math.floor(value * 100) + '%';
    });
    stage = 3;
    status.textContent = 'Loader confirmed success. Wait for Flow84 Vial to reconnect, then open Vial to configure it.';
  } finally {
    io.dispose();
    await loader.close().catch(() => {});
  }
}

agree.onchange = refresh;
button.onclick = async () => {
  if (busy || button.disabled) return;
  busy = true;
  refresh();
  status.className = '';
  try {
    if (stage === 2) await install();
    else await select();
  } catch (e) {
    status.className = 'error';
    status.textContent = e.message + ' Check the cable and try again. If the loader is visible, select it directly.';
    log(status.textContent);
    stage = 0;
    loader = reports = undefined;
    bar.hidden = true;
  } finally {
    busy = false;
    refresh();
  }
};
window.addEventListener('beforeunload', event => {
  if (busy && stage === 2) { event.preventDefault(); event.returnValue = true; }
});
if (!navigator.hid) status.textContent = 'WebHID unavailable. Open this page in desktop Chrome or Edge over HTTPS.';
refresh();

// These previews never send keyboard input or talk to WebHID.
const examples = {
  bt: $('example').textContent,
  os: 'Fn + N selects Windows. Fn + M selects Mac. USB can also switch automatically.',
  nav: 'Hold Fn and use W, A, S or D to move the cursor without leaving the letter keys.',
  light: 'Fn + F5 or F6 adjusts brightness. Fn + Left changes the RGB effect, Fn + Right the hue.'
};
const illustration = $('board').getAttribute('src');
const modes = document.querySelectorAll('[data-mode]');
for (const mode of modes) mode.onclick = () => {
  for (const other of modes) other.setAttribute('aria-pressed', String(mode === other));
  drawBoard();
  $('board').alt = 'Flow84 with ' + mode.textContent + ' shortcuts highlighted';
  $('example').textContent = examples[mode.dataset.mode];
};

function drawBoard() {
  const active = document.querySelector('[data-mode][aria-pressed=true]');
  const suffix = document.documentElement.dataset.theme === 'dark' ? '-dark' : '';
  $('board').src = illustration + '#' + active.dataset.mode + suffix;
}
function setTheme(dark) {
  document.documentElement.dataset.theme = dark ? 'dark' : 'light';
  $('theme').setAttribute('aria-pressed', String(dark));
  document.querySelector('meta[name=theme-color]').content = dark ? '#191c24' : '#f5f6f8';
  drawBoard();
}
try { setTheme(localStorage.getItem('flow84-theme') === 'dark'); } catch {}
$('theme').onclick = () => {
  setTheme(document.documentElement.dataset.theme !== 'dark');
  try { localStorage.setItem('flow84-theme', document.documentElement.dataset.theme); } catch {}
};

const cap = $('cap');
let started = null, holdTimer;
function preview(value, hint) {
  $('output').textContent = value;
  $('demoHint').textContent = hint;
}
function press() {
  if (started !== null) return;
  started = performance.now();
  cap.classList.add('down');
  holdTimer = setTimeout(() => preview('Ctrl', 'Held for Control.'), 200);
}
function release(cancel = false) {
  if (started === null) return;
  clearTimeout(holdTimer);
  cap.classList.remove('down');
  if (cancel) preview('Tap or hold', 'Try the Caps Lock key.');
  else if (performance.now() - started < 200) preview('Esc', 'Tapped for Escape.');
  else preview('Ctrl', 'Held for Control.');
  started = null;
}
cap.onpointerdown = e => {
  if (!e.isPrimary || e.button !== 0) return;
  cap.setPointerCapture(e.pointerId);
  press();
};
cap.onpointerup = e => { if (e.isPrimary) release(); };
cap.onpointercancel = cap.onblur = () => release(true);
cap.onkeydown = e => { if ([' ', 'Enter'].includes(e.key)) { e.preventDefault(); press(); } };
cap.onkeyup = e => { if ([' ', 'Enter'].includes(e.key)) release(); };
cap.onclick = e => { if (!e.detail && started === null) preview('Esc', 'Tapped for Escape.'); };
