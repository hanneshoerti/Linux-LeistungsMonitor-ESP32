mod fps;
mod net;
mod sensors;

use eframe::egui::{self, Color32, RichText};
use net::{Shared, Status};
use sensors::{CpuPower, Sample, Sensors};
use std::net::IpAddr;
use std::os::linux::net::SocketAddrExt;
use std::os::unix::net::{SocketAddr, UnixListener};
use std::path::PathBuf;
use std::process::Command;
use std::sync::{Arc, Mutex};
use std::time::Instant;

#[derive(serde::Serialize, serde::Deserialize, Default, Clone, PartialEq)]
#[serde(default)]
struct Config {
    host: String,
    last_ip: Option<IpAddr>,
}

fn config_path() -> PathBuf {
    let base = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| Some(PathBuf::from(std::env::var_os("HOME")?).join(".config")))
        .unwrap_or_else(|| "/tmp".into());
    base.join("leistungsmonitor/config.json")
}

fn load_config() -> Config {
    std::fs::read_to_string(config_path())
        .ok()
        .and_then(|s| serde_json::from_str(&s).ok())
        .unwrap_or_default()
}

fn save_config(c: &Config) {
    let p = config_path();
    let _ = std::fs::create_dir_all(p.parent().unwrap());
    let _ = std::fs::write(p, serde_json::to_string_pretty(c).unwrap());
}

struct Info {
    gpu_kind: &'static str,
    cpu_power: CpuPower,
}

fn start_threads(shared: Arc<Shared>, info: Arc<Mutex<Info>>) {
    let s = shared.clone();
    std::thread::spawn(move || {
        let mut sensors = Sensors::new();
        let fps = fps::Fps::new();
        loop {
            std::thread::sleep(net::INTERVAL);
            let v = sensors.sample(fps.read());
            *info.lock().unwrap() = Info {
                gpu_kind: sensors.gpu_kind(),
                cpu_power: sensors.cpu_power.clone(),
            };
            *s.sample.lock().unwrap() = v;
        }
    });
    std::thread::spawn(move || net::run(shared));
}

/// Gibt der eigenen Benutzergruppe Leserecht auf den Energiezähler der CPU.
/// Läuft nur nach Klick und Passwortabfrage durch das System.
fn unlock_cpu_power() -> std::io::Result<std::process::Child> {
    let gid = unsafe { libc::getgid() };
    let script = format!(
        r#"set -e
cat > /etc/udev/rules.d/70-leistungsmonitor.rules <<'EOF'
# Leistungsmonitor: CPU-Leistungsaufnahme für Gruppe {gid} lesbar machen
ACTION=="add", SUBSYSTEM=="powercap", KERNEL=="intel-rapl:0", RUN+="/bin/chgrp {gid} /sys%p/energy_uj", RUN+="/bin/chmod 0440 /sys%p/energy_uj"
EOF
udevadm control --reload
chgrp {gid} /sys/class/powercap/intel-rapl:0/energy_uj
chmod 0440 /sys/class/powercap/intel-rapl:0/energy_uj
"#
    );
    Command::new("pkexec").args(["/bin/sh", "-c", &script]).spawn()
}

struct App {
    shared: Arc<Shared>,
    info: Arc<Mutex<Info>>,
    host_edit: String,
    saved: Config,
    note: String,
    /// Zuletzt kopierter Text und Zeitpunkt, für die Bestätigung am Knopf
    copied: Option<(String, Instant)>,
    running_twice: bool,
}

const GREEN: Color32 = Color32::from_rgb(80, 200, 120);
const AMBER: Color32 = Color32::from_rgb(240, 180, 60);
const RED: Color32 = Color32::from_rgb(235, 90, 90);

fn opt(v: Option<impl std::fmt::Display>, unit: &str) -> String {
    v.map(|x| format!("{x:.0} {unit}")).unwrap_or_else(|| "–".into())
}

impl App {
    /// Zeile mit Knopf, der den Text in die Zwischenablage legt und das bestätigt
    fn copy_row(&mut self, ui: &mut egui::Ui, name: &str, text: &str) {
        ui.horizontal(|ui| {
            let done = matches!(&self.copied, Some((t, at)) if t == text && at.elapsed().as_secs() < 2);
            if ui.button(if done { "Kopiert" } else { "Kopieren" }).clicked() {
                ui.ctx().copy_text(text.into());
                self.copied = Some((text.into(), Instant::now()));
            }
            if !name.is_empty() {
                ui.label(name);
            }
            ui.monospace(text);
        });
    }

