//! Findet das Display und schickt ihm die Messwerte.
//!
//! Die Verbindung geht immer vom PC zum Display. Dadurch muss am PC kein
//! Port für eingehende Verbindungen offen sein, auch nicht bei aktiver ufw.
use crate::sensors::Sample;
use serde::Deserialize;
use std::io::{BufRead, BufReader, Write};
use std::net::{IpAddr, Ipv4Addr, SocketAddr, TcpStream, ToSocketAddrs};
use std::sync::{mpsc, Arc, Mutex};
use std::time::{Duration, Instant};

pub const PORT: u16 = 4210;
pub const SERVICE: &str = "_lmonitor._tcp.local.";
pub const INTERVAL: Duration = Duration::from_millis(500);

#[derive(Deserialize, Clone, Debug, Default, PartialEq)]
pub struct Hello {
    pub dev: String,
    #[serde(default)]
    pub name: String,
    #[serde(default)]
    pub fw: String,
    /// Name des PCs, der das Display gerade benutzt
    #[serde(default)]
    pub busy: Option<String>,
}

#[derive(Clone, Debug, PartialEq)]
pub enum Status {
    Searching,
    Connected { hello: Hello, ip: IpAddr },
    Busy { by: String, ip: IpAddr },
    Unreachable(String),
}

pub struct Shared {
    pub sample: Mutex<Sample>,
    pub status: Mutex<Status>,
    /// Feste Adresse aus den Einstellungen; leer bedeutet automatische Suche
    pub host: Mutex<String>,
    pub last_ip: Mutex<Option<IpAddr>>,
}

impl Shared {
    fn set(&self, s: Status) {
        *self.status.lock().unwrap() = s;
    }
}

struct Link {
    tx: TcpStream,
    rx: BufReader<TcpStream>,
    hello: Hello,
}

fn open(ip: IpAddr, timeout: Duration) -> Option<Link> {
    let tx = TcpStream::connect_timeout(&SocketAddr::new(ip, PORT), timeout).ok()?;
    tx.set_nodelay(true).ok()?;
    tx.set_read_timeout(Some(Duration::from_secs(3))).ok()?;
    tx.set_write_timeout(Some(Duration::from_secs(3))).ok()?;
    let mut rx = BufReader::new(tx.try_clone().ok()?);
    let mut line = String::new();
    // Begrenzt, falls auf dem Port ein fremdes Gerät antwortet
    std::io::Read::take(&mut rx, 1024).read_line(&mut line).ok()?;
    let hello: Hello = serde_json::from_str(&line).ok()?;
    (hello.dev == "leistungsmonitor").then_some(Link { tx, rx, hello })
}

fn resolve(host: &str) -> Option<IpAddr> {
    let host = host.trim();
    host.parse().ok().or_else(|| {
        (host, PORT).to_socket_addrs().ok()?.map(|a| a.ip()).find(|a| a.is_ipv4())
    })
}

fn find_mdns(wait: Duration) -> Vec<IpAddr> {
    let Ok(d) = mdns_sd::ServiceDaemon::new() else { return vec![] };
    let mut out = vec![];
    if let Ok(rx) = d.browse(SERVICE) {
        let end = Instant::now() + wait;
        while let Ok(ev) = rx.recv_timeout(end.saturating_duration_since(Instant::now())) {
            if let mdns_sd::ServiceEvent::ServiceResolved(s) = ev {
                out.extend(s.get_addresses_v4().into_iter().map(IpAddr::V4));
                if !out.is_empty() {
                    break;
                }
            }
        }
    }
    let _ = d.shutdown();
    out
}

/// Alle Nachbaradressen im eigenen /24-Netz.
pub fn neighbours(ip: Ipv4Addr) -> Vec<Ipv4Addr> {
    let o = ip.octets();
    (1..255)
        .filter(|n| *n != o[3])
        .map(|n| Ipv4Addr::new(o[0], o[1], o[2], n))
        .collect()
}

fn virtual_iface(name: &str) -> bool {
    ["docker", "br-", "veth", "virbr", "tun", "wg", "tailscale", "zt"]
        .iter()
        .any(|p| name.starts_with(p))
}

