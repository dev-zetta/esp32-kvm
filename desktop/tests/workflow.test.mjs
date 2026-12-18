import {test, before, after} from 'node:test';
import assert from 'node:assert/strict';
import {chromium} from 'playwright';
import {preview} from 'vite';
import {mkdir} from 'node:fs/promises';
import {join} from 'node:path';

let browser, server, origin;
const screenshots = process.env.KVM_SCREENSHOTS;
before(async()=>{
  server = await preview({preview:{host:'127.0.0.1',port:0,open:false},logLevel:'error'});
  origin = server.resolvedUrls.local[0];
  browser = await chromium.launch();
  if (screenshots) await mkdir(screenshots,{recursive:true});
});
after(async()=>{ await browser?.close(); await server?.close(); });

async function pageFor(t) {
  const page = await browser.newPage({viewport:{width:1180,height:800}});
  const errors = [];
  page.on('pageerror',err=>errors.push(err.message));
  page.setDefaultTimeout(5000);
  t.after(async()=>{ await page.close(); assert.deepEqual(errors,[]); });
  await page.route('**/*',route=>route.request().url().startsWith(origin) ? route.continue() : route.abort());
  return page;
}
const button = (page,name) => page.getByRole('button',{name,exact:true});
const click = (page,name) => button(page,name).click();
const shown = (page,label) => page.getByText(label,{exact:true}).first().waitFor();
async function capture(page,file) {
  if (screenshots) {
    await page.evaluate(()=>document.fonts.ready);
    await page.screenshot({path:join(screenshots,file+'.png'),fullPage:true});
  }
}
test('demo routing, settings, Bluetooth pairing, encrypted backup, receiver setup and recovery',async t=>{
  const page = await pageFor(t);
  await page.goto(origin);
  await shown(page,'Demo mode · Simulated hardware');
  await shown(page,'Workstation');
  await capture(page,'overview');
  await click(page,'Switch to Laptop');
  assert.equal(await button(page,'Switch to Laptop').getAttribute('aria-pressed'),'true');
  await click(page,'Configuration');
  await capture(page,'configuration');
  await page.getByLabel('Computer 2 name').fill('Notebook');
  await click(page,'Move PC 2 up');
  await page.getByLabel('Trigger key').selectOption('69');
  await page.getByLabel('Double-tap interval (ms)').fill('200');
  await click(page,'Save to master');
  await shown(page,'Verified the saved settings on the master.');
  await click(page,'Overview');
  await button(page,'Switch to Notebook').waitFor();
  await shown(page,'F12');
  await click(page,'Bluetooth');
  await click(page,'Scan for devices');
  await click(page,'Pair');
  await shown(page,'582104');
  await capture(page,'pair');
  await click(page,'Confirm match');
  await click(page,'Forget Desk Keyboard');
  await click(page,'Forget device');
  await page.getByText('Desk Keyboard').waitFor({state:'hidden'});
  await click(page,'Board setup');
  await click(page,'Create network');
  await page.getByLabel('Network name').fill('SharedRoom');
  await page.getByRole('dialog').getByRole('button',{name:'Create network'}).click();
  await capture(page,'setup');
  await click(page,'Set up master');
  await click(page,'Write configuration');
  await shown(page,'Master configured. Keep this session open for the next board.');
  await click(page,'Export backup');
  await page.getByLabel('Backup passphrase').fill('demo backup phrase');
  await page.getByLabel('Confirm passphrase').fill('demo backup phrase');
  const [backup] = await Promise.all([page.waitForEvent('download'),click(page,'Encrypt and save')]);
  const path = await backup.path();
  await click(page,'Import backup');
  await page.getByLabel('Backup passphrase').fill('demo backup phrase');
  const [chooser] = await Promise.all([page.waitForEvent('filechooser'),click(page,'Choose file and restore')]);
  await chooser.setFiles(path);
  await shown(page,'Backup loaded into this session. Review settings before writing a board.');
  await page.getByLabel('Serial port',{exact:true}).selectOption('Demo · Blank S3');
  await click(page,'Connect');
  await page.getByRole('alert').waitFor();
  await click(page.getByRole('navigation'),'Firmware');
  await click(page,'Identify board');
  await page.getByRole('button',{name:/Receiver esp32s3/i}).click();
  await capture(page,'firmware');
  await click(page,'Simulate flash');
  await click(page,'Cancel');
  await click(page,'Simulate flash');
  await click(page,'Start simulation');
  await click(page,'Reconnect and verify');
  await page.getByLabel('Assign this receiver to').selectOption('3');
  await click(page,'Set up receiver');
  await click(page,'Write configuration');
  await shown(page,'Receiver configured. Keep this session open for the next board.');
  await shown(page,'PC 3');
  assert.deepEqual(await page.evaluate(()=>[localStorage.length,sessionStorage.length]),[0,0]);
});
test('minimum desktop size and narrow layouts keep all app screens reachable',async t=>{
  const page = await pageFor(t);
  await page.goto(origin);
  await shown(page,'Workstation');
  for (const width of [820,390]) {
    await page.setViewportSize({width,height:600});
    for (const name of ['Overview','Firmware','Configuration','Board setup','Bluetooth']) {
      await click(page,name);
      await page.getByRole('heading',{name,exact:true}).waitFor();
      const scrollWidth = await page.evaluate(()=>document.documentElement.scrollWidth);
      assert.equal(scrollWidth, width,name+' at '+width);
      if (name==='Overview') await capture(page,name+'-'+width);
    }
  }
});
test('native IPC contract checks identity, sends a partial edit once and verifies after a transient reboot',async t=>{
  const page = await pageFor(t);
  await page.addInitScript(()=>{
    window.isTauri = true;
    const mock = window.boardFixture = {
      id:'aabbccddeeff', restarting:false, writes:[], releases:0,
      config:{names:['Office','Studio','Home','Spare'], order:[1,2,3,4], tapMs:400, trigger:71, slot:0, ssid:'KVM-test'},
    };
    window.__TAURI_INTERNALS__ = {invoke:async(cmd,args)=>{
      if (cmd==='list_ports') return [{path:'test-bridge',description:'Test bridge'}];
      if (cmd==='release_port') { mock.releases++; return; }
      if (cmd!=='serial_request' || args.port!=='test-bridge') throw new Error('Unexpected native call');
      if (mock.restarting) { mock.restarting = false; throw new Error('Temporary serial disconnect'); }
      const result = {ok:true, role:'master', id:mock.id, version:'0.1.0', configured:true,
        config:mock.config, usb:true, btConnected:true, active:1, online:[2],
        bt:{pairing:false,devices:[{address:'02:10:21:43:65:87',name:'Keys',transport:'ble',bonded:true,connected:false}]}};
      if (args.request.cmd === 'configure') {
        mock.writes.push(args.request.config);
        mock.config = {...mock.config,...args.request.config};
        mock.restarting = true;
        return {...result,config:mock.config,restarting:true};
      }
      return result;
    }};
  });
  await page.goto(origin);
  await click(page,'Connect');
  await shown(page,'PC 1 is offline. Input is paused.');
  assert.equal(await button(page,'Switch to Office').isDisabled(),true);
  assert.equal(await button(page,'Switch to Studio').isDisabled(),false);
  await click(page,'Bluetooth');
  await button(page,'Reconnect').waitFor();
  await click(page,'Configuration');
  await page.getByLabel('Computer 1 name').fill('Main PC');
  await click(page,'Save to master');
  await shown(page,'Verified the saved settings on the master.');
  const writes = await page.evaluate(()=>window.boardFixture.writes);
  assert.deepEqual(writes,[{names:['Main PC','Studio','Home','Spare'],trigger:71,tapMs:400,order:[1,2,3,4]}]);
  await page.getByLabel('Computer 1 name').fill('Replacement');
  await page.evaluate(()=>{window.boardFixture.id='ffffffffffff';});
  await click(page,'Save to master');
  await page.getByRole('alert').getByText(/board changed/).waitFor();
  assert.equal(await page.evaluate(()=>window.boardFixture.writes.length),1);
});
