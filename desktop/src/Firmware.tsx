import {useEffect, useState} from 'react';
import {Cable, CheckCircle2, CircuitBoard, FolderOpen, HardDriveDownload, LoaderCircle, RefreshCw, ShieldCheck, TriangleAlert} from 'lucide-react';
import {roles, type Firmware as Image, type Probe, type Role} from './model';
import {explain, type Station} from './station';
import {Modal, PanelTitle} from './ui';

function compatible(image: Image, board: Probe) {
  const clean = (name:string) => name.toLowerCase().replace(/[-_ ]/g, '');
  return clean(image.chip) === clean(board.chip) && image.flash_mb <= board.flash_mb;
}
export function Firmware({s}:{s:Station}) {
  const {port, busy, api, demo} = s;
  const [images, setImages] = useState<Image[]>([]);
  const [directory, setDirectory] = useState<string|null>(null);
  const [problem, setProblem] = useState('');
  const [role,setRole] = useState<Role>(s.status?.role ?? 'master');
  const [probe, setProbe] = useState<Probe>();
  const [confirm, setConfirm] = useState(false);
  const [progress,setProgress] = useState<number>();
  const [complete,setComplete] = useState(false);
  const image = images.find(i=>i.role === role);
  useEffect(()=>{
    let active = true;
    setImages([]); setProblem('');
    api.catalog(directory).then(result=>{
      if (!active) return;
      setImages(result);
      if (!result.length) setProblem('No images available. Build all firmware targets or choose an image directory.');
    }).catch(error=>{ if (active) setProblem(explain(error)); });
    return ()=>{ active = false; };
  },[api,directory]);
  async function inspect() {
    setProbe(undefined); setComplete(false);
    s.selectPort(port);
    const info = await api.probe(port);
    setProbe(info);
    const available = images.filter(i=>compatible(i,info));
    if (available.length && !available.some(i=>i.role===role)) setRole(available[0].role);
  }
  async function program() {
    setConfirm(false);
    setComplete(false);
    setProgress(0);
    try {
      await api.flash(port,role,directory,setProgress);
      setComplete(true);
    } finally {setProgress(undefined); setProbe(undefined);}
  }
  return <>
    <section className="panel">
      <PanelTitle title="Board identification" icon={CircuitBoard}/>
      <div className="padded">
        <p>Use the UART port. Unplug the receiver’s native USB cable before programming. Identifying a board resets it and pauses input routing.</p>
        <div className="action-line">
          <div className="device-summary"><Cable/><strong>{port || 'Select a serial port above'}</strong></div>
          <button className="secondary" disabled={!port || !!busy} onClick={()=>s.run('inspect',inspect)}>
            {busy==='inspect' ? <LoaderCircle className="spin"/> : <RefreshCw/>}Identify board</button>
        </div>
        {probe && <dl className="facts">
          <div><dt>Chip</dt><dd>{probe.chip.toUpperCase()}</dd></div>
          <div><dt>Flash</dt><dd>{probe.flash_mb} MB</dd></div>
          <div><dt>MAC address</dt><dd>{probe.mac}</dd></div>
        </dl>}
        {complete && <div className="callout good">
          <CheckCircle2/><div><strong>{demo ? 'Simulation complete' : 'Firmware verified'}</strong>
          <p>Reconnect to check the running version and board settings.</p>
          <button className="link" disabled={!!busy} onClick={()=>s.run('connect',async()=>{
            const next = await s.connect();
            if (next.role !== role || next.version !== image?.version) throw new Error('Running firmware does not match the selected image.');
            s.setView('Board setup'); s.success('Confirmed running firmware ' + next.version + '.');
          })}>Reconnect and verify</button></div></div>}
      </div>
    </section>
    <section className="panel">
      <PanelTitle title="Install firmware" icon={HardDriveDownload}/>
      <div className="padded">
        <div className="action-line"><span className="path">{directory || (demo ? 'Simulated images' : 'Bundled images')}</span>
          {!demo && <div className="actions">
            {directory && <button className="link" disabled={!!busy} onClick={()=>{setComplete(false);setDirectory(null);}}>Use bundled</button>}
            <button className="secondary" disabled={!!busy} onClick={()=>s.run('folder',async()=>{
              const dir=await api.chooseDirectory();
              if (dir) {setComplete(false); setDirectory(dir);}
            })}><FolderOpen/>Choose folder</button>
          </div>}
        </div>
        {problem && <div className="callout warn"><TriangleAlert/>{problem}</div>}
        <div className="image-options">
          {images.map(img=><button key={img.role} onClick={()=>{setRole(img.role); setComplete(false);}}
            className={img.role===role?'choice selected':'choice'} aria-pressed={img.role===role}
            disabled={!!busy || (probe && !compatible(img,probe))}>
            <strong>{roles[img.role]}</strong>
            <small>{img.chip.toUpperCase()} · {img.flash_mb} MB</small>
            <small>v{img.version}</small>
          </button>)}
        </div>
        {probe && images.length > 0 && !images.some(img=>compatible(img,probe)) &&
          <div className="callout warn"><TriangleAlert/>No image matches the detected chip and flash size.</div>}
        {progress !== undefined ? <div className="flash-progress" role="status">
          {demo?'Simulating':'Flashing and verifying'} · {Math.round(progress)}%
          <progress value={progress} max="100"/></div> :
          <button className="primary" disabled={!probe || !image || !compatible(image,probe) || !!busy}
            onClick={()=>setConfirm(true)}><HardDriveDownload/>{demo ? 'Simulate flash' : 'Flash firmware'}</button>}
      </div>
    </section>
    <details className="panel help"><summary>Recover a board after an interrupted flash</summary>
      <p>Close other serial applications. Hold BOOT, tap RESET or EN, then release BOOT. Refresh the port list and identify the board again. Select the same role and reinstall the image. Tap RESET after verification.</p>
    </details>
    {confirm && probe && image && <Modal title={demo?'Simulate firmware installation?':'Install firmware?'} onClose={()=>setConfirm(false)}>
      <p>{roles[role]} v{image.version} on <strong>{port}</strong> · {probe.mac}</p>
      <div className="callout warn"><ShieldCheck/><span>{demo ? 'Demo mode only. No USB device will be written.' :
        'This replaces the running firmware. Changing roles or partition layouts may invalidate existing settings. Keep power connected until verification finishes.'}</span></div>
      <div className="actions end"><button className="secondary" onClick={()=>setConfirm(false)}>Cancel</button>
        <button className="primary" onClick={()=>s.run('program',program)}>{demo?'Start simulation':'Install and verify'}</button></div>
    </Modal>}
  </>;
}
