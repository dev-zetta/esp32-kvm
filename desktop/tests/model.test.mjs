import test from 'node:test';
import assert from 'node:assert/strict';
import {defaults, newGroup, provision, slots, validName, validPreferences, validSsid} from '../src/model.ts';
import {decryptBackup, encryptBackup} from '../src/backup.ts';

test('provisioning sends only the receiver’s own key and no master configuration',()=>{
  const group = newGroup();
  const master = provision(group,defaults(),'master',1);
  assert.deepEqual(master.config.keys,group.keys);
  assert.equal(new Set(group.keys).size,4);
  assert.match(group.password,/^[a-f0-9]{32}$/);
  for (const slot of slots) {
    const {config} = provision(group, defaults(),'receiver',slot);
    assert.deepEqual(config,{slot,ssid:group.ssid,password:group.password,keys:[group.keys[slot-1]]});
  }
  assert.throws(()=>provision(group,defaults(),'receiver',0));
  assert.throws(()=>provision(group,defaults(),'bluetooth',1));
});
test('input limits match firmware bytes, timing, shortcut whitelist and slot permutation',()=>{
  assert.equal(validSsid('KVM-001'),true);
  assert.equal(validSsid('Síť'),false);
  assert.equal(validName('Příliš žluťoučký'),true);
  assert.equal(validName('🐱'.repeat(7)),false);
  assert.equal(validName('x\x00y'),false);
  for (const bad of [{tapMs:99},{tapMs:1001},{tapMs:400.5},{trigger:228},{order:[4,3,2,2]},{names:['PC']}]) {
    assert.equal(validPreferences({...defaults(), ...bad}),false);
  }
  assert.equal(validPreferences({...defaults(),order:[3,4,1,2],trigger:115,tapMs:100}),true);
});
test('encrypted backups authenticate the settings, reject tampering and never carry plaintext',async()=>{
  const backup = {group:newGroup(),preferences:defaults()};
  const phrase = 'correct test passphrase';
  const content = await encryptBackup(backup,phrase);
  const data = JSON.parse(content);
  assert.equal(data.format,'esp32-kvm-v1');
  for (const secret of [backup.group.ssid,backup.group.password,...backup.group.keys,...backup.preferences.names]) {
    assert.equal(content.includes(secret),false);
  }
  assert.deepEqual(await decryptBackup(content,phrase),backup);
  await assert.rejects(decryptBackup(content,phrase+'?'));
  data.encrypted = (data.encrypted.startsWith('u') ? 'a':'u') + data.encrypted.slice(1);
  await assert.rejects(decryptBackup(JSON.stringify(data),phrase));
  await assert.rejects(decryptBackup('a'.repeat(32769),phrase));
  await assert.rejects(encryptBackup(backup,'tiny'));
});
