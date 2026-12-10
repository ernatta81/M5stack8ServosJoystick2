# Braccio robotico – M5Stack CoreS3 SE + Unit 8Servos + Joystick2

Progetto **PlatformIO** per VSCode: due Joystick2 comandano 6 servo di un braccio robotico
e il display della CoreS3 SE mostra in tempo reale la direzione dei joystick e lo stato dei servo.

## Hardware

| Componente | Collegamento | Indirizzo I2C |
|---|---|---|
| M5Stack CoreS3 SE | Port A (rossa): SDA = G2, SCL = G1 | – |
| Mini HUB | sulla Port A (servono 3 uscite libere) | – |
| Unit 8Servos | sull'HUB | `0x25` |
| Joystick2 Unit **J1** | sull'HUB | `0x63` (fabbrica) |
| Joystick2 Unit **J2** | sull'HUB | `0x64` (da impostare una volta, vedi sotto) |
| Servo Kit 180° ×4 | 8Servos **CH0, CH1, CH2, CH5** | – |
| Servo Kit 360° ×2 | 8Servos **CH3, CH4** | – |

```
 CoreS3 SE ── Port A ── Mini HUB ──┬── Unit 8Servos ──┬─ CH0  servo 180°  "Pinza 1"
                                   │                  ├─ CH1  servo 180°  "Pinza 2"
                                   │                  ├─ CH2  servo 180°  "Rotazione"
                                   │                  ├─ CH3  servo 360°  "Base"
                                   │                  ├─ CH4  servo 360°  "Polso"
                                   │                  └─ CH5  servo 180°  "Inclinazione"
                                   ├── Joystick2 J1 (0x63)
                                   └── Joystick2 J2 (0x64)
```

> **⚠ Alimentazione dei servo.** I servo non vanno alimentati dalla porta Grove: senza batteria la
> CoreS3 SE fornisce sulla Grove circa 5 V / 680 mA in tutto, e 6 servo sotto carico ne assorbono molto
> di più (la CoreS3 si riavvierebbe o i servo tremerebbero). Secondo la documentazione M5Stack, la Unit 8Servos ha un
> ingresso di alimentazione dedicato (9–24 V, oppure 5 V) e regge fino a 5 V / 3 A in totale
> sugli 8 canali. Usa un alimentatore esterno su quell'ingresso.

> Nomi, canali e assegnazione agli assi dei joystick si cambiano in `include/config.h`.

### Impostare il joystick 2 (una sola volta)

Tutti i Joystick2 escono di fabbrica con l'indirizzo `0x63`: due joystick con lo stesso indirizzo
non si possono distinguere, quindi il secondo va spostato a `0x64`. Il nuovo indirizzo resta salvato
nella memoria del joystick (anche da spento), quindi la procedura si fa una volta sola.

1. Scollega il joystick 1 dall'HUB e collega **solo** il joystick da cambiare.
2. Sul display tieni premuto il cerchio **J2** (quello "NON TROVATO"): si apre la finestra
   *IMPOSTA JOYSTICK 2*.
3. Premi **CONFERMA**. Se compare "Fatto!", il joystick ora risponde a `0x64` e diventa J2.
4. Ricollega il joystick 1.

> Il comando cambia l'indirizzo di **tutti** i joystick collegati a `0x63` in quel momento: per questo
> va collegato solo quello da cambiare. Se per errore li cambi entrambi, scollegane uno e ripeti la
> procedura con l'altro dopo averlo riportato a `0x63` (si può fare con UIFlow2, `set_address(0x63)`).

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
| Leve SX / DX / SU / GIU dei due joystick | muovono i servo assegnati ai loro assi nella modalità attiva |
| Click sul pulsante di uno dei due joystick | modalità successiva |
| Pressione lunga (1 s) sul pulsante di uno dei due joystick | **HOME**: i servo 180° tornano lentamente alla posizione di riposo |
| Tasto touch **MODO >** | modalità successiva |
| Tasto touch **HOME** | HOME |
| Tasto touch **STOP / RIPRENDI** | pausa: tutti i servo si bloccano e i joystick vengono ignorati |
| Tenere premuto sul cerchio J1 o J2 | ricalibra il centro di quel joystick (prima lascia la leva libera) |
| Tenere premuto sul cerchio J2 quando J2 non è collegato | procedura per impostare l'indirizzo del joystick 2 |

