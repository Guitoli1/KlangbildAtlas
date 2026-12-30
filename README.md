# Klangbild Atlas

Die eigene **IR-Sammlung sehen, durchhören und formen**. Klangbild Atlas liest einen ganzen Ordner mit
Impulsantworten ein, zeigt jede als Kurve und als Punkt auf einer Klangkarte, mischt zwei davon und macht
daraus neue IRs. Audio Unit für Logic Pro (außerdem VST3 und Standalone), gebaut mit [JUCE](https://juce.com).

![Klangbild Atlas](docs/screenshot.png)

## Funktionen

| Bereich | Was passiert |
|---|---|
| **Bibliothek** | Ordner wählen (Unterordner inklusive) oder hineinziehen. Suchen, sortieren nach Name, dunkel/hell, bauchig oder **ähnlich wie A**. **Passt zum Amp** stellt die IRs nach vorn, die mit deinem zuletzt in Kompass, Duo oder Kanalzug geladenen Amp am besten klingen (grün auf der Karte). Klick lädt in das gewählte Fach, mit *Vorige/Nächste* durchhören |
| **Sterne und Notizen** | Klick auf den Stern links in der Zeile: ein bis fünf Sterne und eine kurze Notiz, zum Beispiel „gut für den Refrain“. *Sterne* filtert (ab drei, nur fünf, mit Notiz), *Beste zuerst* sortiert, die Suche findet auch Notizen. Sie stehen genauso in Box, Lupe und im Kanalzug. Die Dateien selbst bleiben unverändert, auch wenn du Ordner umbenennst, bleibt die Wertung erhalten. Frühere Favoriten haben fünf Sterne |
| **Blindtest** | Zwei bis vier IRs treten nur als Nummern an, gleich laut und in zufälliger Reihenfolge: selbst gewählt (Rechtsklick in der Liste), deine besten, ähnliche wie A oder zufällig. Anhören, Sterne vergeben, dann *Auflösen*. Die Sterne gelten danach auf Wunsch für die Sammlung. Beim Schließen ist alles wie vorher, oder du behältst den Gewinner. |
| **Fach A / B** | Das goldene Fach ist gewählt, Anklicken wechselt. Beide werden automatisch zeitlich und in der Polarität ausgerichtet |
| **Kurve** | Frequenzgang von A (rot), B (grün) und dem Ergebnis (hell). Vier EQ-Punkte sowie Low und High Cut direkt ziehen; Mausrad ändert die Güte, Doppelklick stellt neutral. Maus über einer Listenzeile zeigt deren Kurve gestrichelt |
| **Impuls** | Zeitverlauf des Ergebnisses; goldene Linie ziehen kürzt die IR |
| **Karte** | Jede IR als Punkt: links dunkel, rechts hell, unten schlank, oben bauchig. Anklicken lädt |
| **Mikrofon** | Mehrere IRs derselben Box werden zu einer Fahrt, z. B. von der Mitte zum Rand. *Reihe finden* sucht die Stellungen im Ordner selbst, *Station dazu* nimmt den jetzigen Klang. Mikrofon ziehen, der Klang wandert stufenlos mit. *Fahrt sichern* schreibt eine `.kbmic`-Datei für Klangbild Box und den Kanalzug |
| **Box tauschen** | Für fertige Aufnahmen: rechnet die alte Box heraus und setzt die aus Fach A und B ein. *Box hören* drücken und die Spur abspielen, Atlas hört 6 bis 24 Sekunden zu und sucht die Box in deiner Sammlung. Ein Klick auf das Feld zeigt die fünf wahrscheinlichsten, oder du gibst die alte Box selbst an (*aus Fach A/B*). Die Lautstärke bleibt gleich. *WAV sichern* schreibt den Tausch als IR |
| **Passt in den Mix** | Ordnet die Sammlung danach, welche Box die Lücken in deinem Song füllt. Den Song ohne Gitarre als Datei laden, oder Atlas kurz auf die Stereo-Summe legen, die Gitarre stumm schalten und *Hören* drücken. Im Sichtfenster stehen dann Song (Fläche) und Gitarre (Linie). Die Ordnung gibt es danach auch in Box und Kanalzug |
| **Aufräumen** | Findet IRs, die doppelt sind oder praktisch gleich klingen, und zeigt sie in Gruppen. Einer je Gruppe bleibt, die übrigen blendest du aus: Sie verschwinden aus allen Klangbild-Listen, **die Dateien bleiben liegen** und alte Projekte klingen wie bisher. *Ausgeblendete* holt sie zurück. Rechtsklick legt eine einzelne Datei nach Rückfrage in den Papierkorb |
| **Regler** | A/B, **Boxengröße** (70–140 %, verschiebt die Resonanzen), Länge, Low Cut, High Cut, Ausgang |
| **Schalter** | Klang *Bearbeitet/Original*, Phase *Minimal/Normal* (Minimalphase entfernt den Vorlauf), Phase B |
| **WAV sichern** | Schreibt genau die IR, die gerade zu hören ist: Mono, 24 Bit, in der Projekt-Samplerate. Die Originale bleiben unverändert |

![Passt in den Mix](docs/mix.png)

- Wie gut klappt der Tausch? Ist die alte IR bekannt, blieb im Test ein Unterschied von rund 0,2 dB zur echten Aufnahme mit der neuen Box. Steckt die alte Box in
  deiner Sammlung, stand sie bei zwölf Sekunden in zwei von drei Fällen auf Platz 1 und fast immer unter den ersten fünf. Ist sie nicht dabei, wird sie nur ungefähr geschätzt.
- Am besten eine Stelle nehmen, an der die Gitarre allein und viel Verschiedenes spielt. Hall und mehrere Mikrofone erschweren das Erkennen.
- Die Zwischenstufen einer Mikrofonfahrt sind berechnet, nicht gemessen: Der Frequenzgang wandert gleichmäßig von Station zu Station. Bis zu acht Stationen.
- WAV, AIFF, FLAC. Dateien über 5 Sekunden gelten nicht als Boxen-IR und werden übersprungen; Stereo-IRs werden zu Mono gemischt.
- Alle IRs werden auf gleiche Energie gebracht, damit der Vergleich nicht an der Lautstärke hängt.
- Keine Latenz. Das Projekt merkt sich die Pfade der IRs, nicht die Dateien selbst. Die alte Box beim Tauschen steckt im Projekt.
- Zum Bearbeiten gedacht, nicht zum Automatisieren: Außer *Ausgang* berechnet jeder Regler die IR neu.

### Signalweg in Logic
Gitarrenspur → Klangbild Kalibrator → Klangbild Duo (oder NAM) → **Klangbild Atlas** → Klangbild Raum

Atlas ersetzt Klangbild Box. Fertige Mischungen lassen sich auch als WAV sichern und in Box laden.

## Installation in Logic Pro

Am einfachsten über den [Klangbild Installer](https://github.com/Guitoli1/KlangbildInstaller), sobald Atlas dort aufgenommen ist. Einzeln:

Tab **Actions** → letzter grüner Lauf → **Artifacts** → `Klangbild-Atlas-macOS`, dann:

1. `Klangbild-Atlas-AU.zip` entpacken → `Klangbild Atlas.component`
2. Finder → ⇧⌘G → `~/Library/Audio/Plug-Ins/Components` → Datei hineinkopieren
3. Einmal im Terminal:
   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Klangbild Atlas.component"
   ```
4. Logic starten: **Audio Units → Klangbild → KB Atlas**

## Lizenzen

Schriften *Oswald* (OFL 1.1) und *Yellowtail* (Apache 2.0) – Lizenztexte in `Resources/`.
JUCE: AGPLv3 bzw. kommerziell – für den privaten Gebrauch unproblematisch.
