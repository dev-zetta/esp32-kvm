import {useState} from 'react';
import {Archive, ArrowRight, Cable, Check, CircuitBoard, FileDown, FileUp, KeyRound, LockKeyhole, ShieldCheck, Wifi} from 'lucide-react';
import {newGroup, provision, roles, slots, validPreferences, validSsid} from './model';
import {decryptBackup, encryptBackup} from './backup';
import {explain, type Station} from './station';
import {Modal, PanelTitle} from './ui';

function BackupDialog({s, save, close}:{s:Station; save:boolean; close:()=>void}) {
  const [phrase,setPhrase] = useState('');
  const [again,setAgain] = useState('');
  const [error,setError] = useState('');
  const [busy,setBusy] = useState(false);
  async function submit() {
    setBusy(true);setError('');
    try {
      if (save) {
        const data = await encryptBackup({group:s.group,preferences:s.prefs},phrase);
        if (!await s.api.saveBackup(data)) return;
        s.success('Encrypted backup exported.');
      } else {
        const content = await s.api.loadBackup();
        if (!content) return;
        s.restore(await decryptBackup(content,phrase));
        s.success('Backup loaded into this session. Review settings before writing a board.');
      }
      close();
    } catch (reason) { setError(explain(reason)); }
    finally { setBusy(false); }
  }
  return <Modal title={save?'Export encrypted backup':'Restore backup'} onClose={close} busy={busy}>
    <form onSubmit={event=>{event.preventDefault(); void submit();}}>
      <p>{save ? (s.group ? 'Includes this session’s network keys and draft settings. Keep your passphrase safe. It cannot be recovered.' :
        'Includes draft settings only. Network keys are unavailable in this session.') :
        'Enter the passphrase and choose a backup file. This replaces the current session’s keys and draft settings. It does not write to a board.'}</p>
      <label>Backup passphrase<input type="password" autoComplete={save?'new-password':'current-password'} value={phrase} onChange={e=>setPhrase(e.target.value)}
        placeholder={save?'At least 12 characters':'Enter passphrase'} required minLength={12}/></label>
      {save && <label>Confirm passphrase<input type="password" autoComplete="new-password" value={again} onChange={e=>setAgain(e.target.value)} required/></label>}
      {save && again && again !== phrase && <p className="invalid">The passphrases do not match.</p>}
      {error && <p role="alert" className="invalid">{error}</p>}
      <div className="actions end"><button type="button" className="secondary" disabled={busy} onClick={close}>Cancel</button>
        <button className="primary" disabled={busy || phrase.length < 12 || (save && again !== phrase)}>
          <LockKeyhole/>{save?'Encrypt and save':'Choose file and restore'}</button></div>
    </form>
  </Modal>;
}

function CreateNetwork({s,close}:{s:Station;close:()=>void}) {
  const [next,setNext] = useState(newGroup);
  return <Modal title="Create a private network" onClose={close}>
    <p>Generate one shared Wi-Fi password and four independent receiver keys. Use the same backup for every board in this network.</p>
    <label>Network name<input value={next.ssid} maxLength={32} onChange={event=>setNext({...next,ssid:event.target.value})}/></label>
    {!validSsid(next.ssid) && <p className="invalid">Use 1–32 printable ASCII characters without outer spaces.</p>}
    {(s.group || s.status?.configured) && <div className="callout warn"><KeyRound/><span>New keys replace this session’s keys. Applying them to an existing network requires setting up the master and all receivers again.</span></div>}
    <div className="actions end">
      <button className="secondary" onClick={close}>Cancel</button>
      <button className="primary" disabled={!validSsid(next.ssid)} onClick={()=>{s.setGroup(next);close();s.success('Network created in memory. Export a backup before closing the app.');}}>Create network</button>
    </div>
  </Modal>;
}

