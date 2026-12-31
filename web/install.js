import { STOCK_SHA256, BOOT, NORMAL, RESET_DATA, RESET_REPORT_ID, buildReports, sha256Hex, upload } from './flasher-core.js';

const digest = '8ebe4e7072fa298cab08a64838607ea897945f125aca13f201dca2c9d67d8e7f';
const VIAL = { vendorId: 0x1209, productId: 2, usagePage: 0xff60, usage: 0x61 };
const STOCK = { vendorId: NORMAL.vendorId, productId: NORMAL.productId, usagePage: NORMAL.usagePage, usage: NORMAL.usage };
const LOADER = { ...BOOT, usagePage: 0xff02, usage: 2 };
const $ = id => document.getElementById(id);
const button = $('go'), agree = $('agree'), status = $('status'), bar = $('progress');
const log = message => { $('log').textContent += message + '\n'; };
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
let stage = 0, busy = false, loader, reports;
const target = $('target'), file = $('file'), retry = $('retry');
const normalConsent = $('consent').textContent, normalInfo = $('imageInfo').innerHTML;
const initialStatus = status.textContent;
let restoring = false;
function changeTarget() {
  restoring = target.value === 'stock';
  $('factory').hidden = !restoring;
  $('beta').hidden = restoring;
  $('digest').textContent = restoring ? STOCK_SHA256 : digest;
  if (restoring) $('imageInfo').textContent = 'Lofree OE915 v2.52 · 148,336 bytes';
  else $('imageInfo').innerHTML = normalInfo;
  $('consent').textContent = restoring
    ? 'My Flow84 originally ran v2.52. I saved my layout and accept pairing loss and the risk of a failed restore.'
    : normalConsent;
  retry.checked = false;
  file.value = '';
  resetConsent();
}
function resetConsent() {
  agree.checked = false;
  reports = undefined;
  status.className = '';
  status.textContent = !navigator.hid ? 'WebHID unavailable. Use desktop Chrome or Edge.'
    : restoring && retry.checked ? 'Only select the loader from the interrupted restore. A loader cannot clear Bluetooth settings.' : initialStatus;
  refresh();
}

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
  if (reports) return;
  let bytes;
  if (restoring) {
    const local = file.files[0];
    if (local) {
      if (local.size !== 148336) throw new Error('Wrong file size. Select the original v2.52 BIN.');
      bytes = new Uint8Array(await local.arrayBuffer());
    } else {
      try {
        const response = await fetch($('source').href, {credentials:'omit', signal:AbortSignal.timeout(15000)});
        if (!response.ok) throw new Error();
        bytes = new Uint8Array(await response.arrayBuffer());
      } catch { throw new Error('Cannot download stock firmware. Select a saved v2.52 BIN.'); }
    }
    if (bytes.length !== 148336 || await sha256Hex(bytes) !== STOCK_SHA256)
      throw new Error('Stock verification failed. Only the original OE915 v2.52 BIN is accepted.');
  } else {
    const response = await fetch('flow84.bin', {cache: 'no-store'});
    if (!response.ok) throw new Error('Cannot download the firmware.');
    bytes = new Uint8Array(await response.arrayBuffer());
    if (bytes.length !== 71616 || await sha256Hex(bytes) !== digest)
      throw new Error('Firmware verification failed. Reload the page.');
  }
  reports = buildReports(bytes);
  log('Firmware checksum and container verified.');
}

function refresh() {
  document.querySelectorAll('.steps li').forEach((item, index) => {
    item.classList.toggle('done', index < stage);
    if (stage === index) item.setAttribute('aria-current', 'step');
    else item.removeAttribute('aria-current');
  });
  target.disabled = file.disabled = retry.disabled = busy || stage !== 0;
  agree.disabled = busy || stage === 3;
  button.disabled = busy || !agree.checked || stage === 3 || !navigator.hid;
  button.textContent = busy ? 'Working…' : [restoring && retry.checked ? 'Choose bootloader' : 'Choose keyboard', 'Choose bootloader', restoring ? 'Restore stock v2.52' : 'Install firmware', 'Upload complete'][stage];
}

async function select() {
  const loaderOnly = stage === 1 || (restoring && retry.checked);
  const filters = loaderOnly ? [LOADER] : restoring ? [VIAL] : [STOCK, VIAL, LOADER];
  const [device] = await navigator.hid.requestDevice({ filters });
  if (!device) return;
  status.textContent = 'Checking the firmware and USB interface…';
  await verify();
  if (matches(device, LOADER, 6, 48, true)) {
    if (restoring && !loaderOnly) throw new Error('Start the restore from Flow84 Vial.');
    loader = device;
    stage = 2;
    status.textContent = 'Selected ' + (device.productName || 'USB loader') + ' (3554:F800). Confirm this is your Flow84 before installing.';
    return;
  }
  const stock = device.productName === NORMAL.product && matches(device, STOCK, RESET_REPORT_ID, 16);
  const vial = device.productName === 'Flow84 Vial' && matches(device, VIAL, 0, 32, true);
  if (loaderOnly || !(vial || (!restoring && stock))) throw new Error('Unexpected device. Check the keyboard model and switch.');
  await device.open();
  try {
    if (stock) await device.sendReport(RESET_REPORT_ID, RESET_DATA);
    else await device.sendReport(0, Uint8Array.from([11,70,56,52,Number(restoring),...Array(27).fill(0)]));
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
    status.textContent = restoring
      ? 'Loader confirmed the v2.52 upload. Wait for the keyboard to restart, test USB typing and pair Bluetooth again.'
      : 'Loader confirmed success. Wait for Flow84 Vial to reconnect, then open Vial to configure it.';
  } finally {
    io.dispose();
    await loader.close().catch(() => {});
  }
}

target.onchange = changeTarget;
file.onchange = retry.onchange = resetConsent;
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
    if (stage === 1) {
      // The app has already handed off to the loader. Keep the verified image.
      status.textContent = e.message + ' Choose the bootloader again. The keyboard is already in update mode.';
    } else {
      status.textContent = e.message + (restoring
        ? ' If the board entered the loader during this restore, use the retry option.'
        : ' Check the cable and try again. If the loader is visible, select it directly.');
      stage = 0;
      loader = reports = undefined;
    }
    agree.checked = false;
    log(status.textContent);
    bar.hidden = true;
  } finally {
    busy = false;
    refresh();
  }
};
window.addEventListener('beforeunload', event => {
  if (busy && (stage === 2 || restoring)) { event.preventDefault(); event.returnValue = true; }
});
target.value = 'vial';
changeTarget();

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
