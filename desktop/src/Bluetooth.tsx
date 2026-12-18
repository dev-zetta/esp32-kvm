import {useState} from 'react';
import {Bluetooth as BluetoothIcon, BluetoothConnected, Check, Radio, Search, Trash2, TriangleAlert, X} from 'lucide-react';
import type {BluetoothDevice, Command} from './model';
import type {Station} from './station';
import {MissingBoard, Modal, PanelTitle} from './ui';

export function Bluetooth({s}:{s:Station}) {
  const [forget,setForget] = useState<BluetoothDevice>();
  const {status,busy} = s;
  if (!status || status.role==='receiver') return <MissingBoard master s={s}/>;
  const bt = status.bt;
  const unavailable = !bt || status.btConnected === false;
  const devices = bt?.devices ?? [];
  const send = (args:Omit<Extract<Command,{cmd:'bt'}>,'cmd'>)=>s.run('bt',()=>s.send({cmd:'bt', ...args}));
  return <>
    <section className="panel">
      <PanelTitle title="Device discovery" icon={Radio}/>
      <div className="padded">
        {unavailable ? <div className="callout warn"><TriangleAlert/><span>Bluetooth companion unavailable. Check power, the crossed UART connections and common ground.</span></div> :
          <div className="action-line">
            <p>{bt.pairing ? 'Pairing is open. Pick a device below or close the pairing window.' :
              'Put a keyboard or mouse in pairing mode, then scan for nearby Classic and BLE devices.'}</p>
            <button disabled={!!busy} className={bt.pairing?'secondary':'primary'} onClick={()=>send({action:bt.pairing?'cancel':'scan'})}>
              {bt.pairing ? <><X/>Stop pairing</> : <><Search/>Scan for devices</>}
            </button>
          </div>}
        {bt?.error && <div role="alert" className="callout warn"><TriangleAlert/>{bt.error}</div>}
        {!unavailable && (bt.passkey!=null || bt.needsConfirm) && <div className="passkey" role="status">
          <span className="eyebrow">{bt.address || 'Pairing request'}</span>
          {bt.passkey!=null && <strong>{String(bt.passkey).padStart(6,'0')}</strong>}
          {bt.needsConfirm ? <>
            <p>Only approve if this code matches the device you are pairing.</p>
            <div className="actions">
              <button className="secondary" disabled={!!busy} onClick={()=>send({action:'confirm',address:bt.address,confirm:false})}>Reject</button>
              <button className="primary" disabled={!!busy} onClick={()=>send({action:'confirm',address:bt.address,confirm:true})}><Check/>Confirm match</button>
            </div>
          </> : <p>Enter this code on the Bluetooth keyboard and press Enter.</p>}
        </div>}
      </div>
    </section>
    <section className="panel">
      <PanelTitle title="Peripherals" icon={BluetoothIcon}/>
      <div className="list">
        {!devices.length && <p className="empty">No peripherals reported.</p>}
        {devices.map(d=><div className="row bt-row" key={d.address + d.transport}>
          <div className="device-summary"><span className="source-icon">{d.connected ? <BluetoothConnected/> : <BluetoothIcon/>}</span>
            <div><strong>{d.name || 'Unnamed device'}</strong>
              <small>{d.transport==='classic'?'Classic':'BLE'} · {d.address}</small>
            </div>
          </div>
          <div className="actions">
            {d.bonded || d.connected ? <>
              <span className={d.connected ? 'tag':'secondary-text'}>{d.connected?'Connected':'Paired'}</span>
              {!d.connected && <button className="secondary" disabled={!!busy || unavailable || bt.pairing} onClick={()=>send({action:'pair', address:d.address})}>Reconnect</button>}
              <button className="icon-btn" disabled={!!busy || unavailable} aria-label={'Forget '+d.name} onClick={()=>setForget(d)}><Trash2/></button>
            </> : <button className="secondary" disabled={!!busy || unavailable || !bt.pairing || !!bt.address}
              onClick={()=>send({action:'pair', address:d.address})}>{bt?.address===d.address?'Pairing…':'Pair'}</button>}
          </div>
        </div>)}
      </div>
    </section>
    {forget && <Modal title="Forget this device?" onClose={()=>setForget(undefined)}>
      <p>Remove the bond for {forget.name || forget.address}. Pair it again to reconnect.</p>
      <div className="actions end">
        <button className="secondary" onClick={()=>setForget(undefined)}>Cancel</button>
        <button className="danger" onClick={()=>{void send({action:'forget',address:forget.address});setForget(undefined);}}>Forget device</button>
      </div>
    </Modal>}
  </>;
}
