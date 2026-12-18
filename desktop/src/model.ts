export type Role = 'master' | 'receiver' | 'bluetooth';
export const roles: Record<Role, string> = { master: 'Master', receiver: 'Receiver', bluetooth: 'Bluetooth companion' };
export const slots = [1, 2, 3, 4];
export const triggers = new Map<number, string>([
  [71, 'Scroll Lock'], [72, 'Pause'], [101, 'Menu'], [69, 'F12'],
  ...Array.from({ length: 12 }, (_, i): [number, string] => [104 + i, 'F' + (i + 13)]),
]);
export type Port = { path: string; description: string };
export type Firmware = { role: Role; chip: string; version: string; flash_mb: number };
export type Probe = { chip: string; flash_mb: number; mac: string };
export type Preferences = { names: string[]; trigger: number; tapMs: number; order: number[] };
export type Config = Preferences & { slot: number; ssid: string };
export type Group = { ssid: string; password: string; keys: string[] };
export type BluetoothDevice = {
  address: string; name: string; transport: 'classic' | 'ble'; bonded: boolean; connected: boolean;
};
export type BluetoothStatus = {
  pairing: boolean; devices: BluetoothDevice[]; passkey?: string; address?: string; needsConfirm?: boolean; error?: string;
};
export type Status = {
  ok: boolean; role: Role; id: string; version: string; configured: boolean;
  config?: Config; active?: number; online?: number[]; usb?: boolean; rssi?: number; bt?: BluetoothStatus; btConnected?: boolean; restarting?:boolean; error?: string;
};
export type Command =
  | { cmd: 'status' }
  | { cmd: 'select'; slot: number }
  | { cmd: 'configure'; config: Partial<Config & Group> }
  | { cmd: 'bt'; action: 'scan' | 'pair' | 'confirm' | 'forget' | 'cancel'; address?: string; confirm?: boolean };
export type Backup = { group: Group | null; preferences: Preferences };
export function defaults(): Preferences {
  return { names: slots.map(s => 'Computer ' + s), trigger: 71, tapMs: 400, order: [...slots] };
}
export function preferencesOf(config?: Preferences): Preferences {
  if (!config) return defaults();
  const { names, trigger, tapMs, order } = config;
  return { names, trigger, tapMs, order };
}
export function validName(name: unknown): name is string {
  return typeof name === 'string' && name.trim() !== '' && !/[\x00-\x1f\x7f]/.test(name) && new TextEncoder().encode(name).length <= 24;
}
export function validPreferences(value: Preferences) {
  return !!value && Array.isArray(value.names) && value.names.length === 4 && value.names.every(validName)
    && Array.isArray(value.order) && value.order.length === 4 && slots.every(s => value.order.includes(s))
    && triggers.has(value.trigger) && Number.isInteger(value.tapMs) && value.tapMs >= 100 && value.tapMs <= 1000;
}
export function validSsid(name: string) { return /^[ -~]{1,32}$/.test(name) && name.trim() === name; }
function randomHex(bytes: number) {
  return Array.from(crypto.getRandomValues(new Uint8Array(bytes)), n => n.toString(16).padStart(2, '0')).join('');
}
export function newGroup(): Group {
  return { ssid: 'KVM-' + randomHex(3).toUpperCase(), password: randomHex(16), keys: slots.map(() => randomHex(32)) };
}
export function provision(group: Group, prefs: Preferences, role: Role, slot: number): Command {
  if (role === 'bluetooth' || !slots.includes(slot) || !validSsid(group.ssid) || !validPreferences(prefs))
    throw new Error('Review the selected board and network settings.');
  const { ssid, password, keys } = group;
  return { cmd: 'configure', config: role === 'master'
    ? { ssid, password, keys, ...preferencesOf(prefs) }
    : { ssid, password, keys: [keys[slot - 1]], slot } };
}
