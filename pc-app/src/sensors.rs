//! Liest CPU, RAM, Lüfter und GPU ohne Root-Rechte aus.
use serde::Serialize;
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Instant;

#[derive(Serialize, Clone, Debug, Default, PartialEq)]
pub struct Cpu {
    pub name: String,
    pub load: Option<f32>,
    pub temp: Option<f32>,
    pub watt: Option<f32>,
    /// Umdrehungen pro Minute
    pub fan: Option<u32>,
    pub mhz: Option<u32>,
}

#[derive(Serialize, Clone, Debug, Default, PartialEq)]
pub struct Gpu {
    pub name: String,
    pub load: Option<f32>,
    pub temp: Option<f32>,
    pub watt: Option<f32>,
    /// Prozent, nur NVIDIA
    pub fan_pct: Option<u32>,
    /// Umdrehungen pro Minute, falls der Treiber sie liefert
    pub fan: Option<u32>,
    pub mhz: Option<u32>,
    pub vram_used: Option<u32>,
    pub vram_total: Option<u32>,
}

#[derive(Serialize, Clone, Debug, Default, PartialEq)]
pub struct Ram {
    pub used: u32,
    pub total: u32,
}

#[derive(Serialize, Clone, Debug, Default)]
pub struct Sample {
    pub v: u8,
    pub host: String,
    pub cpu: Cpu,
    pub gpu: Option<Gpu>,
    pub ram: Ram,
    pub fps: Option<u32>,
}

/// Kurzbeschreibung, warum ein Wert fehlt. Wird in der Oberfläche angezeigt.
#[derive(Clone, Debug, Default, PartialEq)]
pub enum CpuPower {
    #[default]
    Missing,
    Locked,
    Ok,
}

fn read(p: impl AsRef<Path>) -> Option<String> {
    fs::read_to_string(p).ok().map(|s| s.trim().to_string())
}
fn read_num(p: impl AsRef<Path>) -> Option<f64> {
    read(p)?.parse().ok()
}
fn list(p: impl AsRef<Path>) -> Vec<PathBuf> {
    let mut v: Vec<PathBuf> = fs::read_dir(p)
        .map(|d| d.flatten().map(|e| e.path()).collect())
        .unwrap_or_default();
    v.sort();
    v
}

pub fn clean_name(s: &str) -> String {
    let mut s = s.replace("(R)", "").replace("(TM)", "").replace("(tm)", "");
    if let Some(i) = s.find('@') {
        s.truncate(i);
    }
    s = s.replace("NVIDIA ", "").replace("GeForce ", "").replace("Intel ", "");
    s.split_whitespace()
        .filter(|w| !["CPU", "Processor", "Gen"].contains(w) && !w.ends_with("th") && !w.ends_with("rd"))
        .collect::<Vec<_>>()
        .join(" ")
}

/// Zähler-Differenz, die den Überlauf des RAPL-Registers berücksichtigt.
pub fn energy_delta(old: f64, new: f64, max: f64) -> f64 {
    if new >= old {
        new - old
    } else {
        (max - old + new).max(0.0)
    }
}

pub fn parse_stat(s: &str) -> Option<(u64, u64)> {
    let v: Vec<u64> = s
        .lines()
        .next()?
        .strip_prefix("cpu ")?
        .split_whitespace()
        .filter_map(|x| x.parse().ok())
        .collect();
    if v.len() < 5 {
        return None;
    }
    // guest-Zeit steckt schon in user, deshalb nur die ersten acht Felder
    let total: u64 = v.iter().take(8).sum();
    let idle = v[3] + v[4];
    Some((total - idle, total))
}

pub fn parse_meminfo(s: &str) -> Option<Ram> {
    let get = |k: &str| -> Option<u64> {
        s.lines()
            .find(|l| l.starts_with(k))?
            .split_whitespace()
            .nth(1)?
            .parse()
            .ok()
    };
    let total = get("MemTotal:")?;
    let avail = get("MemAvailable:")?;
    Some(Ram {
        used: (total.saturating_sub(avail) / 1024) as u32,
        total: (total / 1024) as u32,
    })
}

/// Eine Grafik-Engine aus /proc/<pid>/fdinfo.
#[derive(Default, Clone, Debug, PartialEq)]
pub struct Fdinfo {
    pub driver: String,
    pub pdev: String,
    pub client: String,
    pub render_ns: Option<u64>,
    pub render_cycles: Option<(u64, u64)>,
}

