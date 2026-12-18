use crate::firmware::{self, Image};
use espflash::{
    connection::{Connection, ResetAfterOperation, ResetBeforeOperation},
    flasher::Flasher,
    image_format::Segment,
    target::ProgressCallbacks,
};
use serde::Serialize;
use serde_json::{Value, json};
use serialport::{SerialPort, SerialPortInfo, SerialPortType, UsbPortInfo};
use std::{
    io::{self, Read},
    path::Path,
    sync::{Arc, Mutex},
    time::{Duration, Instant},
};
use tauri::{Emitter, State};

const BAUD: u32 = 115_200;
const MAX_LINE: usize = 4096;

#[derive(Default)]
struct Bus {
    // Reopening a USB-UART bridge can pulse RTS/DTR and reset an ESP on every poll.
    connection: Option<(String, Box<dyn SerialPort>)>,
    last_probe: Option<(String, String)>,
    flashed: Option<ExpectedFirmware>,
}

struct ExpectedFirmware {
    port: String,
    mac: String,
    role: String,
    version: String,
}

impl ExpectedFirmware {
    fn check(&self, status: &Value) -> Result<(), String> {
        // espflash prints colon-separated octets. The management protocol
        // identifies the same eFuse MAC by twelve hexadecimal characters.
        let board_id = status["id"].as_str().unwrap_or_default();
        if !self.mac.replace(':', "").eq_ignore_ascii_case(board_id) {
            return Err("The board on this port changed after flashing. Reconnect the original board to verify it.".into());
        }
        if status["role"] != self.role || status["version"] != self.version {
            return Err("Firmware readback passed, but the running role or version differs. Check the selected image and retry.".into());
        }
        Ok(())
    }
}

#[derive(Default, Clone)]
pub struct Devices(Arc<Mutex<Bus>>);

impl Devices {
    async fn operation<T: Send + 'static>(
        &self,
        f: impl FnOnce(&mut Bus) -> Result<T, String> + Send + 'static,
    ) -> Result<T, String> {
        let bus = self.0.clone();
        tauri::async_runtime::spawn_blocking(move || {
            let mut bus = bus
                .lock()
                .map_err(|_| "Serial service stopped. Restart the app.")?;
            f(&mut bus)
        })
        .await
        .map_err(|e| e.to_string())?
    }
}

#[derive(Serialize)]
pub struct Port {
    path: String,
    description: String,
}

fn serial_ports() -> Result<Vec<SerialPortInfo>, String> {
    let ports = serialport::available_ports().map_err(|e| e.to_string())?;
    Ok(ports
        .into_iter()
        .filter(|p| {
            matches!(
                p.port_type,
                SerialPortType::UsbPort(_) | SerialPortType::Unknown
            )
        })
        .collect())
}

#[tauri::command]
pub fn list_ports() -> Result<Vec<Port>, String> {
    let mut list: Vec<_> = serial_ports()?
        .into_iter()
        .map(|p| {
            let description = match p.port_type {
                SerialPortType::UsbPort(info) => format!(
                    "{} · {:04x}:{:04x}",
                    info.product.as_deref().unwrap_or("USB serial"),
                    info.vid,
                    info.pid
                ),
                _ => "Serial interface".into(),
            };
            Port {
                path: p.port_name,
                description,
            }
        })
        .collect();
    list.sort_by(|a, b| a.path.cmp(&b.path));
    Ok(list)
}

fn port_info(port: &str) -> Result<UsbPortInfo, String> {
    let p = serial_ports()?
        .into_iter()
        .find(|p| p.port_name == port)
        .ok_or("Serial port unavailable. Check the UART cable and refresh ports.")?;
    Ok(match p.port_type {
        SerialPortType::UsbPort(info) => info,
        _ => UsbPortInfo {
            vid: 0,
            pid: 0,
            serial_number: None,
            manufacturer: None,
            product: None,
        },
    })
}