I LED dei due joystick prendono il colore della modalità attiva (rosso in pausa).
Se un joystick si scollega, i servo che comanda restano fermi; l'altro joystick continua a funzionare.

### Modalità predefinite

Le pinze sono sempre sull'asse SU/GIU dei due joystick; l'asse SX/DX cambia con la modalità:

| Modalità | J1 asse X (SX/DX) | J1 asse Y (SU/GIU) | J2 asse X (SX/DX) | J2 asse Y (SU/GIU) | LED |
|---|---|---|---|---|---|
| M1 ROT + INCL | Rotazione (CH2) | Pinza 1 (CH0) | Inclinazione (CH5) | Pinza 2 (CH1) | verde |
| M2 BASE + POLSO | Base (CH3, 360°) | Pinza 1 (CH0) | Polso (CH4, 360°) | Pinza 2 (CH1) | blu |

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
│ M1  ROT + INCL         [J1][J2][SRV]   0.42A │
│ J1        J2        │1Y Pinza 1    CH0   92° │
│ ╭────╮    ╭────╮    │2Y Pinza 2    CH1   90° │
│ │ ●  │    │  ● │    │1X Rotazione  CH2  120° │
│ ╰────╯    ╰────╯    │2X Inclinaz.  CH5   90° │
│  SU      GIU-DX     │   Base       CH3  STOP │
│ X+0 Y+64  X+40 Y-40 │   Polso      CH4  STOP │
│ [ MODO > ]   [  HOME  ]   [  STOP  ]          │
└──────────────────────────────────────────────┘
```

- **Sinistra:** un cerchio per joystick con la posizione della leva, il settore della direzione
  evidenziato (SU, SU-DX, DX, … oppure CENTRO) e i valori X/Y in percentuale.
- **Destra:** i 6 servo con angolo o velocità; quelli comandati nella modalità attiva hanno il badge
  dell'asse (**1X**, **1Y**, **2X**, **2Y** = joystick e asse) e sono evidenziati.
- **In alto:** modalità, stato collegamenti (J1 / J2 / SRV: verde = OK, giallo = joystick in attesa
  della calibrazione del centro, rosso = non trovato) e corrente totale assorbita dai servo
  (letta dalla Unit 8Servos; diventa gialla oltre 1,5 A e rossa oltre 2,5 A).

## Configurazione (`include/config.h`)

Tutte le impostazioni sono in un unico file:

- **`SERVOS[]`**: nome, canale, limiti `min`/`max`, posizione `home` e velocità massima di ogni
  servo 180°; per i servo 360° l'impulso di fermo `stopUs` e l'escursione `spanUs`. `invert` inverte il verso.
- **`MODES[]`**: per ogni modalità, quale servo va sugli assi X e Y di J1 e di J2 (`-1` = nessuno),
  e il colore dei LED. Puoi aggiungere o togliere modalità.
- **`JOY_INVERT_X` / `JOY_INVERT_Y` / `JOY_SWAP_XY`**: un valore per joystick (`{J1, J2}`), se sul
  display la direzione non corrisponde al movimento reale della leva (dipende da come è montato).
- **`JOY1_I2C_ADDR` / `JOY2_I2C_ADDR`**: indirizzi dei due joystick (`0x63` / `0x64`).
- **`JOY_DEADZONE`, `JOY_EXPO`**: sensibilità della leva.
- **`HOME_SPEED_DEG_S`**: velocità di ritorno in HOME.

Se la configurazione non è coerente (canale ripetuto o > 7, `home` fuori dai limiti, modalità che
punta a un servo inesistente, stesso servo su due assi), la compilazione si ferma con un messaggio
che spiega l'errore.

Sotto ogni cerchio ci sono due righe di diagnostica: valori grezzi del joystick ed errori di lettura
(`e`). In basso a sinistra c'è il contatore del ciclo di controllo (`#`, deve aumentare di continuo).

## Prima messa in funzione (consigliata a servo NON ancora montati sul braccio)

