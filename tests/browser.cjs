// Run with Playwright and a local Chrome. All HID interfaces are simulated.
const {chromium} = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const factory = 'local/CompxUpgradeBinFile.bin';
const modes = ['stock','vial','loader','wrong','broken','unsupported','bad-bin','blocked'];
if (fs.existsSync(factory)) modes.push('restore','retry','wrong-source');
if(process.env.TEST_REMOTE_STOCK) modes.push('remote');
const url = process.argv[2] || 'http://127.0.0.1:8098/';
(async () => {
  const browser = await chromium.launch({channel:'chrome'});
  try {
    for(const mode of modes){
      const page = await browser.newPage({viewport:{width:['vial','restore'].includes(mode)?390:1280,height:940}});
      const errors = [];
      page.on('pageerror', e => errors.push(e.message));
      await page.addInitScript(mode => {
        if (mode === 'broken') {
          const fetch = window.fetch.bind(window);
          window.fetch = (url, opts) => String(url).startsWith('data:application/octet-stream')
            ? Promise.resolve(new Response('broken')) : fetch(url, opts);
        }
        window.sent = [];
        let requests = 0;
        window.writes = 0;
        window.resets = 0;
        const hid = {requestDevice: async ({filters}) => {
          if (['retry','restore','remote'].includes(mode) && (filters.length!==1 ||
              filters[0].vendorId !== (requests || mode==='retry' ? 0x3554 : 0x1209))) throw Error('filters');
          const boot = requests++ || mode === 'loader' || mode === 'retry';
          if (requests === 2 && ['vial','restore'].includes(mode)) throw Error('Loader selection failed');
          const vial = ['vial','restore','bad-bin','remote','blocked'].includes(mode);
          const reportId = boot ? 6 : vial ? 0 : 8;
          const items = [{reportCount: boot ? 48 : vial ? 32 : 16, reportSize:8}];
          const reports = [{reportId,items}];
          let receive;
          return [{
            vendorId: boot ? 0x3554 : vial ? 0x1209 : 0x05ac, productId: boot ? 0xf800 : vial ? 2 : 0x024f,
            productName: mode==='wrong' ? 'Other' : vial ? 'Flow84 Vial' : 'Flow84@Lofree',
            collections:[{usagePage:boot||!vial?0xff02:0xff60,usage:boot||!vial?2:0x61,inputReports:reports,outputReports:reports}],
            open: async()=>{}, close: async()=>{},
            addEventListener:(_,fn)=>receive=fn, removeEventListener:()=>receive=null,
            async sendReport(id, data) {
              if(id!==reportId) throw Error('report ID');
              if(!boot) {
                if(vial ? data[0]!==11 || data[4]!==Number(mode!=='vial') || data.length!==32 || data.slice(1,4).join()!=='70,56,52' : data[0]!==13) throw Error('reset');
                window.resets++;
                return;
              }
              if(['retry','restore','remote'].includes(mode)) window.sent.push(id,...data);
              window.writes++;
              const emit = a => receive({reportId:6,data:new DataView(Uint8Array.from(a).buffer)});
              const state = n => emit([91,181,n,1,...Array(44).fill(0)]);
              if(data[0]===176) state(2);
              else { emit(data); if(data[1]===193) {state(5);state(136);} }
            }
          }];
        }};
        Object.defineProperty(navigator,'hid',{value:mode==='unsupported'?undefined:hid});
      },mode);
      if(mode==='broken') await page.route('**/flow84.bin',r=>r.fulfill({body:'broken'}));
      if(mode==='blocked') await page.route('https://raw.githubusercontent.com/**',r=>r.abort());
      await page.goto(url);
      page.setDefaultTimeout(7500);
      assert.equal(await page.locator('#go').isDisabled(),true);
      assert.ok(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth && document.images[0].naturalWidth>0));
      if(['stock','vial'].includes(mode)) await page.screenshot({path:'local/'+mode+'.png',fullPage:true});
      if (mode === 'stock' || mode === 'vial') {
        await page.click('#theme');
        assert.equal(await page.evaluate(()=>localStorage.getItem('flow84-theme')), 'dark');
        assert.ok(await page.locator('#board').evaluate(el=>el.src.endsWith('#bt-dark')));
        for (const id of ['os','nav','light','bt']) {
          await page.click('[data-mode="'+id+'"]');
          assert.ok(await page.locator('#board').evaluate(el=>el.decode().then(()=>el.naturalWidth>0)));
          assert.equal(await page.locator('[data-mode][aria-pressed=true]').getAttribute('data-mode'), id);
          if (id === 'nav') await page.locator('figure').screenshot({path:'local/nav-'+mode+'.png'});
        }
        await page.click('#theme');
        assert.ok(await page.locator('#board').evaluate(el=>el.src.endsWith('#bt')));
        await page.click('#cap');
        assert.equal(await page.textContent('#output'),'Esc');
        await page.click('#cap',{delay:350});
        assert.equal(await page.textContent('#output'),'Ctrl');
        assert.ok(await page.locator('#go').isDisabled());
        assert.equal(await page.evaluate(()=>window.resets+window.writes),0);
      }
      const restore = ['restore','retry','remote','wrong-source','bad-bin','blocked'].includes(mode);
      if (restore) {
        await page.check('#agree');
        await page.selectOption('#target','stock');
        assert.ok(await page.isDisabled('#go'));
        if (mode==='retry') await page.check('#retry');
        if (mode==='bad-bin') {
          await page.setInputFiles('#file',{name:'wrong.bin',mimeType:'application/octet-stream',buffer:Buffer.alloc(148336)});
        } else if (!['remote','blocked'].includes(mode)) await page.setInputFiles('#file',factory);
        if(mode==='restore') await page.locator('.action').screenshot({path:'local/stock-card.png'});
      }
      await page.check('#agree');
      if(mode==='unsupported') assert.ok(await page.locator('#go').isDisabled());
      else {
        await page.click('#go');
        if(['wrong','broken','bad-bin','blocked','wrong-source'].includes(mode)) {
          await page.waitForSelector('#status.error');
          assert.ok(await page.isDisabled('#go'));
          if(mode==='bad-bin') assert.match(await page.textContent('#status'),/verification failed/);
          if(mode==='blocked') assert.match(await page.textContent('#status'),/Cannot download/);
          if(mode==='wrong-source') assert.match(await page.textContent('#status'),/Unexpected device/);
        }
        else {
          if (['vial','restore'].includes(mode)) {
            await page.getByText('Choose bootloader',{exact:true}).click();
            await page.waitForSelector('#status.error');
            assert.match(await page.textContent('#status'), /Choose the bootloader again/);
            assert.ok(await page.isDisabled('#target'));
            assert.ok(await page.isDisabled('#go'));
            assert.equal(await page.evaluate(()=>window.resets),1);
            assert.equal(await page.evaluate(()=>window.writes),0);
            await page.check('#agree');
          }
          if(mode!=='loader' && mode!=='retry') await page.getByText('Choose bootloader',{exact:true}).click();
          assert.equal(await page.evaluate(()=>window.writes),0);
          await page.waitForSelector('.steps li:last-child[aria-current=step]');
          assert.ok(await page.isDisabled('#target'));
          await page.getByRole('button',{name:restore?'Restore stock v2.52':'Install firmware',exact:true}).click();
          await page.waitForSelector('text=Upload complete');
          if(restore) {
            assert.match(await page.textContent('#status'), /v2.52 upload/);
            const sha = await page.evaluate(async()=>Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',new Uint8Array(window.sent))), x=>x.toString(16).padStart(2,'0')).join(''));
            assert.equal(sha,'e0773c09ef14ad671ec57e332a6fae445b7df7510c0db315cc55995948481d7c');
          }
        }
      }
      assert.equal(await page.evaluate(()=>window.writes),['stock','vial','loader'].includes(mode)?1983:['restore','retry','remote'].includes(mode)?4381:0);
      assert.equal(await page.evaluate(()=>window.resets),['stock','vial','restore','remote'].includes(mode)?1:0);
      assert.deepEqual(errors,[]);
      console.log(mode,'OK');
      await page.close();
    }
  } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