fn read_reply(reader: &mut impl Read, timeout: Duration) -> Result<Value, String> {
    let start = Instant::now();
    let mut line = Vec::with_capacity(256);
    let mut buf = [0u8; 256];
    while start.elapsed() < timeout {
        match reader.read(&mut buf) {
            Ok(0) => return Err("USB serial device disconnected.".into()),
            Ok(n) => {
                for byte in &buf[..n] {
                    if *byte == b'\n' {
                        // Ignore boot ROM text and diagnostic messages; never echo
                        // raw lines to the UI, console or logs.
                        if let Ok(value) = serde_json::from_slice::<Value>(&line)
                            && value["ok"].is_boolean()
                            && (value["ok"] == false
                                || matches!(
                                    value["role"].as_str(),
                                    Some("master" | "receiver" | "bluetooth")
                                ))
                        {
                            return Ok(value);
                        }
                        line.clear();
                    } else if line.len() >= MAX_LINE {
                        return Err("Oversized USB serial response.".into());
                    } else {
                        line.push(*byte);
                    }
                }
            }
            Err(e)
                if matches!(
                    e.kind(),
                    io::ErrorKind::TimedOut
                        | io::ErrorKind::Interrupted
                        | io::ErrorKind::WouldBlock
                ) =>
            {
                continue;
            }
            Err(e) => return Err(format!("Serial read failed: {e}")),
        }
    }
    Err("No KVM reply. Use the UART connector, wait for boot and retry.".into())
}

fn send(port: &mut Box<dyn SerialPort>, request: &Value) -> Result<Value, String> {
    let mut bytes = serde_json::to_vec(request).map_err(|_| "Invalid serial command.")?;
    if bytes.len() >= MAX_LINE {
        return Err("Serial command too large.".into());
    }
    bytes.push(b'\n');
    port.clear(serialport::ClearBuffer::Input)
        .map_err(|e| e.to_string())?;
    port.write_all(&bytes)
        .map_err(|e| format!("Serial write failed: {e}"))?;
    port.flush()
        .map_err(|e| format!("Serial flush failed: {e}"))?;
    read_reply(port, Duration::from_secs(3))
}

#[tauri::command]
pub async fn serial_request(
    devices: State<'_, Devices>,
    port: String,
    request: Value,
) -> Result<Value, String> {
    if !matches!(
        request["cmd"].as_str(),
        Some("status" | "configure" | "bt" | "select")
    ) {
        return Err("Unknown KVM command.".into());
    }
    devices
        .operation(move |bus| {
            let mut serial = match bus.connection.take() {
                Some((name, serial)) if name == port => serial,
                _ => {
                    port_info(&port)?;
                    let mut serial = serialport::new(&port, BAUD)
                        .timeout(Duration::from_millis(100))
                        .dtr_on_open(false)
                        .open()
                        .map_err(|e| format!("Cannot open UART: {e}"))?;
                    serial
                        .write_request_to_send(false)
                        .map_err(|e| e.to_string())?;
                    // Only retry a harmless status check while the board boots.
                    // Never retry a write, selection or Bluetooth command.
                    let status = json!({"cmd":"status"});
                    let identity =
                        send(&mut serial, &status).or_else(|_| send(&mut serial, &status))?;
                    if identity["ok"] != true || !identity["id"].is_string() {
                        return Err("The selected port did not identify a KVM board.".into());
                    }
                    if let Some(expected) = bus.flashed.take()
                        && expected.port == port
                    {
                        expected.check(&identity)?;
                    }
                    if request["cmd"] == "status" {
                        bus.connection = Some((port, serial));
                        return Ok(identity);
                    }
                    serial
                }
            };
            let response = send(&mut serial, &request)?;
            if response["restarting"] != true {
                bus.connection = Some((port, serial));
            }
            Ok(response)
        })
        .await
}

#[tauri::command]
pub async fn release_port(devices: State<'_, Devices>) -> Result<(), String> {
    devices
        .operation(|bus| {
            bus.connection = None;
            Ok(())
        })
        .await
}

#[derive(Serialize)]
pub struct Probe {
    chip: String,
    flash_mb: u32,
    mac: String,
}