1. **All'accensione** i servo 180° si portano subito alla posizione `home` (90°): un servo di
   posizione non sa dov'è finché non riceve il primo comando. Si attivano uno alla volta, a 200 ms
   di distanza (`SERVO_STAGGER_MS`), per ridurre il picco di corrente. Monta le squadrette in modo che
   quella posizione sia sicura per il braccio, oppure cambia `homeDeg`.
2. **Accendi senza toccare le leve:** nei primi istanti viene misurato il centro di ogni joystick. Se
   una leva è spostata, sotto quel cerchio compare "LASCIA LA LEVA" e quel joystick non comanda nulla
   finché il centro non viene misurato correttamente (nuovo tentativo ogni secondo).
3. **Verifica le direzioni:** muovi ogni leva in SU e controlla che il display mostri "SU" (lo stesso
   per DX). Se no, cambia `JOY_INVERT_X`/`JOY_INVERT_Y` per quel joystick.
4. **Taratura servo 360°:** se a leva rilasciata un servo 360° gira lentamente, regola il suo
   `stopUs` (es. `servo360("Base", 3, 1510)`) finché non si ferma. Il valore inviato è visibile
   sul monitor seriale (`ch3=1500`).
5. **Limiti:** dopo il montaggio, porta ogni giunto ai suoi estremi meccanici e imposta `min`/`max`
   qualche grado prima di quei punti.

## Risoluzione problemi

| Sintomo | Causa probabile |
|---|---|
| **J1**, **J2** o **SRV** rosso | Unit non trovata sul bus. Se manca la 8Servos, il riquadro di errore elenca gli indirizzi I2C trovati sulla Port A. Controlla i cavi Grove e che l'HUB sia sulla Port A (rossa). |
| **J2** rosso con entrambi i joystick collegati | Il joystick 2 ha ancora l'indirizzo di fabbrica `0x63`: segui "Impostare il joystick 2". Finché non lo fai, i due joystick si disturbano a vicenda sul bus. |
| Tra gli indirizzi trovati compare `70` (o 71…77) e non `25`/`63` | L'HUB è un multiplexer I2C attivo (tipo PaHUB), non un semplice sdoppiatore: il codice va adattato per selezionare il canale del multiplexer. |
| La CoreS3 si riavvia quando i servo si muovono | I servo sono alimentati solo dalla Grove: serve l'alimentazione esterna sulla Unit 8Servos. |
| Un servo 360° non si ferma mai | Regola `stopUs` (vedi taratura). |
| Riquadro rosso **CONTROLLO BLOCCATO** sul display | Il ciclo di controllo dei servo non avanza da più di 1 s. Annota cosa stavi facendo e guarda il monitor seriale. |
| Direzione sul display invertita | `JOY_INVERT_X` / `JOY_INVERT_Y`. |
| Il centro di un joystick "deriva" | Tieni premuto sul suo cerchio del display per ricalibrare (leva libera). |

Il monitor seriale (115200) stampa 4 volte al secondo lo stato completo: modalità, posizione e
pulsante di ogni joystick, impulso inviato a ogni canale e corrente.

## Struttura del progetto

```
platformio.ini        configurazione PlatformIO (CoreS3, M5Unified)
include/config.h      tutte le impostazioni del braccio
src/main.cpp          setup() / loop()
src/arm.cpp/.h        task di controllo a 50 Hz: 2 joystick -> servo, modalità, HOME, pausa
src/ui.cpp/.h         display e tasti touch
src/joystick2.cpp/.h  driver I2C Joystick2 Unit (0x63 / 0x64, cambio indirizzo)
src/unit_8servos.cpp/.h driver I2C Unit 8Servos (0x25)
```

I driver delle due unit sono scritti direttamente sui registri I2C documentati nelle librerie
ufficiali M5Stack (`M5Unit-8Servo`, `M5Unit-Joystick2`, firmware `M5Unit-Joystick2-Internal-FW`) e usano il bus esterno di M5Unified
(`M5.Ex_I2C`), separato dal bus interno della CoreS3 (touch, PMU, RTC).
Il controllo dei servo gira in un task FreeRTOS dedicato, così il disegno del display non rallenta i movimenti.