pub fn parse_fdinfo(s: &str) -> Option<Fdinfo> {
    let mut f = Fdinfo::default();
    let (mut cyc, mut tot) = (None, None);
    for l in s.lines() {
        let Some((k, v)) = l.split_once(':') else { continue };
        let v = v.trim();
        let num = || v.split_whitespace().next().and_then(|x| x.parse::<u64>().ok());
        match k {
            "drm-driver" => f.driver = v.into(),
            "drm-pdev" => f.pdev = v.into(),
            "drm-client-id" => f.client = v.into(),
            "drm-engine-render" => f.render_ns = num(),
            "drm-cycles-rcs" => cyc = num(),
            "drm-total-cycles-rcs" => tot = num(),
            _ => {}
        }
    }
    if let (Some(c), Some(t)) = (cyc, tot) {
        f.render_cycles = Some((c, t));
    }
    (!f.driver.is_empty() && !f.client.is_empty()).then_some(f)
}

struct IntelGpu {
    name: String,
    card: PathBuf,
    driver: String,
    pdev: String,
    hwmon: Option<PathBuf>,
    clients: HashMap<String, Fdinfo>,
    at: Instant,
    energy: Option<(f64, Instant)>,
}

impl IntelGpu {
    fn find(root: &Path) -> Option<Self> {
        let mut found: Vec<Self> = vec![];
        for card in list(root.join("sys/class/drm")) {
            let n = card.file_name()?.to_string_lossy().to_string();
            if !n.starts_with("card") || n.contains('-') {
                continue;
            }
            let dev = card.join("device");
            if read(dev.join("vendor")).as_deref() != Some("0x8086") {
                continue;
            }
            let uevent = read(dev.join("uevent")).unwrap_or_default();
            let field = |k: &str| {
                uevent
                    .lines()
                    .find_map(|l| l.strip_prefix(k))
                    .unwrap_or("")
                    .to_string()
            };
            let hwmon = list(dev.join("hwmon")).into_iter().next();
            found.push(IntelGpu {
                name: if hwmon.is_some() { "Intel Arc" } else { "Intel Grafik" }.into(),
                card,
                driver: field("DRIVER="),
                pdev: field("PCI_SLOT_NAME="),
                hwmon,
                clients: HashMap::new(),
                at: Instant::now(),
                energy: None,
            });
        }
        // Eine Arc-Karte (mit eigenen Sensoren) geht vor die eingebaute Grafik
        found.sort_by_key(|g| g.hwmon.is_none());
        found.into_iter().next()
    }

    fn scan(&self, root: &Path) -> HashMap<String, Fdinfo> {
        let mut out = HashMap::new();
        for p in list(root.join("proc")) {
            let pid = p.file_name().map(|n| n.to_string_lossy().to_string()).unwrap_or_default();
            if !pid.bytes().all(|b| b.is_ascii_digit()) {
                continue;
            }
            let Ok(fds) = fs::read_dir(p.join("fd")) else { continue };
            for fd in fds.flatten() {
                let is_dri = fs::read_link(fd.path())
                    .map(|t| t.to_string_lossy().contains("/dev/dri/"))
                    .unwrap_or(false);
                if !is_dri {
                    continue;
                }
                if let Some(f) = read(p.join("fdinfo").join(fd.file_name())).and_then(|s| parse_fdinfo(&s)) {
                    if f.driver == self.driver && (f.pdev.is_empty() || f.pdev == self.pdev) {
                        out.insert(f.client.clone(), f);
                    }
                }
            }
        }
        out
    }

    fn sample(&mut self, root: &Path) -> Gpu {
        let now = Instant::now();
        let cur = self.scan(root);
        let dt = now.duration_since(self.at).as_nanos() as f64;
        let load = (!self.clients.is_empty() && dt > 0.0).then(|| intel_load(&self.clients, &cur, dt));
        self.clients = cur;
        self.at = now;

        let mut g = Gpu {
            name: self.name.clone(),
            load,
            ..Default::default()
        };
        g.mhz = read_num(self.card.join("gt_act_freq_mhz"))
            .or_else(|| read_num(self.card.join("device/tile0/gt0/freq0/act_freq")))
            .map(|x| x as u32);
        if let Some(h) = &self.hwmon {
            g.temp = ["temp1_input", "temp2_input"]
                .iter()
                .find_map(|f| read_num(h.join(f)))
                .map(|t| (t / 1000.0) as f32);
            g.fan = read_num(h.join("fan1_input")).map(|x| x as u32);
            if let Some(e) = read_num(h.join("energy1_input")) {
                if let Some((old, at)) = self.energy {
                    let s = now.duration_since(at).as_secs_f64();
                    if s > 0.0 && e >= old {
                        g.watt = Some(((e - old) / 1e6 / s) as f32);
                    }
                }
                self.energy = Some((e, now));
            }
        }
        g
    }
}

