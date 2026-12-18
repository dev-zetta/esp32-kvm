import {useEffect, useRef, type ReactNode} from 'react';
import {ArrowRight, Cable, Check, ChevronRight, LoaderCircle, X, type LucideIcon} from 'lucide-react';
import type {Station} from './station';

export function Logo() {
  return <svg viewBox="0 0 42 42" className="logo" aria-hidden="true">
    <rect width="42" height="42" rx="12" fill="#6658ee"/>
    <path d="M12 21H16C23 21 18 12 26 12H30M16 21C23 21 18 30 26 30H30" stroke="white" fill="none" strokeWidth="2.6"/>
    {[[8,17],[26,8],[26,26]].map(([x,y])=><rect key={y} x={x} y={y} width="8" height="8" rx="2.5" fill="#fff"/>)}
  </svg>;
}

export function Chip({lit = true}:{lit?:boolean}) {
  return <svg className="chip" viewBox="0 0 120 112" aria-hidden="true">
    <defs>
      <linearGradient id="board" x2="0.85" y2="1">
        <stop stopColor="#414765" /><stop offset="1" stopColor="#182238" />
      </linearGradient>
      <linearGradient id="metal" x2="0.9" y2="1">
        <stop stopColor="#edf0f7" /><stop offset="1" stopColor="#a8afc2" />
      </linearGradient>
    </defs>
    <rect x="20" y="12" width="80" height="92" rx="8" fill="#111a33" />
    <rect x="20" y="8" width="80" height="92" rx="8" fill="url(#board)" />
    {[27,93].map(x=><g key={x}>
      {Array.from({length:10},(_,i)=><circle cx={x} cy={18+i*8} r="2.3" stroke="#e6c981" strokeWidth="1.2" fill="#222b3f" key={i}/>)}
    </g>)}
    <rect x="37" y="3" width="46" height="18" rx="2" fill="#161c2e"/>
    <path d="M42 20V8H49V16H56V8H63V16H70V8H78V20" fill="none" stroke="#ac925f" strokeWidth="2.4" />
    <rect x="37" y="18" width="46" height="42" rx="2" fill="url(#metal)" />
    <path d="M42 52H77M42 55H68" stroke="#788096" strokeWidth=".8"/>
    <circle cx="45" cy="25" r="3" fill="#788096" />
    <text x="60" y="41" fill="#454f66" fontWeight="750" textAnchor="middle" fontSize="10">ESP32</text>
    <rect x="39" y="66" width="11" height="9" rx="1" fill="#9ba0b0"/>
    <rect x="41" y="68" width="7" height="5" rx="1.6" fill={lit ? '#76ffa9' : '#646b80'}/>
    <path d="M52 65V76H68V65ZM74 64V70H80V64ZM74 73V79H80V73Z" fill="#161b29" />
    {[36,68].map(x=><g key={x}><rect x={x} y="86" width="17" height="18" rx="2" fill="url(#metal)"/><rect x={x+2} y="100" width="13" height="3" rx="1.5" fill="#555e74"/></g>)}
  </svg>;
}

export function Modal({title, onClose, children, busy=false}: {title:string; onClose:()=>void; children:ReactNode; busy?:boolean}) {
  const ref = useRef<HTMLDialogElement>(null);
  useEffect(() => {
    const dialog = ref.current!;
    dialog.showModal();
    return () => dialog.close();
  }, []);
  return <dialog ref={ref} aria-labelledby="modal-heading" onCancel={event => {
    event.preventDefault();
    if (!busy) onClose();
  }}>
    <header><h2 id="modal-heading">{title}</h2><button className="icon-btn" aria-label="Close dialog" disabled={busy} onClick={onClose}><X/></button></header>
    {children}
  </dialog>;
}

export function PanelTitle({icon:Icon, title, action, onAction}:{icon:LucideIcon; title:string; action?:string; onAction?:()=>void}) {
  return <div className="panel-title">
    <h2><Icon/>{title}</h2>
    {action && <button className="link" onClick={onAction}>{action}<ChevronRight/></button>}
  </div>;
}
export function Loading({show=false}:{show?:boolean}) {
  return show ? <LoaderCircle className="spin"/> : <Check/>;
}

export function MissingBoard({s, master=false}: {s:Station; master?:boolean}) {
  return <section className="panel missing">
    <Cable size={32}/><h2>{master ? 'Connect the master' : 'Connect a board'}</h2>
    <p>{master ? 'Use the master’s USB-to-UART port to manage the switch.' : 'Select the board’s USB-to-UART port, then connect to read its settings.'}</p>
    <button className="secondary" onClick={()=>s.setView('Board setup')}>Board setup <ArrowRight/></button>
  </section>;
}