/// Rückfallebene, wenn mDNS im Router oder in der Firewall gesperrt ist.
fn find_scan() -> Vec<IpAddr> {
    let own: Vec<Ipv4Addr> = if_addrs::get_if_addrs()
        .unwrap_or_default()
        .into_iter()
        .filter(|i| !i.is_loopback() && !virtual_iface(&i.name))
        .filter_map(|i| match i.ip() {
            IpAddr::V4(v) if v.is_private() => Some(v),
            _ => None,
        })
        .collect();
    let all: Vec<Ipv4Addr> = own.into_iter().flat_map(neighbours).collect();
    let (tx, rx) = mpsc::channel();
    std::thread::scope(|s| {
        for part in all.chunks(all.len().div_ceil(64).max(1)) {
            let tx = tx.clone();
            s.spawn(move || {
                for ip in part {
                    if open(IpAddr::V4(*ip), Duration::from_millis(400)).is_some() {
                        let _ = tx.send(IpAddr::V4(*ip));
                    }
                }
            });
        }
    });
    drop(tx);
    rx.into_iter().collect()
}

/// Läuft in einem eigenen Thread, bis das Programm endet.
pub fn run(shared: Arc<Shared>) {
    // Erst verbinden, wenn die erste Messung vorliegt
    while shared.sample.lock().unwrap().v == 0 {
        std::thread::sleep(Duration::from_millis(50));
    }
    loop {
        let host = shared.host.lock().unwrap().clone();
        if host.trim().is_empty() {
            let last = *shared.last_ip.lock().unwrap();
            let mut link = last.and_then(|ip| Some((ip, open(ip, Duration::from_secs(1))?)));
            if link.is_none() {
                shared.set(Status::Searching);
                for find in [|| find_mdns(Duration::from_secs(4)), find_scan] {
                    link = find()
                        .into_iter()
                        .find_map(|ip| Some((ip, open(ip, Duration::from_secs(2))?)));
                    if link.is_some() {
                        break;
                    }
                }
            }
            if let Some((ip, l)) = link {
                *shared.last_ip.lock().unwrap() = Some(ip);
                serve(&shared, ip, l, &host);
            }
        } else {
            let link = resolve(&host).and_then(|ip| Some((ip, open(ip, Duration::from_secs(2))?)));
            match link {
                Some((ip, l)) => serve(&shared, ip, l, &host),
                None => shared.set(Status::Unreachable(host)),
            }
        }
        std::thread::sleep(Duration::from_secs(2));
    }
}

fn serve(shared: &Shared, ip: IpAddr, mut l: Link, host: &str) {
    if let Some(by) = l.hello.busy {
        shared.set(Status::Busy { by, ip });
        return;
    }
    shared.set(Status::Connected { hello: l.hello, ip });
    let _ = l.rx.get_ref().set_read_timeout(Some(Duration::from_millis(1)));
    while *shared.host.lock().unwrap() == host {
        let start = Instant::now();
        let mut msg = serde_json::to_vec(&*shared.sample.lock().unwrap()).unwrap_or_default();
        msg.push(b'\n');
        if l.tx.write_all(&msg).is_err() {
            break;
        }
        // Null Bytes heißt: Das Display hat die Verbindung beendet
        match l.rx.fill_buf() {
            Ok([]) => break,
            Ok(b) => {
                let n = b.len();
                l.rx.consume(n);
            }
            Err(e) if matches!(e.kind(), std::io::ErrorKind::WouldBlock | std::io::ErrorKind::TimedOut) => {}
            Err(_) => break,
        }
        std::thread::sleep(INTERVAL.saturating_sub(start.elapsed()));
    }
    shared.set(Status::Searching);
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn subnet() {
        let n = neighbours(Ipv4Addr::new(192, 168, 1, 20));
        assert_eq!(n.len(), 253);
        assert!(!n.contains(&Ipv4Addr::new(192, 168, 1, 20)));
    }
    #[test]
    fn hello() {
        let h: Hello = serde_json::from_str(r#"{"dev":"leistungsmonitor","fw":"1.0.0","busy":"pc2"}"#).unwrap();
        assert_eq!(h.busy.as_deref(), Some("pc2"));
    }
}
