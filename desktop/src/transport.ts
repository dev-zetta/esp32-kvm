import { invoke, isTauri } from '@tauri-apps/api/core';
import { listen } from '@tauri-apps/api/event';
import { defaults, type Command, type Firmware, type Port, type Probe, type Role, type Status } from './model';

export const native = isTauri();
export type FlashProgress = (pct: number) => void;

export const desktop = {
  ports: () => invoke<Port[]>('list_ports'),
  release: () => invoke<void>('release_port'),
  catalog: (directory: string | null) => invoke<Firmware[]>('firmware_catalog', {directory}),
  chooseDirectory: () => invoke<string | null>('choose_directory'),
  probe: (port: string) => invoke<Probe>('probe', {port}),
  async flash(port: string, role: Role, directory: string | null, onProgress: FlashProgress) {
    const stop = await listen<{port:string; percent:number}>('flash-progress', event => {
      if (event.payload.port === port) onProgress(event.payload.percent);
    });
    try { return await invoke<Probe>('flash', {port, role, directory}); }
    finally { stop(); }
  },
  request: (port: string, request: Command) => invoke<Status>('serial_request', {port, request}),
  saveBackup: (content: string) => invoke<boolean>('save_backup', {content}),
  loadBackup: () => invoke<string | null>('load_backup'),
};
export type Transport = typeof desktop;

// This adapter owns simulated state exclusively. No connection to Tauri or hardware.
export function simulation(): Transport {
  const hardware = [
    {path:'Demo · Master', description:'ESP32-S3'},
    {path:'Demo · Receiver', description:'ESP32-S3'},
    {path:'Demo · Bluetooth', description:'ESP32'},
    {path:'Demo · Blank S3', description:'ESP32-S3'},
  ];
  const catalog: Firmware[] = [
    {role:'master', chip:'esp32s3', flash_mb:16, version:'0.1.0'},
    {role:'receiver', chip:'esp32s3', flash_mb:16, version:'0.1.0'},
    {role:'bluetooth', chip:'esp32', flash_mb:4, version:'0.1.0'},
  ];
  const config = {...defaults(), names:['Workstation', 'Laptop', 'Computer 3', 'Computer 4'], slot:0, ssid:'KVM-2B81E4'};
  const bt: NonNullable<Status['bt']> = {
    pairing:false, devices:[
      {address:'02:00:00:00:00:01', name:'Travel Mouse', transport:'ble', bonded:true, connected:true},
    ],
  };
  const shared = {ok:true, version:'0.1.0', configured:true};
  const boards: (Status | null)[] = [
    {...shared, role:'master', id:'SIM-001', config, online:[1, 2], active:1, usb:true, btConnected:true, bt},
    {...shared, role:'receiver', id:'SIM-002', config:{...config,slot:2}, rssi:-48,usb:true},
    {...shared, role:'bluetooth', id:'SIM-003', bt},
    null,
  ];
  const index = (port: string) => hardware.findIndex(item => item.path === port);
  const probe = async (port: string) => {
    const i = index(port);
    return {chip: i === 2 ? 'esp32' : 'esp32s3', flash_mb:i === 2 ? 4 : 16, mac:'02:00:00:00:00:0' + (i+1)};
  };
  return {
    ports: async () => hardware, release: async () => {},
    catalog: async () => catalog,
    probe, chooseDirectory: async () => null,
    async flash(port, role, _directory, onProgress) {
      const i = index(port);
      const old = boards[i];
      for (let p = 0; p <= 100; p += 10) {
        await new Promise(resolve => setTimeout(resolve, 55));
        onProgress(p);
      }
      if (old?.role !== role) boards[i] = { ...shared, configured:role === 'bluetooth', role, id:'SIM-00'+(i+1) };
      return probe(port);
    },
    async request(port, request) {
      const board = boards[index(port)];
      if (!board) throw new Error('No firmware detected. Open Firmware to install a board image.');
      if (request.cmd === 'select') {
        if (!board.online?.includes(request.slot)) throw new Error('This receiver is offline.');
        board.active = request.slot;
      }
      if (request.cmd === 'configure') {
        const {ssid, names, order, trigger, tapMs, slot} = request.config;
        const old = board.config ?? config;
        board.config = {
          ssid:ssid ?? old.ssid, names:names ?? old.names, order:order ?? old.order,
          trigger:trigger ?? old.trigger, tapMs:tapMs ?? old.tapMs, slot:slot ?? old.slot,
        };
        board.configured = true;
        if (board.role === 'master') { board.online ??= []; board.active ??= 0; }
      }
      if (request.cmd === 'bt') {
        const device = bt.devices.find(d => d.address === request.address);
        switch (request.action) {
          case 'scan':
            bt.pairing = true;
            if (!bt.devices.some(d => d.transport === 'classic'))
              bt.devices.push({address:'02:00:00:00:00:02',name:'Desk Keyboard',transport:'classic',bonded:false,connected:false});
            break;
          case 'pair':
            if (device?.bonded) { device.connected = true; break; }
            bt.passkey = '582104'; bt.address = request.address; bt.needsConfirm = true;
            break;
          case 'confirm': {
            const target = bt.devices.find(d => d.address === bt.address);
            if (target && request.confirm) { target.bonded = true; target.connected = true; }
            bt.pairing = false; delete bt.address; delete bt.passkey; delete bt.needsConfirm;
            break;
          }
          case 'cancel':
            bt.pairing = false; delete bt.address; delete bt.passkey; delete bt.needsConfirm;
            break;
          case 'forget':
            if (device) bt.devices.splice(bt.devices.indexOf(device),1);
            break;
        }
      }
      return structuredClone(board);
    },
    async saveBackup(content) {
      if (native) return desktop.saveBackup(content);
      const anchor = document.createElement('a');
      anchor.download = 'kvm-demo.json';
      anchor.href = URL.createObjectURL(new Blob([content], {type:'application/json'}));
      anchor.click();
      setTimeout(() => URL.revokeObjectURL(anchor.href), 5000);
      return true;
    },
    loadBackup: () => native ? desktop.loadBackup() : new Promise((resolve,reject) => {
      const input = document.createElement('input');
      input.type = 'file';
      input.accept = '.json';
      input.oncancel = () => resolve(null);
      input.onchange = () => {
        const file = input.files?.[0];
        if (!file) return resolve(null);
        if (file.size > 32768) return reject(new Error('Select a KVM backup file under 32 KB.'));
        file.text().then(resolve,reject);
      };
      input.click();
    }),
  };
}