fn open_bootloader(port: &str) -> Result<(Flasher, Probe), String> {
    let info = port_info(port)?;
    let serial = serialport::new(port, BAUD)
        .timeout(Duration::from_secs(3))
        .open_native()
        .map_err(|e| format!("Cannot open UART: {e}"))?;
    let conn = Connection::new(
        serial,
        info,
        ResetAfterOperation::HardReset,
        ResetBeforeOperation::DefaultReset,
        BAUD,
    );
    // Verify every write and skip all unchanged segments, including during recovery.
    let mut flasher = Flasher::connect(conn, true, true, true, None, None).map_err(|e| {
        format!("Bootloader connection failed. Hold BOOT, tap RESET, release BOOT and retry. {e}")
    })?;
    if flasher.secure_download_mode() {
        return Err("Secure download mode prevents verified flashing on this board.".into());
    }
    let info = flasher.device_info().map_err(|e| e.to_string())?;
    let probe = Probe {
        chip: info.chip.to_string(),
        flash_mb: info.flash_size.size() >> 20,
        mac: info.mac_address.ok_or("Cannot verify board identity.")?,
    };
    Ok((flasher, probe))
}

#[tauri::command]
pub async fn probe(devices: State<'_, Devices>, port: String) -> Result<Probe, String> {
    devices
        .operation(move |bus| {
            bus.connection = None;
            let (mut flasher, info) = open_bootloader(&port)?;
            flasher.connection().reset().map_err(|e| e.to_string())?;
            bus.last_probe = Some((port, info.mac.clone()));
            Ok(info)
        })
        .await
}

struct Progress<'a> {
    app: &'a tauri::AppHandle,
    port: &'a str,
    done: usize,
    chunks: usize,
    last: usize,
}

impl Progress<'_> {
    fn notify(&mut self, percent: usize) {
        if percent == self.last {
            return;
        }
        self.last = percent;
        let _ = self.app.emit(
            "flash-progress",
            json!({"port":self.port,"percent":percent}),
        );
    }
}

impl ProgressCallbacks for Progress<'_> {
    fn init(&mut self, _addr: u32, total: usize) {
        self.chunks = total.max(1);
    }
    fn update(&mut self, current: usize) {
        self.notify(self.done * 33 + current * 32 / self.chunks);
    }
    fn verifying(&mut self) {}
    fn finish(&mut self, _skipped: bool) {
        self.done += 1;
        self.notify(self.done * 33);
    }
}

fn validate_target(info: &Probe, image: &Image, previous: Option<&str>) -> Result<(), String> {
    if previous != Some(info.mac.as_str()) {
        return Err("Board changed after detection. Probe the new board first.".into());
    }
    if image.manifest.chip != info.chip || image.manifest.flash_mb > info.flash_mb {
        return Err(format!(
            "{} needs {} with at least {} MB flash. Detected {} with {} MB.",
            image.manifest.role,
            image.manifest.chip,
            image.manifest.flash_mb,
            info.chip,
            info.flash_mb
        ));
    }
    Ok(())
}

