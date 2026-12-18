import {ArrowRight, ArrowRightLeft, Bluetooth, Cable, Check, ChevronRight, CircuitBoard, Keyboard, Laptop, Monitor, Radio, Server, Usb, Wifi} from 'lucide-react';
import {roles, slots, triggers, type Status} from './model';
import type {Station} from './station';
import {Chip, PanelTitle} from './ui';

function Landing({s}: {s:Station}) {
  const role = s.status?.role;
  const ready = s.status?.configured;
  return <section className="panel landing">
    <div className="grid-bg"><Chip lit={!!role}/></div>
    <div className="padded">
      <span className="eyebrow">{role ? 'Board connected' : 'Getting started'}</span>
      <h2>{role ? roles[role] : 'Connect your first board'}</h2>
      {role ? <>
        <p>{!ready && role !== 'bluetooth' ? 'Finish board setup to join your private KVM network.'
          : role === 'bluetooth' ? 'Use the master’s UART connection to manage Bluetooth peripherals.'
          : 'Connect the master to view your network and switch computers.'}</p>
        <dl className="facts">
          <div><dt>Device ID</dt><dd>{s.status?.id}</dd></div>
          <div><dt>Firmware</dt><dd>{s.status?.version}</dd></div>
          {role==='receiver' && ready && <>
            <div><dt>Receiver</dt><dd>PC {s.status?.config?.slot}</dd></div>
            <div><dt>USB host</dt><dd>{s.status?.usb ? 'Connected' : 'Disconnected'}</dd></div>
            <div><dt>Signal</dt><dd>{s.status?.rssi ? s.status.rssi + ' dBm' : 'Unavailable'}</dd></div>
          </>}
        </dl></> :
        <p>Plug an ESP32 into its USB-to-UART port with a data cable. Select the serial port above to read a configured board, or install firmware on a blank one.</p>}
      <div className="actions">
        <button className="primary" onClick={()=>s.setView('Board setup')}>Board setup <ArrowRight/></button>
        <button className="secondary" onClick={()=>s.setView('Firmware')}><CircuitBoard/>Firmware</button>
      </div>
    </div>
  </section>;
}

function Route({s, status}:{s:Station; status:Status}) {
  const online = status.online ?? [];
  const visible = slots.slice(0,Math.max(2, ...online, status.active ?? 0));
  const names = status.config?.names ?? s.prefs.names;
  const bt = status.bt?.devices?.filter(d=>d.connected) ?? [];
  const connected = !!status.usb || bt.length > 0;
  const active = status.active && online.includes(status.active) ? status.active : 0;
  const select = (slot:number) => s.run('switch',async () => {
    await s.send({cmd:'select',slot});
    s.success('Switched to ' + names[slot-1] + '.');
  });
  return <section className="panel topology">
    <div className="panel-title">
      <h2><ArrowRightLeft/>Input routing</h2>
      <span className="network"><Wifi/>{status.config?.ssid || 'Private network'}</span>
    </div>
    <div className="diagram grid-bg" style={{'--receivers':visible.length} as React.CSSProperties}>
      <div className="sources">
        <div className="source"><span className="source-icon"><Usb/></span><div><strong>USB hub</strong><small>{status.usb ? 'Input detected' : 'No input'}</small></div></div>
        <div className="source"><span className="source-icon"><Bluetooth/></span><div><strong>Bluetooth</strong>
          <small>{status.btConnected === false ? 'No companion' : bt.length + ' connected'}</small></div></div>
      </div>
      <svg className="paths incoming" viewBox="0 0 100 200" preserveAspectRatio="none" aria-hidden="true">
        <path className={status.usb ? 'live' : ''} d="M0 50H23C61 50 39 100 78 100H100"/>
        <path className={bt.length ? 'live' : ''} d="M0 150H23C61 150 39 100 78 100H100"/>
      </svg>
      <div className="master"><Chip lit={connected}/><strong>Master</strong><small>ESP32-S3</small></div>
      <svg className="paths outgoing" viewBox="0 0 100 200" preserveAspectRatio="none" aria-hidden="true">
        {visible.map((slot,i)=>{
          const y = 200 * (i + .5)/visible.length;
          return <path key={slot} className={slot===active ? 'live' : ''} d={`M0 100 H18 C60 100 40 ${y} 78 ${y} H100`}/>;
        })}
      </svg>
      <div className="destinations">
        {visible.map(slot => {
          const selected = active === slot;
          const isOnline = online.includes(slot);
          const Device = slot === 2 ? Laptop : Monitor;
          return <button key={slot} className={'destination' + (selected ? ' active' : '')}
            disabled={!!s.busy || !isOnline || selected} aria-pressed={selected}
            onClick={()=>select(slot)} aria-label={'Switch to ' + names[slot-1]}>
            <Device/>
            <span className="device-name"><strong>{names[slot-1]}</strong><small>PC {slot} · {isOnline ? 'Online' : 'Offline'}</small></span>
            {selected ? <span className="active-tag"><Check/> Active</span> : isOnline && <ChevronRight className="switch-arrow"/>}
          </button>;
        })}
      </div>
    </div>
    <div className="routing-caption">
      <span className={active ? 'dot' : 'dot muted-dot'}/>
      <span>{active ? <>Sending input to <strong>{names[active-1]}</strong></> : status.active ? 'PC ' + status.active + ' is offline. Input is paused.' : 'Waiting for an online receiver'}</span>
      <span className="right-note">{online.length} of 4 receivers online</span>
    </div>
  </section>;
}

export function Overview({s}:{s:Station}) {
  const {status, setView} = s;
  if (!status || status.role !== 'master' || !status.configured) return <Landing s={s}/>;
  const prefs = status.config ?? s.prefs;
  const trigger = triggers.get(prefs.trigger) ?? 'Trigger';
  const bt = status.bt?.devices?.filter(d=>d.connected) ?? [];
  return <>
    <Route s={s} status={status}/>
    <div className="split dashboard-lower">
      <section className="panel">
        <PanelTitle title="Switching shortcuts" icon={Keyboard} action="Edit" onAction={()=>setView('Configuration')}/>
        <div className="list">
          {[['Select PC','1–4'],['Cycle','Enter'],['Cancel','Esc']].map(([label,key])=>
            <div className="row" key={key}>
              <span>{label}</span>
              <div className="keys"><kbd>{trigger}</kbd><span>× 2</span><ArrowRight/><kbd>{key}</kbd></div>
            </div>)}
        </div>
      </section>
      <section className="panel">
        <PanelTitle title="Hardware" icon={Server} action="Manage" onAction={()=>setView('Board setup')}/>
        <div className="list">
          <div className="row"><span><CircuitBoard/>Master</span><span className="secondary-text">v{status.version}</span></div>
          <div className="row"><span><Radio/>BT companion</span><span className="secondary-text">{status.btConnected ? 'Connected' : 'Unavailable'}</span></div>
          <div className="row"><span><Cable/>Bluetooth devices</span><button className="link" onClick={()=>setView('Bluetooth')}>{bt.length} connected <ChevronRight/></button></div>
        </div>
      </section>
    </div>
  </>;
}