pub fn intel_load(old: &HashMap<String, Fdinfo>, new: &HashMap<String, Fdinfo>, dt_ns: f64) -> f32 {
    let mut load = 0.0;
    for (id, n) in new {
        let Some(o) = old.get(id) else { continue };
        if let (Some(a), Some(b)) = (o.render_ns, n.render_ns) {
            load += b.saturating_sub(a) as f64 / dt_ns;
        } else if let (Some((a, ta)), Some((b, tb))) = (o.render_cycles, n.render_cycles) {
            let t = tb.saturating_sub(ta);
            if t > 0 {
                load += b.saturating_sub(a) as f64 / t as f64;
            }
        }
    }
    (load * 100.0).clamp(0.0, 100.0) as f32
}

enum GpuSource {
    Nvidia(Box<nvml_wrapper::Nvml>),
    Intel(IntelGpu),
    None,
}

fn nvidia_sample(nvml: &nvml_wrapper::Nvml) -> Option<Gpu> {
    use nvml_wrapper::enum_wrappers::device::{Clock, TemperatureSensor};
    let d = nvml.device_by_index(0).ok()?;
    let mem = d.memory_info().ok();
    Some(Gpu {
        name: clean_name(&d.name().unwrap_or_else(|_| "NVIDIA".into())),
        load: d.utilization_rates().ok().map(|u| u.gpu as f32),
        temp: d.temperature(TemperatureSensor::Gpu).ok().map(|t| t as f32),
        watt: d.power_usage().ok().map(|mw| mw as f32 / 1000.0),
        fan_pct: d.fan_speed(0).ok(),
        fan: d.fan_speed_rpm(0).ok(), // braucht einen neueren Treiber
        mhz: d.clock_info(Clock::Graphics).ok(),
        vram_used: mem.as_ref().map(|m| (m.used / 1048576) as u32),
        vram_total: mem.as_ref().map(|m| (m.total / 1048576) as u32),
    })
}

pub struct Sensors {
    root: PathBuf,
    host: String,
    cpu_name: String,
    cpu_temp: Option<PathBuf>,
    fan: Option<PathBuf>,
    rapl: Option<PathBuf>,
    stat: Option<(u64, u64)>,
    energy: Option<(f64, Instant)>,
    gpu: GpuSource,
    pub cpu_power: CpuPower,
}

impl Sensors {
    pub fn new() -> Self {
        Self::with_root(Path::new("/"), true)
    }

    pub fn with_root(root: &Path, nvidia: bool) -> Self {
        let cpu_name = read(root.join("proc/cpuinfo"))
            .and_then(|s| {
                s.lines()
                    .find(|l| l.starts_with("model name"))
                    .and_then(|l| l.split_once(':'))
                    .map(|x| clean_name(x.1))
            })
            .unwrap_or_else(|| "CPU".into());
        let nv = nvidia
            .then(|| {
                // Ubuntu liefert ohne Entwicklerpaket nur die Datei mit .1 am Ende
                nvml_wrapper::Nvml::builder()
                    .lib_path("libnvidia-ml.so.1".as_ref())
                    .init()
                    .ok()
            })
            .flatten()
            .filter(|n| n.device_count().unwrap_or(0) > 0);
        let gpu = match nv {
            Some(n) => GpuSource::Nvidia(Box::new(n)),
            None => IntelGpu::find(root).map(GpuSource::Intel).unwrap_or(GpuSource::None),
        };
        let mut s = Sensors {
            root: root.into(),
            host: read(root.join("proc/sys/kernel/hostname")).unwrap_or_else(|| "PC".into()),
            cpu_name,
            cpu_temp: find_cpu_temp(root),
            fan: find_fan(root),
            rapl: find_rapl(root),
            stat: None,
            energy: None,
            gpu,
            cpu_power: CpuPower::Missing,
        };
        s.sample(None); // Startwerte für die Differenzen
        s
    }