#[tauri::command]
pub async fn flash(
    app: tauri::AppHandle,
    devices: State<'_, Devices>,
    port: String,
    role: String,
    directory: Option<String>,
) -> Result<Probe, String> {
    devices
        .operation(move |bus| {
            let image = firmware::load(directory.as_deref().map(Path::new), &role)?
                .ok_or("Build this firmware role first or select its firmware folder.")?;
            let previous = bus
                .last_probe
                .take()
                .filter(|(p, _)| p == &port)
                .ok_or("Identify the board on this port before flashing it.")?;
            bus.connection = None;
            let (mut flasher, info) = open_bootloader(&port)?;
            if let Err(e) = validate_target(&info, &image, Some(&previous.1)) {
                let _ = flasher.connection().reset();
                return Err(e);
            }
            let segments: Vec<_> = image
                .binaries
                .iter()
                .map(|(offset, data)| Segment::new(*offset, data))
                .collect();
            let mut progress = Progress {
                app: &app,
                port: &port,
                done: 0,
                chunks: 1,
                last: 0,
            };
            flasher.write_bins_to_flash(&segments, &mut progress).map_err(|e| {
            format!("Flash or read-back verification failed. Reconnect in BOOT mode and retry. {e}")
        })?;
            progress.notify(100);
            bus.flashed = Some(ExpectedFirmware {
                port,
                mac: info.mac.clone(),
                role,
                version: image.manifest.version,
            });
            Ok(info)
        })
        .await
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;
    #[test]
    fn check_running_board_after_reset() {
        let expected = ExpectedFirmware {
            port: "fixture".into(),
            mac: "ab:01:02:03:04:ef".into(),
            role: "receiver".into(),
            version: "0.1.0".into(),
        };
        let mut reply = json!({"id":"ab01020304ef","role":"receiver","version":"0.1.0"});
        assert!(expected.check(&reply).is_ok());
        reply["id"] = "ab01020304ed".into();
        assert!(expected.check(&reply).is_err());
        reply["id"] = "ab01020304ef".into();
        reply["role"] = "master".into();
        assert!(expected.check(&reply).is_err());
    }
    #[test]
    fn boot_noise_and_partial_lines_are_skipped() {
        let mut stream=Cursor::new(b"boot: esp\r\n{garbage}\n{\"ok\":true}\n{\"ok\":true,\"role\":\"master\",\"id\":\"abc\"}\r\n");
        assert_eq!(
            read_reply(&mut stream, Duration::from_secs(1)).unwrap()["id"],
            "abc"
        );
        let mut short = Cursor::new(b"{\"ok\":true");
        assert!(read_reply(&mut short, Duration::from_secs(1)).is_err());
    }
    #[test]
    fn input_is_bounded_and_not_leaked_in_errors() {
        let mut stream = Cursor::new("PRIVATE".repeat(1000));
        let error = read_reply(&mut stream, Duration::from_secs(1)).unwrap_err();
        assert!(!error.contains("PRIVATE"));
        assert!(error.contains("Oversized"));
    }

    #[cfg(unix)]
    #[test]
    fn uart_round_trip_handles_chatter_and_fragmentation() {
        use std::io::{BufRead, BufReader, Write};
        use std::sync::mpsc::channel;
        let (mut host, mut board) = serialport::TTYPort::pair().unwrap();
        host.set_timeout(Duration::from_millis(100)).unwrap();
        board.set_timeout(Duration::from_secs(2)).unwrap();
        let (done, wait) = channel();
        let task = std::thread::spawn(move || {
            let mut reader = BufReader::new(&mut board);
            for expected in ["status", "select"] {
                let mut line = String::new();
                reader.read_line(&mut line).unwrap();
                let obj: Value = serde_json::from_str(&line).unwrap();
                assert_eq!(obj["cmd"], expected);
                if expected == "select" {
                    assert_eq!(obj["slot"], 2);
                }
                reader
                    .get_mut()
                    .write_all(b"boot chatter\n{\"ok\":true,")
                    .unwrap();
                std::thread::sleep(Duration::from_millis(5));
                reader
                    .get_mut()
                    .write_all(b"\"role\":\"master\",\"id\":\"fixture\"}\r\n")
                    .unwrap();
            }
            wait.recv_timeout(Duration::from_secs(1)).unwrap();
        });
        let mut serial: Box<dyn SerialPort> = Box::new(host);
        for request in [json!({"cmd":"status"}), json!({"cmd":"select","slot":2})] {
            assert_eq!(send(&mut serial, &request).unwrap()["id"], "fixture");
        }
        done.send(()).unwrap();
        task.join().unwrap();
    }
    #[test]
    fn hardware_must_match_image_and_last_probe() {
        let info = Probe {
            chip: "esp32s3".into(),
            flash_mb: 16,
            mac: "A".into(),
        };
        let mut meta =
            json!({"role":"master","version":"0.1.0","chip":"esp32s3","flash_mb":16,"segments":[]});
        for (chip, required, identity, expected) in [
            ("esp32s3", 16, "A", true),
            ("esp32", 4, "A", false),
            ("esp32s3", 32, "A", false),
            ("esp32s3", 16, "B", false),
        ] {
            meta["chip"] = chip.into();
            meta["flash_mb"] = required.into();
            let image = Image {
                manifest: serde_json::from_value(meta.clone()).unwrap(),
                binaries: Vec::new(),
            };
            assert_eq!(
                validate_target(&info, &image, Some(identity)).is_ok(),
                expected
            );
        }
    }
}
