# Braccio robotico – M5Stack CoreS3 SE + Unit 8Servos + Joystick2

Progetto **PlatformIO** per VSCode: il Joystick2 comanda 5 servo di un braccio robotico
e il display della CoreS3 SE mostra in tempo reale la direzione del joystick e lo stato dei servo.

## Hardware

| Componente | Collegamento | Indirizzo I2C |
|---|---|---|
| M5Stack CoreS3 SE | Port A (rossa): SDA = G2, SCL = G1 | – |
| Mini HUB | sulla Port A | – |
| Unit 8Servos | sull'HUB | `0x25` |
| Joystick2 Unit | sull'HUB | `0x63` |
| Servo Kit 180° ×3 | 8Servos **CH0, CH1, CH2** | – |
| Servo Kit 360° ×2 | 8Servos **CH3, CH4** | – |

```
 CoreS3 SE ── Port A ── Mini HUB ──┬── Unit 8Servos ──┬─ CH0  servo 180°  "Spalla"
                                   │                  ├─ CH1  servo 180°  "Gomito"
                                   │                  ├─ CH2  servo 180°  "Pinza"
                                   │                  ├─ CH3  servo 360°  "Base"
                                   │                  └─ CH4  servo 360°  "Polso"
                                   └── Joystick2 Unit
```

> **⚠ Alimentazione dei servo.** I servo non vanno alimentati dalla porta Grove: senza batteria la
> CoreS3 SE fornisce sulla Grove circa 5 V / 680 mA in tutto, e 5 servo sotto carico ne assorbono molto
> di più (la CoreS3 si riavvierebbe o i servo tremerebbero). Secondo la documentazione M5Stack, la Unit 8Servos ha un
> ingresso di alimentazione dedicato (9–24 V, oppure 5 V) e regge fino a 5 V / 3 A in totale
> sugli 8 canali. Usa un alimentatore esterno su quell'ingresso.

> I nomi dei giunti (Spalla, Gomito, Pinza, Base, Polso) sono solo un esempio: rinominali e
> riassegnali in `include/config.h` in base a come monterai i servo sul braccio.

## Aprire il progetto in VSCode

1. Installa l'estensione **PlatformIO IDE** (VSCode la propone in automatico all'apertura della cartella).
2. *File → Apri cartella…* → seleziona questa cartella.
3. Collega la CoreS3 SE via USB-C.
4. Nella barra di stato di PlatformIO: **✓ Build**, poi **→ Upload**, poi **🔌 Serial Monitor** (115200 baud).

Da terminale:

```powershell
pio run -t upload
```

```powershell
pio device monitor
```

Se il caricamento non parte, metti la CoreS3 in modalità download: tieni premuto il tasto di reset
per circa 2 secondi, finché non si accende il LED verde interno, poi ripeti l'upload.

## Comandi

| Azione | Effetto |
|---|---|
| Leva SX / DX / SU / GIU | muove i servo assegnati all'asse X e all'asse Y nella modalità attiva |
| Click sul pulsante del joystick | modalità successiva |
| Pressione lunga (1 s) sul pulsante del joystick | **HOME**: i servo 180° tornano lentamente alla posizione di riposo |
| Tasto touch **MODO >** | modalità successiva |
| Tasto touch **HOME** | HOME |
| Tasto touch **STOP / RIPRENDI** | pausa: tutti i servo si bloccano e il joystick viene ignorato |
| Tenere premuto sul cerchio del joystick | ricalibra il centro del joystick (prima lascia la leva libera) |

Il LED del joystick prende il colore della modalità attiva (rosso in pausa).

### Modalità predefinite

Un joystick ha solo 2 assi, quindi i 5 servo sono divisi in modalità:

| Modalità | Asse X (SX/DX) | Asse Y (SU/GIU) | LED |
|---|---|---|---|
| M1 BASE + SPALLA | Base (CH3, 360°) | Spalla (CH0) | verde |
| M2 POLSO + GOMITO | Polso (CH4, 360°) | Gomito (CH1) | blu |
| M3 PINZA | – | Pinza (CH2) | arancio |

### Come si muovono i servo

- **Servo 180° (posizione):** comando *a velocità*. Più sposti la leva, più velocemente cambia
  l'angolo; quando rilasci la leva il servo **resta fermo dove si trova** (non torna al centro).
  Ci sono limiti software (min/max) per non forzare la meccanica.
- **Servo 360° (rotazione continua):** la leva regola velocità e verso di rotazione; rilasciando
  la leva il servo si ferma. Questi servo non conoscono la loro posizione, quindi HOME li ferma soltanto.
- Vicino al centro c'è una zona morta e una curva "expo" per i movimenti fini.

## Display

```
┌──────────────────────────────────────────────┐
│ M1  BASE + SPALLA          [JOY][SRV]  0.42A │
│   ╭────────╮          │X Base    CH3   +45% │
│  │   SU    │          │Y Spalla  CH0    92° │
│  │SX  ●  DX│          │  Gomito  CH1    90° │
│  │   GIU   │          │  Pinza   CH2    90° │
│   ╰────────╯          │  Polso   CH4   STOP │
│   SU-DESTRA                                  │
│  X +53%  Y +48%                              │
│ [ MODO > ]   [  HOME  ]   [  STOP  ]          │
└──────────────────────────────────────────────┘
```

- **Sinistra:** cerchio con la posizione della leva, il settore della direzione evidenziato (8 direzioni:
  SU, SU-DESTRA, DESTRA, … oppure CENTRO) e i valori X/Y in percentuale.