export function Setup({s}:{s:Station}) {
  const {status, group, prefs, busy} = s;
  const [dialog,setDialog] = useState<'new'|'save'|'load'|'apply'>();
  const [slot,setSlot] = useState(status?.config?.slot || 1);
  const close = ()=>setDialog(undefined);
  const canWrite = group && status && status.role !== 'bluetooth' && validPreferences(prefs);
  return <>
    <section className="panel">
      <PanelTitle title="Board connection" icon={CircuitBoard} action="Firmware" onAction={()=>s.setView('Firmware')}/>
      <div className="padded">
        {status ? <>
          <div className="action-line">
            <div className="device-summary"><Cable/><strong>{roles[status.role]}</strong>
              <span className="tag">{status.configured || status.role==='bluetooth' ? 'Configured' : 'New board'}</span>
            </div>
            <span className="secondary-text">v{status.version}</span>
          </div>
          <dl className="facts">
            <div><dt>Device ID</dt><dd>{status.id}</dd></div>
            <div><dt>Serial port</dt><dd>{s.port}</dd></div>
            {status.config?.ssid && <div><dt>Current network</dt><dd>{status.config.ssid}</dd></div>}
            {status.role==='receiver' && !!status.config?.slot && <div><dt>Current slot</dt><dd>PC {status.config.slot}</dd></div>}
          </dl>
          {status.role==='bluetooth' && <p>This board only needs firmware. Wire the companion to the master, then connect to the master to pair peripherals.</p>}
        </> : <>
          <p>Connect one board using its USB-to-UART port. If the board is blank, install the correct role in Firmware first.</p>
          <button className="primary" onClick={()=>s.setView('Firmware')}>Install firmware<ArrowRight/></button>
        </>}
      </div>
    </section>
    <section className="panel">
      <PanelTitle title="Private network" icon={Wifi}/>
      <div className="padded">
        {group ? <div className="action-line">
          <div className="device-summary"><ShieldCheck/><strong>{group.ssid}</strong><span className="tag">Keys loaded</span></div>
          <button className="link" disabled={!!busy} onClick={()=>setDialog('new')}>Replace network</button>
        </div> : <>
          <p>For a new system, create one network. To add or replace a receiver, restore the original encrypted backup. Connected boards never reveal their keys.</p>
          <div className="actions">
            <button className="primary" disabled={!!busy} onClick={()=>setDialog('new')}><KeyRound/>Create network</button>
            <button className="secondary" disabled={!!busy} onClick={()=>setDialog('load')}><FileUp/>Restore backup</button>
          </div>
        </>}
        {group && <>
          <p>Write these keys to the master and one receiver per computer. You can switch serial ports without losing the keys. Export a backup before closing the app.</p>
          {status?.role==='receiver' && <label>Assign this receiver to
            <select value={slot} onChange={e=>setSlot(Number(e.target.value))}>
              {slots.map(n=><option key={n} value={n}>PC {n} · {prefs.names[n-1]}</option>)}
            </select>
          </label>}
          {!status ? <p>Connect a master or receiver to continue.</p> : status.role !== 'bluetooth' &&
            <button className="primary" disabled={!canWrite || !!busy} onClick={()=>setDialog('apply')}>
              <ArrowRight/>Set up {status.role}</button>}
        </>}
      </div>
    </section>
    <section className="panel">
      <PanelTitle title="Backup and restore" icon={Archive}/>
      <div className="padded">
        <p>Back up your draft configuration{group ? ' and this session’s keys' : ' without network keys'} in an encrypted file. Bluetooth bonds stay on the companion.</p>
        <div className="actions">
          <button className="secondary" disabled={!!busy || !validPreferences(prefs)} onClick={()=>setDialog('save')}><FileDown/>Export backup</button>
          <button className="secondary" disabled={!!busy} onClick={()=>setDialog('load')}><FileUp/>Import backup</button>
        </div>
      </div>
    </section>
    {dialog==='new' && <CreateNetwork s={s} close={close}/>}
    {(dialog==='load'||dialog==='save') && <BackupDialog s={s} save={dialog==='save'} close={close}/>}
    {dialog==='apply' && status && group && <Modal title={'Set up ' + status.role + '?'} onClose={close}>
      <p>Write keys for <strong>{group.ssid}</strong> to <strong>{status.id}</strong>{status.role==='receiver' ? ' in slot '+slot : ' together with your draft configuration'}. The board will restart.</p>
      {status.configured && <div className="callout warn"><KeyRound/>This replaces the board’s current network credentials. All boards need matching keys.</div>}
      <div className="actions end"><button className="secondary" onClick={close}>Cancel</button>
      <button className="primary" onClick={()=>{
        close();
        void s.run('provision',async()=>{
          await s.send(provision(group,prefs,status.role,slot));
          s.success(roles[status.role] + ' configured. Keep this session open for the next board.');
        });
      }}><Check/>Write configuration</button></div>
    </Modal>}
  </>;
}