    pub fn gpu_kind(&self) -> &'static str {
        match self.gpu {
            GpuSource::Nvidia(_) => "NVIDIA",
            GpuSource::Intel(_) => "Intel",
            GpuSource::None => "keine",
        }
    }

    pub fn sample(&mut self, fps: Option<u32>) -> Sample {
        let now = Instant::now();
        let stat = read(self.root.join("proc/stat")).and_then(|s| parse_stat(&s));
        let load = match (self.stat, stat) {
            (Some((b0, t0)), Some((b1, t1))) if t1 > t0 => {
                Some((b1.saturating_sub(b0) as f32 / (t1 - t0) as f32 * 100.0).clamp(0.0, 100.0))
            }
            _ => None,
        };
        self.stat = stat;

        let mut watt = None;
        self.cpu_power = match &self.rapl {
            None => CpuPower::Missing,
            Some(dir) => match read_num(dir.join("energy_uj")) {
                None => CpuPower::Locked,
                Some(e) => {
                    if let Some((old, at)) = self.energy {
                        let max = read_num(dir.join("max_energy_range_uj")).unwrap_or(0.0);
                        let s = now.duration_since(at).as_secs_f64();
                        if s > 0.0 {
                            watt = Some((energy_delta(old, e, max) / 1e6 / s) as f32);
                        }
                    }
                    self.energy = Some((e, now));
                    CpuPower::Ok
                }
            },
        };

        let freqs: Vec<f64> = list(self.root.join("sys/devices/system/cpu/cpufreq"))
            .iter()
            .filter_map(|p| read_num(p.join("scaling_cur_freq")))
            .collect();
        let mhz = freqs.iter().cloned().reduce(f64::max).map(|k| (k / 1000.0) as u32);

        let gpu = match &mut self.gpu {
            GpuSource::Nvidia(n) => nvidia_sample(n),
            GpuSource::Intel(g) => Some(g.sample(&self.root)),
            GpuSource::None => None,
        };

        Sample {
            v: 1,
            host: self.host.clone(),
            cpu: Cpu {
                name: self.cpu_name.clone(),
                load,
                temp: self.cpu_temp.as_ref().and_then(read_num).map(|t| (t / 1000.0) as f32),
                watt,
                fan: self.fan.as_ref().and_then(read_num).map(|x| x as u32),
                mhz,
            },
            gpu,
            ram: read(self.root.join("proc/meminfo"))
                .and_then(|s| parse_meminfo(&s))
                .unwrap_or_default(),
            fps,
        }
    }
}

fn find_rapl(root: &Path) -> Option<PathBuf> {
    list(root.join("sys/class/powercap"))
        .into_iter()
        .filter(|p| p.file_name().is_some_and(|n| n.to_string_lossy().starts_with("intel-rapl:")))
        .find(|p| read(p.join("name")).is_some_and(|n| n.starts_with("package")))
}

fn find_cpu_temp(root: &Path) -> Option<PathBuf> {
    let mons = list(root.join("sys/class/hwmon"));
    for (chip, label) in [("coretemp", "Package id 0"), ("k10temp", "Tctl"), ("zenpower", "Tdie")] {
        for m in mons.iter().filter(|m| read(m.join("name")).as_deref() == Some(chip)) {
            for f in list(m) {
                let n = f.file_name().unwrap_or_default().to_string_lossy().to_string();
                if n.starts_with("temp") && n.ends_with("_label") && read(&f).as_deref() == Some(label) {
                    return Some(m.join(n.replace("_label", "_input")));
                }
            }
            let t = m.join("temp1_input");
            if t.exists() {
                return Some(t);
            }
        }
    }
    None
}