- **Destra:** i 5 servo con angolo o velocità; quelli comandati nella modalità attiva sono
  evidenziati con il badge **X** o **Y**.
- **In alto:** modalità, stato collegamenti (JOY / SRV verdi = OK, rossi = non trovati) e corrente
  totale assorbita dai servo (letta dalla Unit 8Servos; diventa gialla oltre 1,5 A e rossa oltre 2,5 A).

## Configurazione (`include/config.h`)

Tutte le impostazioni sono in un unico file:

- **`SERVOS[]`**: nome, canale, limiti `min`/`max`, posizione `home` e velocità massima di ogni
  servo 180°; per i servo 360° l'impulso di fermo `stopUs` e l'escursione `spanUs`. `invert` inverte il verso.
- **`MODES[]`**: quale servo va sull'asse X e quale sull'asse Y in ogni modalità (`-1` = nessuno),
  e il colore del LED. Puoi aggiungere o togliere modalità.
- **`JOY_INVERT_X` / `JOY_INVERT_Y` / `JOY_SWAP_XY`**: se sul display la direzione non corrisponde
  al movimento reale della leva (dipende da come è montato il joystick).
- **`JOY_DEADZONE`, `JOY_EXPO`**: sensibilità della leva.
- **`HOME_SPEED_DEG_S`**: velocità di ritorno in HOME.

Se la configurazione non è coerente (canale ripetuto o > 7, `home` fuori dai limiti, modalità che
punta a un servo inesistente), la compilazione si ferma con un messaggio che spiega l'errore.

La riga piccola sotto i valori X/Y sul display è diagnostica: valori grezzi del joystick, errori di
lettura (`e`) e contatore del ciclo di controllo (`#`, deve aumentare di continuo).

## Prima messa in funzione (consigliata a servo NON ancora montati sul braccio)

1. **All'accensione** i servo 180° si portano subito alla posizione `home` (90°): un servo di
   posizione non sa dov'è finché non riceve il primo comando. Si attivano uno alla volta, a 200 ms
   di distanza (`SERVO_STAGGER_MS`), per ridurre il picco di corrente. Monta le squadrette in modo che
   quella posizione sia sicura per il braccio, oppure cambia `homeDeg`.
2. **Accendi senza toccare la leva:** nei primi istanti viene misurato il centro del joystick. Se la
   leva è spostata, il display mostra "LASCIA LA LEVA" e la leva non comanda nulla finché il centro
   non viene misurato correttamente (nuovo tentativo ogni secondo).
3. **Verifica le direzioni:** muovi la leva in SU e controlla che il display mostri "SU" (lo stesso
   per DESTRA). Se no, cambia `JOY_INVERT_X`/`JOY_INVERT_Y`.
4. **Taratura servo 360°:** se a leva rilasciata un servo 360° gira lentamente, regola il suo
   `stopUs` (es. `servo360("Base", 3, 1510)`) finché non si ferma. Il valore inviato è visibile
   sul monitor seriale (`ch3=1500`).
5. **Limiti:** dopo il montaggio, porta ogni giunto ai suoi estremi meccanici e imposta `min`/`max`
   qualche grado prima di quei punti.

## Risoluzione problemi

| Sintomo | Causa probabile |
|---|---|
| **JOY** o **SRV** rosso | Unit non trovata sul bus. Il riquadro di errore elenca gli indirizzi I2C trovati sulla Port A. Controlla i cavi Grove e che l'HUB sia sulla Port A (rossa). |
| Tra gli indirizzi trovati compare `70` (o 71…77) e non `25`/`63` | L'HUB è un multiplexer I2C attivo (tipo PaHUB), non un semplice sdoppiatore: il codice va adattato per selezionare il canale del multiplexer. |
| La CoreS3 si riavvia quando i servo si muovono | I servo sono alimentati solo dalla Grove: serve l'alimentazione esterna sulla Unit 8Servos. |
| Un servo 360° non si ferma mai | Regola `stopUs` (vedi taratura). |
| Riquadro rosso **CONTROLLO BLOCCATO** sul display | Il ciclo di controllo dei servo non avanza da più di 1 s. Annota cosa stavi facendo e guarda il monitor seriale. || Direzione sul display invertita | `JOY_INVERT_X` / `JOY_INVERT_Y`. |
| Il centro del joystick "deriva" | Tieni premuto sul cerchio del display per ricalibrare (leva libera). |

Il monitor seriale (115200) stampa 4 volte al secondo lo stato completo: valori grezzi del
joystick, direzione, modalità, impulso inviato a ogni canale e corrente.

## Struttura del progetto

```
platformio.ini        configurazione PlatformIO (CoreS3, M5Unified)
include/config.h      tutte le impostazioni del braccio
src/main.cpp          setup() / loop()
src/arm.cpp/.h        task di controllo a 50 Hz: joystick -> servo, modalità, HOME, pausa
src/ui.cpp/.h         display e tasti touch
src/joystick2.cpp/.h  driver I2C Joystick2 Unit (0x63)
src/unit_8servos.cpp/.h driver I2C Unit 8Servos (0x25)
```

I driver delle due unit sono scritti direttamente sui registri I2C documentati nelle librerie
ufficiali M5Stack (`M5Unit-8Servo`, `M5Unit-Joystick2`) e usano il bus esterno di M5Unified
(`M5.Ex_I2C`), separato dal bus interno della CoreS3 (touch, PMU, RTC).
Il controllo dei servo gira in un task FreeRTOS dedicato, così il disegno del display non rallenta i movimenti.
