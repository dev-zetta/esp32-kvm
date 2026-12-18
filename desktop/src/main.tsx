import {useEffect, useState} from 'react';
import {createRoot} from 'react-dom/client';
import {Bluetooth as BluetoothIcon, CheckCircle2, CircuitBoard, FlaskConical, HardDriveDownload,
  LayoutDashboard, LoaderCircle, Plug, RadioTower, RefreshCw, SlidersHorizontal, TriangleAlert, X} from 'lucide-react';
import {useStation, type View} from './station';
import {desktop, native} from './transport';
import {Logo, Modal} from './ui';
import {Overview} from './Overview';
import {Setup} from './Setup';
import {Firmware} from './Firmware';
import {Configuration} from './Configuration';
import {Bluetooth} from './Bluetooth';
import {roles} from './model';
import './style.css';

const pages = {
  Overview: {icon:LayoutDashboard, component:Overview, subtitle:'Choose where your keyboard and mouse send input.'},
  'Board setup': {icon:CircuitBoard, component:Setup, subtitle:'Assign board roles and connect receivers to the same network.'},
  Bluetooth: {icon:BluetoothIcon, component:Bluetooth, subtitle:'Manage devices paired to the Bluetooth companion.'},
  Configuration: {icon:SlidersHorizontal, component:Configuration, subtitle:'Customize your shortcuts, computer names and switching order.'},
  Firmware: {icon:HardDriveDownload, component:Firmware, subtitle:'Identify a board, then install a compatible image over USB.'},
};

function Workspace({demo, toggle}:{demo:boolean;toggle:()=>void}) {
  const s = useStation(demo);
  const {status, busy, port, view, setView, notice} = s;
  const [leaving,setLeaving] = useState(false);
  const Page = pages[view].component;
  useEffect(()=>{window.scrollTo(0,0);},[view]);
  const switchMode = async () => {
    if (!demo) await desktop.release();
    toggle();
  };
  return <div className="shell">
    <aside>
      <div className="brand"><Logo/><div><strong>ESP32 KVM</strong><small>Switch manager</small></div></div>
      <nav aria-label="Main">
        {(Object.keys(pages) as View[]).map(name=>{
          const Icon = pages[name].icon;
          return <button key={name} onClick={()=>setView(name)} disabled={busy==='program'} aria-current={name===view?'page':undefined}>
            <Icon/>{name}
          </button>;
        })}
      </nav>
      <div className="sidebar-bottom">
        <div className="station-label">
          <RadioTower/>
          <div><strong>{status ? roles[status.role] : 'No board'}</strong>
            <small>{status ? status.id : 'Disconnected'}</small></div>
          <span className={status ? 'dot':'dot muted-dot'}/>
        </div>
        {native && <button className="mode-toggle" disabled={!!busy} onClick={()=>s.group ? setLeaving(true) : s.run('switch-mode',switchMode)}>
          {demo?<Plug/>:<FlaskConical/>}{demo?'Use real hardware':'Explore demo'}</button>}
      </div>
    </aside>
    <main>
      <div className="appbar">
        <div className="port-controls">
          <label className="select-port">
            <Plug/><select aria-label="Serial port" value={port} disabled={!!busy || !s.ports.length}
              onChange={event=>s.selectPort(event.target.value)}>
              {!s.ports.length && <option value="">No serial ports</option>}
              {s.ports.map(item=><option key={item.path} value={item.path} title={item.description}>{item.path}</option>)}
            </select>
          </label>
          <button className="icon-btn" title="Rescan serial ports" aria-label="Rescan serial ports" disabled={!!busy}
            onClick={()=>s.run('refresh',s.rescan)}><RefreshCw className={busy==='refresh'?'spin':''}/></button>
          <button className={status?'secondary':'primary'} disabled={!!busy || !port} onClick={()=>status
            ? s.selectPort(port) : s.run('connect',async()=>{await s.connect();})}>
            {busy==='connect' && <LoaderCircle className="spin"/>}{status?'Disconnect':'Connect'}
          </button>
        </div>
        {demo ? <span className="demo-badge"><FlaskConical/>Demo mode · Simulated hardware</span> :
          <span className="serial-badge"><span className={status?'dot':'dot muted-dot'}/>{status?'Connected':'Disconnected'}</span>}
      </div>
      <div className="work-area">
        <header className="heading"><h1>{view}</h1><p>{pages[view].subtitle}</p></header>
        {notice && <div role={notice.error?'alert':'status'} className={'notice ' + (notice.error?'warn':'good')}>
          {notice.error?<TriangleAlert/>:<CheckCircle2/>}<span>{notice.message}</span>
          <button className="icon-btn" aria-label="Dismiss message" onClick={()=>s.setNotice(undefined)}><X/></button>
        </div>}
        {busy==='restarting' && <div role="status" className="notice"><LoaderCircle className="spin"/>Restarting the board and verifying settings…</div>}
        <Page key={port} s={s}/>
      </div>
    </main>
    {leaving && <Modal title="Leave this workspace?" onClose={()=>setLeaving(false)}>
      <p>Changing modes clears the network keys in memory. Export a backup from Board setup first if you still need them.</p>
      <div className="actions end"><button className="secondary" onClick={()=>setLeaving(false)}>Stay here</button>
        <button className="primary" onClick={()=>s.run('switch-mode',switchMode)}>Leave workspace</button>
      </div>
    </Modal>}
  </div>;
}
function App() {
  const [demo,setDemo] = useState(!native);
  return <Workspace key={String(demo)} demo={demo} toggle={()=>setDemo(!demo)}/>;
}
createRoot(document.getElementById('root')!).render(<App/>);
