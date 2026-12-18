import { validPreferences, validSsid, type Backup } from './model.ts';

const encoder = new TextEncoder();
const format = 'esp32-kvm-v1';
const b64 = (bytes: Uint8Array) => btoa(String.fromCharCode(...bytes));
const bytes = (value: string) => Uint8Array.from(atob(value), c => c.charCodeAt(0));
async function keyFor(phrase: string, salt: Uint8Array<ArrayBuffer>) {
  const raw = await crypto.subtle.importKey('raw', encoder.encode(phrase), 'PBKDF2', false, ['deriveKey']);
  return crypto.subtle.deriveKey({name:'PBKDF2', salt, iterations:600000, hash:'SHA-256'}, raw,
    {name:'AES-GCM', length:256}, false, ['encrypt', 'decrypt']);
}

export async function encryptBackup(backup: Backup, phrase: string): Promise<string> {
  if (phrase.length < 12) throw new Error('Use a passphrase of at least 12 characters.');
  const salt = crypto.getRandomValues(new Uint8Array(16));
  const iv = crypto.getRandomValues(new Uint8Array(12));
  const encrypted = await crypto.subtle.encrypt({ name:'AES-GCM', iv, additionalData:encoder.encode(format) },
    await keyFor(phrase, salt), encoder.encode(JSON.stringify(backup)));
  return JSON.stringify({format, salt:b64(salt), iv:b64(iv), encrypted:b64(new Uint8Array(encrypted))});
}

export async function decryptBackup(input: string, phrase: string): Promise<Backup> {
  if (input.length > 32768) throw new Error('This file is too large to be a KVM backup.');
  try {
    const file = JSON.parse(input);
    if (file.format !== format) throw new Error();
    const iv = bytes(file.iv);
    const salt = bytes(file.salt);
    if (iv.length !== 12 || salt.length !== 16) throw new Error();
    const plaintext = await crypto.subtle.decrypt({ name:'AES-GCM', iv, additionalData:encoder.encode(format) },
      await keyFor(phrase, salt), bytes(file.encrypted));
    const {group, preferences}: Backup = JSON.parse(new TextDecoder().decode(plaintext));
    if (!validPreferences(preferences) || (group !== null && (!group || !validSsid(group.ssid)
      || !/^[a-f0-9]{32}$/.test(group.password) || !Array.isArray(group.keys) || group.keys.length !== 4
      || new Set(group.keys).size !== 4 || !group.keys.every(k => /^[a-f0-9]{64}$/.test(k))))) throw new Error();
    const { names, order, trigger, tapMs } = preferences;
    return {group, preferences:{ names, order, trigger, tapMs }};
  } catch {
    throw new Error('Could not unlock this backup. Check the file and passphrase.');
  }
}