    fn values(ui: &mut egui::Ui, s: &Sample) {
        egui::Grid::new("werte").num_columns(5).spacing([22.0, 8.0]).striped(true).show(ui, |ui| {
            for h in ["", "Auslastung", "Temperatur", "Leistung", "Lüfter"] {
                ui.label(RichText::new(h).weak());
            }
            ui.end_row();
            ui.strong(format!("CPU  {}", s.cpu.name));
            ui.label(opt(s.cpu.load, "%"));
            ui.label(opt(s.cpu.temp, "°C"));
            ui.label(opt(s.cpu.watt, "W"));
            ui.label(opt(s.cpu.fan, "U/min"));
            ui.end_row();
            if let Some(g) = &s.gpu {
                ui.strong(format!("GPU  {}", g.name));
                ui.label(opt(g.load, "%"));
                ui.label(opt(g.temp, "°C"));
                ui.label(opt(g.watt, "W"));
                ui.label(if g.fan.is_some() { opt(g.fan, "U/min") } else { opt(g.fan_pct, "%") });
                ui.end_row();
            }
        });
        ui.add_space(6.0);
        let gb = |mb: u32| format!("{:.1}", mb as f32 / 1024.0).replace('.', ",");
        ui.horizontal(|ui| {
            ui.strong("RAM");
            ui.label(format!("{} von {} GB", gb(s.ram.used), gb(s.ram.total)));
            if let Some((u, t)) = s.gpu.as_ref().and_then(|g| Some((g.vram_used?, g.vram_total?))) {
                ui.add_space(16.0);
                ui.strong("VRAM");
                ui.label(format!("{} von {} GB", gb(u), gb(t)));
            }
            ui.add_space(16.0);
            ui.strong("FPS");
            ui.label(s.fps.map(|f| f.to_string()).unwrap_or_else(|| "–".into()));
        });
    }
}

impl eframe::App for App {
    fn ui(&mut self, ui: &mut egui::Ui, _: &mut eframe::Frame) {
        ui.ctx().request_repaint_after(net::INTERVAL);
        egui::Frame::NONE.inner_margin(18.0).show(ui, |ui| {
            if self.running_twice {
                ui.heading("Der Leistungsmonitor läuft bereits.");
                ui.label("Du kannst dieses Fenster schließen.");
                return;
            }
            let status = self.shared.status.lock().unwrap().clone();
            let (color, text) = match &status {
                Status::Searching => (AMBER, "Display wird gesucht …".to_string()),
                Status::Connected { hello, ip } => (GREEN, format!("Verbunden mit {} ({ip})", hello.name)),
                Status::Busy { by, .. } => (AMBER, format!("Das Display zeigt gerade den PC „{by}“ an")),
                Status::Unreachable(h) => (RED, format!("Unter {h} antwortet kein Display")),
            };
            ui.horizontal(|ui| {
                let (r, _) = ui.allocate_exact_size(egui::vec2(14.0, 14.0), egui::Sense::hover());
                ui.painter().circle_filled(r.center(), 6.0, color);
                ui.label(RichText::new(text).size(18.0).strong());
            });
            if let Status::Connected { hello, ip } = &status {
                ui.horizontal(|ui| {
                    ui.label(RichText::new(format!("Firmware {}", hello.fw)).weak());
                    if ui.link("Einstellungen und Updates öffnen").clicked() {
                        match Command::new("xdg-open").arg(format!("http://{ip}/")).spawn() {
                            Ok(mut c) => {
                                std::thread::spawn(move || c.wait());
                            }
                            Err(_) => self.note = format!("Der Browser ließ sich nicht öffnen. Die Adresse ist http://{ip}/"),
                        }
                    }
                });
            }
            ui.separator();
            Self::values(ui, &self.shared.sample.lock().unwrap().clone());
            ui.separator();

            let (gpu_kind, power) = {
                let i = self.info.lock().unwrap();
                (i.gpu_kind, i.cpu_power.clone())
            };
            if power == CpuPower::Locked {
                ui.horizontal_wrapped(|ui| {
                    ui.label("CPU-Watt sind unter Linux gesperrt.");
                    if ui.button("Einmalig freischalten").clicked() {
                        self.note = match unlock_cpu_power() {
                            Ok(mut c) => {
                                std::thread::spawn(move || c.wait());
                                String::new()
                            }
                            Err(_) => "pkexec wurde nicht gefunden. Die Anleitung zeigt den Weg im Terminal.".into(),
                        };
                    }
                });
            }
            if gpu_kind == "keine" {
                ui.label("Keine unterstützte Grafikkarte gefunden. Bei NVIDIA fehlt meist der offizielle Treiber.");
            }

            let mangohud = fps::Fps::mangohud_installed();
            egui::CollapsingHeader::new("FPS anzeigen").default_open(!mangohud).show(ui, |ui| {
                if !mangohud {
                    ui.label(RichText::new("MangoHud fehlt noch. Installation:").color(AMBER));
                    self.copy_row(ui, "Ubuntu:", "sudo apt install mangohud");
                    self.copy_row(ui, "CachyOS:", "sudo pacman -S mangohud lib32-mangohud");
                }
                ui.label("In Steam beim Spiel unter Eigenschaften, Startoptionen eintragen:");
                self.copy_row(ui, "", fps::STEAM_OPTION);
            });
            ui.collapsing("Display nicht gefunden?", |ui| {
                ui.label("Trage die IP-Adresse ein, die das Display auf seiner Info-Seite zeigt. Leer lassen für die automatische Suche.");
                ui.horizontal(|ui| {
                    ui.text_edit_singleline(&mut self.host_edit);
                    if ui.button("Übernehmen").clicked() {
                        self.saved.host = self.host_edit.trim().into();
                        *self.shared.host.lock().unwrap() = self.saved.host.clone();
                        save_config(&self.saved);
                    }
                });
            });
            if !self.note.is_empty() {
                ui.label(RichText::new(&self.note).color(RED));
            }
        });
        // Letzte Adresse merken, damit der nächste Start sofort verbindet
        let last = *self.shared.last_ip.lock().unwrap();
        if last != self.saved.last_ip {
            self.saved.last_ip = last;
            save_config(&self.saved);
        }
    }
}