/// Bevorzugt einen als CPU beschrifteten Lüfter, sonst den ersten, der sich dreht.
fn find_fan(root: &Path) -> Option<PathBuf> {
    let mut spinning = None;
    for m in list(root.join("sys/class/hwmon")) {
        // Lüfter von Grafikkarten gehören nicht zur CPU
        let name = read(m.join("name")).unwrap_or_default();
        if ["nouveau", "amdgpu", "i915", "xe"].contains(&name.as_str()) {
            continue;
        }
        for f in list(&m) {
            let n = f.file_name().unwrap_or_default().to_string_lossy().to_string();
            if !(n.starts_with("fan") && n.ends_with("_input")) {
                continue;
            }
            let label = read(m.join(n.replace("_input", "_label"))).unwrap_or_default();
            if label.to_lowercase().contains("cpu") {
                return Some(f);
            }
            if spinning.is_none() && read_num(&f).unwrap_or(0.0) > 0.0 {
                spinning = Some(f);
            }
        }
    }
    spinning
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names() {
        assert_eq!(clean_name("Intel(R) Core(TM) i7-9700K CPU @ 3.60GHz"), "Core i7-9700K");
        assert_eq!(clean_name("13th Gen Intel(R) Core(TM) i5-13600K"), "Core i5-13600K");
        assert_eq!(clean_name("NVIDIA GeForce RTX 4070"), "RTX 4070");
    }

    #[test]
    fn stat_and_mem() {
        assert_eq!(parse_stat("cpu  10 0 10 70 10 0 0 0 5 0\ncpu0 1"), Some((20, 100)));
        let r = parse_meminfo("MemTotal: 32768000 kB\nMemFree: 1 kB\nMemAvailable: 16384000 kB\n").unwrap();
        assert_eq!((r.used, r.total), (16000, 32000));
    }

    #[test]
    fn rapl_wrap() {
        assert_eq!(energy_delta(90.0, 10.0, 100.0), 20.0);
        assert_eq!(energy_delta(10.0, 30.0, 100.0), 20.0);
    }

    #[test]
    fn intel_fdinfo() {
        let i915 = |ns| format!("pos: 0\ndrm-driver: i915\ndrm-client-id: 7\ndrm-pdev: 0000:00:02.0\ndrm-engine-render: {ns} ns\n");
        let xe = |c, t| format!("drm-driver: xe\ndrm-client-id: 9\ndrm-cycles-rcs: {c}\ndrm-total-cycles-rcs: {t}\n");
        let m = |a: String, b: String| {
            [a, b].iter().map(|s| parse_fdinfo(s).unwrap()).map(|f| (f.client.clone(), f)).collect::<HashMap<_, _>>()
        };
        let old = m(i915(0), xe(100, 1000));
        let new = m(i915(250_000_000), xe(200, 2000));
        let l = intel_load(&old, &new, 1e9);
        assert!((l - 35.0).abs() < 0.01, "{l}");
    }

    #[test]
    fn fake_pc() {
        let root = std::env::temp_dir().join(format!("lm-test-{}", std::process::id()));
        let w = |p: &str, s: &str| {
            let f = root.join(p);
            fs::create_dir_all(f.parent().unwrap()).unwrap();
            fs::write(f, s).unwrap();
        };
        w("proc/stat", "cpu  0 0 0 100 0 0 0 0 0 0\n");
        w("proc/cpuinfo", "model name\t: Intel(R) Core(TM) i7-12700K\n");
        w("proc/meminfo", "MemTotal: 2048 kB\nMemAvailable: 1024 kB\n");
        w("sys/class/hwmon/hwmon0/name", "nct6798\n");
        w("sys/class/hwmon/hwmon0/fan1_input", "0\n");
        w("sys/class/hwmon/hwmon0/fan2_input", "950\n");
        w("sys/class/hwmon/hwmon1/name", "coretemp\n");
        w("sys/class/hwmon/hwmon1/temp1_label", "Package id 0\n");
        w("sys/class/hwmon/hwmon1/temp1_input", "61000\n");
        w("sys/class/powercap/intel-rapl:0/name", "package-0\n");
        w("sys/class/powercap/intel-rapl:0/energy_uj", "1000000\n");
        w("sys/class/powercap/intel-rapl:0/max_energy_range_uj", "9000000\n");
        let mut s = Sensors::with_root(&root, false);
        w("proc/stat", "cpu  30 0 0 170 0 0 0 0 0 0\n");
        w("sys/class/powercap/intel-rapl:0/energy_uj", "2000000\n");
        let r = s.sample(Some(60));
        assert!((r.cpu.load.unwrap() - 30.0).abs() < 0.01);
        assert_eq!(r.cpu.temp, Some(61.0));
        assert_eq!(r.cpu.fan, Some(950));
        assert!(r.cpu.watt.unwrap() > 0.0);
        assert_eq!(s.cpu_power, CpuPower::Ok);
        assert!(r.gpu.is_none());
        fs::remove_file(root.join("sys/class/powercap/intel-rapl:0/energy_uj")).unwrap();
        assert_eq!(s.sample(None).cpu.watt, None);
        assert_eq!(s.cpu_power, CpuPower::Locked);
        fs::remove_dir_all(root).unwrap();
    }
}
