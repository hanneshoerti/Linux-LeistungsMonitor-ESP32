//! FPS kommen aus der Logdatei von MangoHud. Ein kleines Startskript, das
//! man in Steam als Startoption einträgt, schaltet dieses Log ein.
use std::fs;
use std::io::{Read, Seek, SeekFrom};
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::time::{Duration, SystemTime};

pub const STEAM_OPTION: &str = "~/.local/share/leistungsmonitor/fps %command%";

const SCRIPT: &str = r#"#!/bin/sh
# Vom Leistungsmonitor angelegt. Startet ein Spiel mit unsichtbarem MangoHud,
# damit die FPS auf dem Display erscheinen.
# Eigenes MangoHud-Overlay zusätzlich anzeigen:  LM_OVERLAY=1 fps %command%
dir="$HOME/.cache/leistungsmonitor/fps"
mkdir -p "$dir"
find "$dir" -name '*.csv' -mmin +720 -delete 2>/dev/null
command -v mangohud >/dev/null 2>&1 || exec "$@"
log="output_folder=$dir,autostart_log=1,log_interval=100"
if [ "${LM_OVERLAY:-0}" = 1 ]; then
  export MANGOHUD_CONFIG="read_cfg,$log"
else
  export MANGOHUD_CONFIG="fps_only,alpha=0,background_alpha=0,$log"
fi
exec mangohud "$@"
"#;

pub struct Fps {
    dir: PathBuf,
}

fn home() -> PathBuf {
    std::env::var_os("HOME").map(PathBuf::from).unwrap_or_else(|| "/tmp".into())
}

impl Fps {
    pub fn new() -> Self {
        Fps { dir: home().join(".cache/leistungsmonitor/fps") }
    }

    pub fn install_script() -> std::io::Result<()> {
        let dir = home().join(".local/share/leistungsmonitor");
        fs::create_dir_all(&dir)?;
        let f = dir.join("fps");
        fs::write(&f, SCRIPT)?;
        fs::set_permissions(&f, fs::Permissions::from_mode(0o755))
    }

    pub fn mangohud_installed() -> bool {
        std::env::var_os("PATH")
            .map(|p| std::env::split_paths(&p).any(|d| d.join("mangohud").exists()))
            .unwrap_or(false)
    }

    /// Aktuelle FPS, falls gerade ein Spiel in das Log schreibt.
    pub fn read(&self) -> Option<u32> {
        let (path, at) = fs::read_dir(&self.dir)
            .ok()?
            .flatten()
            .map(|e| e.path())
            .filter(|p| {
                let n = p.to_string_lossy();
                n.ends_with(".csv") && !n.ends_with("_summary.csv")
            })
            .filter_map(|p| Some((p.clone(), fs::metadata(&p).ok()?.modified().ok()?)))
            .max_by_key(|x| x.1)?;
        if SystemTime::now().duration_since(at).unwrap_or(Duration::ZERO) > Duration::from_secs(2) {
            return None;
        }
        parse(&head_and_tail(&path).ok()?)
    }
}

fn head_and_tail(p: &Path) -> std::io::Result<(String, String)> {
    let mut f = fs::File::open(p)?;
    let len = f.metadata()?.len();
    let mut head = vec![0; 2048.min(len as usize)];
    f.read_exact(&mut head)?;
    f.seek(SeekFrom::Start(len.saturating_sub(2048)))?;
    let mut tail = vec![];
    f.read_to_end(&mut tail)?;
    Ok((
        String::from_utf8_lossy(&head).into(),
        String::from_utf8_lossy(&tail).into(),
    ))
}

/// Mittelt die letzten zehn Messungen (rund eine Sekunde) über die Bildzeit.
fn parse((head, tail): &(String, String)) -> Option<u32> {
    let cols: Vec<&str> = head.lines().find(|l| l.starts_with("fps,"))?.split(',').collect();
    let end = tail.rfind('\n')?; // eine halb geschriebene letzte Zeile ignorieren
    let vals: Vec<f64> = tail[..end]
        .lines()
        .rev()
        .take(10)
        .filter(|l| l.split(',').count() == cols.len())
        .filter_map(|l| l.split(',').next()?.parse().ok())
        .filter(|f: &f64| f.is_finite() && *f > 0.0)
        .collect();
    if vals.is_empty() {
        return None;
    }
    let time: f64 = vals.iter().map(|f| 1.0 / f).sum();
    Some((vals.len() as f64 / time).round() as u32)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn mango_log() {
        let head = "os,cpu,gpu\nUbuntu,i7,RTX\nfps,frametime,elapsed\n";
        let s = format!("{head}100,10,1\n50,20,2\n9");
        assert_eq!(parse(&(s.clone(), s)), Some(67));
        assert_eq!(parse(&(head.into(), head.into())), None);
    }
}
