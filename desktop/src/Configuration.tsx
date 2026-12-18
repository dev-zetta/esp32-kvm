import {ArrowDown, ArrowUp, Check, Keyboard, ListOrdered, RotateCcw, Save} from 'lucide-react';
import {defaults, preferencesOf, triggers, validName, validPreferences} from './model';
import type {Station} from './station';
import {PanelTitle} from './ui';

export function Configuration({s}:{s:Station}) {
  const {prefs, setPrefs, status, busy} = s;
  const connected = status?.role === 'master' && status.configured;
  const live = connected ? preferencesOf(status.config) : defaults();
  const dirty = JSON.stringify(prefs) !== JSON.stringify(live);
  const trigger = triggers.get(prefs.trigger);
  function move(index:number, offset:number) {
    const order = [...prefs.order];
    const other = index + offset;
    [order[index],order[other]] = [order[other],order[index]];
    setPrefs({...prefs,order});
  }
  return <form className="settings-stack" onSubmit={event=>{
    event.preventDefault();
    if (!connected || !validPreferences(prefs) || !dirty || busy) return;
    void s.run('save', async()=>{
      await s.send({cmd:'configure',config:{...prefs}});
      s.success('Verified the saved settings on the master.');
    });
  }}>
    <section className="panel">
      <PanelTitle title="Computers and cycle order" icon={ListOrdered}/>
      <div className="padded">
        <p>Rename each slot and arrange the order used by Enter and the master button. Offline receivers are skipped.</p>
        <div className="order-list">
          {prefs.order.map((slot,i)=> {
            const name = prefs.names[slot-1];
            return <div key={slot} className="order-entry">
              <span className={'slot-mark pc'+slot}>PC {slot}</span>
              <input value={name} aria-label={'Computer '+slot+' name'} maxLength={24} aria-invalid={!validName(name)}
                onChange={event=>setPrefs({...prefs,names:prefs.names.map((n,j)=>j===slot-1?event.target.value:n)})}/>
              <div className="button-pair">
                <button className="icon-btn" type="button" disabled={i===0} aria-label={'Move PC '+slot+' up'} onClick={()=>move(i,-1)}><ArrowUp/></button>
                <button className="icon-btn" type="button" disabled={i===3} aria-label={'Move PC '+slot+' down'} onClick={()=>move(i,1)}><ArrowDown/></button>
              </div>
            </div>;
          })}
        </div>
        {!prefs.names.every(validName)&&<p className="invalid">Use a nonempty name of up to 24 UTF-8 bytes for each slot.</p>}
      </div>
    </section>
    <section className="panel">
      <PanelTitle title="Switching shortcut" icon={Keyboard}/>
      <div className="padded">
        <div className="split">
          <label>Trigger key
            <select value={prefs.trigger} onChange={e=>setPrefs({...prefs,trigger:Number(e.target.value)})}>
              {Array.from(triggers, ([value,name])=><option key={value} value={value}>{name}</option>)}
            </select>
          </label>
          <label>Double-tap interval (ms)
            <input type="number" min="100" max="1000" required value={prefs.tapMs || ''}
              onChange={e=>setPrefs({...prefs,tapMs:Number(e.target.value)})}/>
          </label>
        </div>
        <p>Tap <kbd>{trigger}</kbd> twice, then press <kbd>1–4</kbd> to select a computer, <kbd>Enter</kbd> to cycle or <kbd>Esc</kbd> to cancel.</p>
      </div>
    </section>
    <div className="actions end settings-actions">
      {!connected && <span className="secondary-text">Draft only. Connect the master to apply changes.</span>}
      {connected && !dirty && <span className="subtle-ok"><Check/>Settings match the master</span>}
      <button type="button" className="secondary" disabled={!!busy || !dirty} onClick={()=>setPrefs(live)}>
        <RotateCcw/>{connected?'Revert':'Reset'}</button>
      <button className="primary" type="submit" disabled={!connected || !validPreferences(prefs) || !dirty || !!busy}>
        <Save/>{busy==='restarting'?'Restarting…':'Save to master'}</button>
    </div>
  </form>;
}