fn main() -> eframe::Result {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let has = |f: &str| args.iter().any(|a| a == f);
    if has("--version") {
        println!("Leistungsmonitor {}", env!("CARGO_PKG_VERSION"));
        return Ok(());
    }
    if has("--help") {
        println!("Leistungsmonitor\n  ohne Option        Fenster öffnen\n  --werte            Messwerte einmal als JSON ausgeben\n  --ohne-fenster     nur senden, Status im Terminal\n  --version");
        return Ok(());
    }
    if has("--werte") {
        let mut s = Sensors::new();
        std::thread::sleep(net::INTERVAL);
        println!("{}", serde_json::to_string_pretty(&s.sample(fps::Fps::new().read())).unwrap());
        return Ok(());
    }

    // Der Name existiert nur im Speicher und verschwindet mit dem Programm
    let lock = SocketAddr::from_abstract_name(format!("leistungsmonitor-{}", unsafe { libc::getuid() }))
        .and_then(|a| UnixListener::bind_addr(&a));
    let running_twice = lock.is_err();
    let config = load_config();
    let shared = Arc::new(Shared {
        sample: Default::default(),
        status: Mutex::new(Status::Searching),
        host: Mutex::new(config.host.clone()),
        last_ip: Mutex::new(config.last_ip),
    });
    let info = Arc::new(Mutex::new(Info { gpu_kind: "", cpu_power: CpuPower::Missing }));
    let mut note = String::new();
    if !running_twice {
        if let Err(e) = fps::Fps::install_script() {
            note = format!("Das FPS-Startskript konnte nicht angelegt werden: {e}");
        }
        start_threads(shared.clone(), info.clone());
    }

    if has("--ohne-fenster") {
        if running_twice {
            eprintln!("Der Leistungsmonitor läuft bereits.");
            std::process::exit(1);
        }
        let mut old = None;
        loop {
            let s = Some(shared.status.lock().unwrap().clone());
            if s != old {
                println!("{:?}", s.as_ref().unwrap());
                old = s;
            }
            std::thread::sleep(net::INTERVAL);
        }
    }

    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("Leistungsmonitor")
            .with_app_id("leistungsmonitor")
            .with_inner_size([720.0, 430.0])
            .with_min_inner_size([560.0, 320.0]),
        ..Default::default()
    };
    let result = eframe::run_native(
        "Leistungsmonitor",
        options,
        Box::new(move |cc| {
            cc.egui_ctx.set_visuals(egui::Visuals::dark());
            cc.egui_ctx.set_zoom_factor(1.15);
            Ok(Box::new(App {
                shared,
                info,
                host_edit: config.host.clone(),
                saved: config,
                note,
                copied: None,
                running_twice,
            }))
        }),
    );
    drop(lock); // hält die Sperre, bis das Fenster geschlossen ist
    result
}
