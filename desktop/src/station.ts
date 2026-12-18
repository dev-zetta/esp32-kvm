import {useCallback, useEffect, useMemo, useRef, useState} from 'react';
import {desktop, simulation} from './transport';
import {defaults, preferencesOf, type Backup, type Command, type Group, type Port, type Preferences, type Status} from './model';

export type View = 'Overview' | 'Board setup' | 'Firmware' | 'Bluetooth' | 'Configuration';
export type Station = ReturnType<typeof useStation>;
export const explain = (error: unknown) => error instanceof Error ? error.message : String(error);

export function useStation(demo: boolean) {
  const api = useMemo(() => demo ? simulation() : desktop, [demo]);
  const [view, setView] = useState<View>('Overview');
  const [ports, setPorts] = useState<Port[]>([]);
  const [port, setSelected] = useState('');
  const [status, setStatus] = useState<Status>();
  const [group, setGroup] = useState<Group | null>(null);
  const [prefs, updatePrefs] = useState<Preferences>(defaults);
  const draft = useRef(false);
  function setPrefs(next:Preferences) {
    draft.current = true;
    updatePrefs(next);
  }
  const [busy, setBusy] = useState('');
  const [notice, setNotice] = useState<{error:boolean; message:string}>();
  const pending = useRef(false);
  const poll = useRef<Promise<void> | null>(null);
  const generation = useRef(0);

  const success = useCallback((message:string) => setNotice({error:false, message}), []);
  const fail = useCallback((error:unknown) => setNotice({error:true, message:explain(error)}), []);
  useEffect(() => {
    if (!notice || notice.error) return;
    const t = setTimeout(() => setNotice(undefined), 4500);
    return () => clearTimeout(t);
  }, [notice]);

  function selectPort(value:string) {
    generation.current++;
    if (status) void api.release().catch(fail);
    setStatus(undefined); setSelected(value); setNotice(undefined);
  }
  async function run(label:string, action:() => Promise<void>) {
    if (pending.current) return false;
    pending.current = true;
    setBusy(label); setNotice(undefined);
    try {
      // Only one transaction can own the serial port, including background status checks.
      await poll.current;
      await action();
      return true;
    } catch (error) {
      fail(error);
      return false;
    } finally { pending.current = false; setBusy(''); }
  }
  const read = useCallback(async (path:string, request:Command) => {
    let next = await api.request(path, request);
    if (!next.ok) throw new Error(next.error || 'The board rejected this change.');
    if (request.cmd !== 'status' && !next.role) next = await api.request(path, {cmd:'status'});
    if (!next.ok || !next.role || !next.id) throw new Error('Unexpected response. Check the board firmware.');
    return next;
  }, [api]);
  async function connect() {
    const next = await read(port, {cmd:'status'});
    setStatus(next);
    if (!draft.current && next.role === 'master' && next.configured && next.config) updatePrefs(preferencesOf(next.config));
    return next;
  }
  const rescan = async () => {
    const all = await api.ports();
    setPorts(all);
    if (!all.some(p => p.path === port)) selectPort(all[0]?.path ?? '');
  };
  useEffect(() => {
    let active = true;
    (async () => {
      const list = await api.ports();
      if (!active) return;
      setPorts(list); setSelected(list[0]?.path ?? '');
      if (demo && list.length) {
        const next = await read(list[0].path, {cmd:'status'});
        if (active) { setStatus(next); updatePrefs(preferencesOf(next.config)); }
      }
    })().catch(error => { if (active) fail(error); });
    return () => {active = false;};
  }, [api, demo, fail, read]);

  const id = status?.id;
  useEffect(() => {
    if (!port || !id) return;
    const token = generation.current;
    const timer = setInterval(() => {
      if (pending.current || poll.current) return;
      poll.current = read(port,{cmd:'status'}).then(next => {
        if (token !== generation.current) return;
        if (next.id !== id) throw new Error('The board changed. Reconnect before making adjustments.');
        setStatus(next);
      }).catch(error => {
        if (token === generation.current) { setStatus(undefined); fail(error); }
      }).finally(() => { poll.current = null; });
    }, 2000);
    return () => clearInterval(timer);
  }, [port,id,read,fail]);

  async function send(command:Command) {
    if (!port || !id) throw new Error('Connect a board first.');
    const check = await read(port, {cmd:'status'});
    if (check.id !== id || check.role !== status?.role) {
      selectPort(port);
      throw new Error('The board changed. Connect to the intended board first.');
    }
    let next = await read(port, command);
    if (next.restarting) {
      setBusy('restarting');
      const deadline = Date.now() + 4000;
      do {
        await new Promise(resolve => setTimeout(resolve, 600));
        try {
          const running = await read(port, {cmd:'status'});
          if (running.id === id && running.role === status?.role && !running.restarting) {
            next = running;
            break;
          }
        } catch { /* The bridge may be waiting for the firmware to restart. */ }
      } while (Date.now() < deadline);
      if (next.restarting) {
        setStatus(undefined);
        throw new Error('Settings were accepted. Reconnect after restart to verify them.');
      }
    }
    setStatus(next);
    if (command.cmd === 'configure') {
      const expected = command.config;
      const actual = next.config;
      const keys = ['ssid','slot','names','order','trigger','tapMs'] as const;
      if (!next.configured || !actual || keys.some(k => k in expected && JSON.stringify(expected[k]) !== JSON.stringify(actual[k]))) {
        throw new Error('Configuration could not be verified against the board. Read the current settings before retrying.');
      }
      if (next.role === 'master') draft.current = false;
    }
  }
  function restore({group:next,preferences}:Backup) {
    setGroup(next); setPrefs(preferences);
  }
  return {demo, api, ports, port, selectPort, status, prefs, setPrefs, group, setGroup, run, send,
    connect, rescan, view, setView, success, fail, busy, notice, setNotice, restore};
}
