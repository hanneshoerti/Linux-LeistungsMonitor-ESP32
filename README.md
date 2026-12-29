# Linux-Leistungsmonitor für ESP32

Zeigt die Werte deines Gaming-PCs auf einem **Waveshare ESP32-S3-Touch-AMOLED-1.8**. Der PC-Teil ist ein AppImage, das du nur bei Bedarf startest. Eine Datei läuft auf Ubuntu und CachyOS.

![Ansichten des Displays](docs/ansichten.png)

| Wert | Quelle | Voraussetzung |
|---|---|---|
| CPU-Auslastung, Temperatur, Takt | Linux-Kernel | keine |
| CPU-Watt | Intel RAPL | einmal freischalten, siehe unten |
| CPU-Lüfter | Mainboard-Sensor | Der Linux-Treiber muss den Sensorchip kennen |
| GPU-Auslastung, Temperatur, Watt, Takt, Lüfter, VRAM | NVIDIA NVML | offizieller NVIDIA-Treiber |
| Auslastung und Takt der Intel-Grafik | Linux-Kernel | nur wenn keine NVIDIA-Karte da ist |
| RAM | Linux-Kernel | keine |
| FPS | MangoHud | Startoption im Spiel, siehe unten |

Fehlt ein Wert, zeigt das Display einen Strich. Der GPU-Lüfter erscheint in U/min, bei älteren NVIDIA-Treibern in Prozent.

Die runden Anzeigen sind grün, ab 50 % Auslastung gelb, ab 75 % orange und ab 90 % rot. Die Temperatur ist grün, ab 60 °C gelb, ab 75 °C orange und ab 85 °C rot. Die Balken für RAM und VRAM sind grün, ab 75 % gelb und ab 90 % rot.

## 1. Display zum ersten Mal flashen

Das geht einmalig per USB-C. Spätere Updates laufen über die Weboberfläche.

1. Installiere `pipx`. Damit startet gleich das Flash-Werkzeug `esptool`:
   - Ubuntu: `sudo apt install pipx`
   - CachyOS: `sudo pacman -S python-pipx`
2. Halte am Display die **BOOT**-Taste gedrückt, stecke das USB-Kabel ein und lass die Taste los.
3. Flashe die Datei `leistungsmonitor-komplett.bin`:
   ```
   pipx run esptool --chip esp32s3 --port /dev/ttyACM0 write-flash 0x0 leistungsmonitor-komplett.bin
   ```
4. Zieh das Kabel ab und stecke es wieder ein.

Bei „Permission denied“ hilft unter Ubuntu `sudo usermod -aG dialout $USER`, unter CachyOS `sudo usermod -aG uucp $USER`. Melde dich danach neu an.

Die Firmware erkennt beide Board-Versionen (V1 und V2) selbst.

## 2. WLAN am Display wählen

Beim Einschalten probiert das Display alle gespeicherten WLANs durch, das stärkste zuerst. Kennt es keines, zeigt es die Auswahl. Tippe auf dein WLAN und gib das Passwort ein. Es merkt sich bis zu zehn Netze.

Der ESP32-S3 kann nur **2,4 GHz**. PC und Display müssen im selben Heimnetz sein. Ein Gastnetz trennt die Geräte meistens voneinander.

## 3. AppImage starten

1. Lege `Leistungsmonitor-x86_64.AppImage` auf den Desktop.
2. Erlaube die Ausführung: Rechtsklick, Eigenschaften, „Als Programm ausführen“. Oder im Terminal: `chmod +x Leistungsmonitor-x86_64.AppImage`
3. Starte die Datei per Doppelklick. Das Display wird automatisch gefunden.

Schließt du das Fenster, endet auch die Übertragung. Es bleibt nichts im Hintergrund.

Meldet das System einen FUSE-Fehler, installiere `fuse3` oder starte mit `--appimage-extract-and-run`.

### Firewall

Du musst **keinen Port öffnen**. Die Verbindung geht immer vom PC zum Display (TCP 4210), und ausgehende Verbindungen erlaubt ufw in der Standardeinstellung. Die automatische Suche nutzt mDNS, das ufw ebenfalls standardmäßig durchlässt. Klappt das im Netz nicht, sucht die App das Heimnetz selbst ab. Als letzte Möglichkeit trägst du die Adresse von der Info-Seite des Displays in der App ein.

### FPS

1. Installiere MangoHud:
   - Ubuntu: `sudo apt install mangohud`
   - CachyOS: `sudo pacman -S mangohud lib32-mangohud`
2. Starte den Leistungsmonitor einmal. Er legt dabei ein kleines Startskript an.
3. Trage in Steam beim Spiel unter Eigenschaften, Startoptionen ein:
   ```
   ~/.local/share/leistungsmonitor/fps %command%
   ```

Das MangoHud-Overlay bleibt dabei unsichtbar. Mit `LM_OVERLAY=1 ~/.local/share/leistungsmonitor/fps %command%` siehst du zusätzlich dein eigenes Overlay. Steam als Flatpak wird nicht unterstützt. Verwende MangoHud nicht in Spielen, deren Anti-Cheat Overlays verbietet.

### CPU-Watt

Linux gibt den Energiezähler der CPU seit 2020 nur an root heraus, weil sich damit theoretisch andere Programme ausspähen lassen (Sicherheitslücke „PLATYPUS“). Die App bietet dafür den Knopf **Einmalig freischalten**. Er legt nach der Passwortabfrage eine udev-Regel an, die nur deiner Benutzergruppe das Lesen erlaubt. Rückgängig machst du das so, wirksam nach einem Neustart:

```
sudo rm /etc/udev/rules.d/70-leistungsmonitor.rules
```

## 4. Weboberfläche und Updates

Wische am Display auf die zweite Seite. Dort stehen Adresse und vierstelliges Passwort. Nach fünf falschen Eingaben ist die Anmeldung kurz gesperrt. Öffne die Adresse im Browser und melde dich als `admin` an. Du kannst dort WLANs verwalten, die Helligkeit einstellen und Updates einspielen.

Für ein Update wählst du `leistungsmonitor-update.bin`. Fremde Dateien lehnt das Display ab. Startet eine neue Firmware nicht richtig, kehrt es zur vorherigen zurück. Lass es deshalb nach einem Update mindestens 20 Sekunden eingeschaltet.

Die Verbindung im Heimnetz ist unverschlüsselt (HTTP). Gib die Weboberfläche nicht über den Router ins Internet frei.

## Selbst bauen

```
pip install ziglang cargo-zigbuild      # dazu Rust, curl und squashfs-tools
./scripts/build-appimage.sh
./scripts/build-firmware.sh
```

Die Ergebnisse liegen in `dist/`. Die Oberfläche lässt sich ohne Display prüfen:

```
cmake -S firmware/simulator -B build/sim && cmake --build build/sim -j4
mkdir -p build/bilder && ./build/sim/sim bilder build/bilder
```

| Ordner | Inhalt |
|---|---|
| `pc-app/` | AppImage-Programm in Rust |
| `firmware/leistungsmonitor/` | Firmware (Arduino-Core 3.3.13, LVGL 8.4) |
| `firmware/simulator/` | Oberfläche des Displays am PC |

Die Schrift Montserrat steht unter der SIL Open Font License, die Symbole von Font Awesome Free unter CC BY 4.0 und SIL OFL.
