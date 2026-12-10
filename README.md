# Braccio robotico – M5Stack CoreS3 SE + Unit 8Servos + Joystick2

Progetto **PlatformIO** per VSCode: due Joystick2 (e opzionalmente una IMU) comandano fino a 8 servo di un braccio robotico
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
| IMU Unit MPU6886 (opzionale) | sull'HUB (anche tramite un secondo HUB) | `0x68` |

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

> Tipo dei servo, limiti, velocità, assegnazione degli assi e IMU si cambiano dal **MENU** a schermo.
> I nomi dei canali e i valori di fabbrica sono in `include/config.h`. CH6 e CH7 sono liberi
> ("non usato"): si attivano dal menu SERVO.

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
| Tasto touch **MENU** | menu impostazioni (vedi sotto) |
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
  l'angolo; quando rilasci la leva il servo **resta fermo dove si trova**, oppure, se per quel servo
  è attivo il *ritorno automatico in HOME*, torna da solo alla posizione HOME (sul display compare una
  piccola **A** accanto al nome). Ci sono limiti software (min/max) per non forzare la meccanica.
- **Servo 360° (rotazione continua):** la leva regola velocità e verso di rotazione; rilasciando
  la leva il servo si ferma. Questi servo non conoscono la loro posizione, quindi HOME li ferma soltanto.
- Vicino al centro c'è una zona morta e una curva "expo" per i movimenti fini.
- **IMU (se abilitata):** inclinando l'IMU avanti/indietro e lateralmente si muovono i due servo 180°
  scelti nel menu IMU; quei servo ignorano i joystick. Quando l'IMU inizia a comandare (accensione,
  uscita dal menu, fine della pausa o di HOME) la posizione in cui la tieni diventa lo
  "zero" e i servo partono da dove si trovano: nessuno scatto. Per rifare lo zero in qualsiasi
  momento: **STOP** e poi **RIPRENDI**. L'IMU misura bene solo l'inclinazione:
  la rotazione attorno all'asse verticale senza bussola non si può misurare in modo stabile.

## Menu impostazioni

Il tasto **MENU** apre le impostazioni. In alto ci sono le pagine e **ESCI**; i valori si cambiano
con **−** e **+** (tenendoli premuti il valore scorre sempre più veloce) e le frecce a destra
scorrono le voci che non stanno nella pagina.

| Pagina | Cosa si regola |
|---|---|
| **SERVO** | Con ◀ ▶ scegli il canale (CH0…CH7). **Tipo**: non usato / 180° / 360°; il nuovo tipo vale solo dopo aver premuto **APPLICA**. Servo 180°: velocità massima, limite minimo e massimo, posizione HOME, ritorno automatico in HOME, verso invertito. Servo 360°: velocità massima (±µs), impulso di fermo, verso invertito. |
| **JOY** | Per J1 e J2: inverti X, inverti Y, scambia X e Y. Zona morta al centro e precisione al centro (expo). |
| **ASSI** | Con ◀ ▶ scegli la modalità; per ogni asse (J1 X/Y, J2 X/Y) il canale che comanda. Un canale può stare su un solo asse per modalità. |
| **IMU** | Stato e inclinazione letta, abilitazione del comando con l'IMU, canale per l'inclinazione avanti/indietro e per quella laterale (solo servo 180°), sensibilità (gradi servo per grado di inclinazione), filtro anti-tremolio, inversioni. |
| **SIST.** | **HOMING**, velocità di HOMING, **ANNULLA** le modifiche non salvate, **VALORI DI FABBRICA** (chiede conferma). |

- Le modifiche valgono subito e vengono **salvate nella memoria interna** della CoreS3 quando premi
  **ESCI** (restano anche da spenta).
- Con il menu aperto le leve, i pulsanti dei joystick e l'IMU **non muovono i servo**; HOMING funziona.
- Mentre regoli **limite minimo, limite massimo o HOME** di un servo 180°, il servo si sposta
  lentamente a quel valore (il valore diventa giallo): così trovi i fine corsa direttamente sul braccio.
- Un canale "non usato" non riceve impulsi (il servo eventualmente collegato resta libero). Se era
  assegnato a un asse o all'IMU, l'assegnazione resta memorizzata ma viene ignorata, e nel menu compare
  "(ignorato)"; torna attiva quando riattivi il canale.
- **Verso invertito** cambia solo il verso dei comandi (leva e IMU): limiti e HOME restano gli stessi.

## Display

```
┌──────────────────────────────────────────────┐
│ M1 ROT + INCL     [IMU][J1][J2][SRV]   0.42A │
│ J1        J2        │1Y Pinza 1    CH0   92° │
│ ╭────╮    ╭────╮    │2Y Pinza 2    CH1   90° │
│ │ ●  │    │  ● │    │IMU Rotazione CH2  120° │
│ ╰────╯    ╰────╯    │IMU Inclinaz. CH5   90° │
│  SU      GIU-DX     │   Base       CH3  STOP │
│ X+0 Y+64  X+40 Y-40 │   Polso      CH4  STOP │
│ [MODO >] [ HOME ] [ STOP ] [ MENU ]          │
└──────────────────────────────────────────────┘
```

- **Sinistra:** un cerchio per joystick con la posizione della leva, il settore della direzione
  evidenziato (SU, SU-DX, DX, … oppure CENTRO) e i valori X/Y in percentuale.
- **Destra:** i servo attivi con angolo o velocità; quelli comandati in questo momento hanno il badge
  dell'asse (**1X**, **1Y**, **2X**, **2Y** = joystick e asse, **IMU**) e sono evidenziati. Con più di
  6 servo attivi le righe diventano più compatte.
- **In alto:** modalità, stato collegamenti (J1 / J2 / SRV: verde = OK, giallo = joystick in attesa
  della calibrazione del centro, rosso = non trovato; **IMU** solo se abilitata: verde = sta comandando,
  giallo = collegata, rosso = non trovata) e corrente totale assorbita dai servo
  (letta dalla Unit 8Servos; diventa gialla oltre 1,5 A e rossa oltre 2,5 A).

## Configurazione (`include/config.h`)

Quasi tutto si regola dal menu. In `config.h` restano:

- **`SERVO_DEFAULTS[]`**: nome di ogni canale (CH0…CH7) e i suoi valori di fabbrica.
- **`MODES[]`**: nome e colore LED delle modalità e l'assegnazione degli assi di fabbrica.
- **Valori di fabbrica** di zona morta, expo, velocità di HOME e IMU (`DEFAULT_...`).
- Indirizzi I2C (`JOY1_I2C_ADDR`, `JOY2_I2C_ADDR`, `IMU_I2C_ADDR`) e parametri fissi del ciclo di controllo.

I valori di fabbrica si usano al primo avvio e con **VALORI DI FABBRICA** nel menu SIST.
Se i valori di fabbrica non sono coerenti (`home` fuori dai limiti, asse su un canale non usato,
stesso servo su due assi, IMU su un servo non 180°), la compilazione si ferma con un messaggio
che spiega l'errore.

Sotto ogni cerchio ci sono due righe di diagnostica: valori grezzi del joystick ed errori di lettura
(`e`). In basso a sinistra c'è il contatore del ciclo di controllo (`#`, deve aumentare di continuo).

## Prima messa in funzione (consigliata a servo NON ancora montati sul braccio)

1. **All'accensione** i servo 180° si portano subito alla posizione `home` (90°): un servo di
   posizione non sa dov'è finché non riceve il primo comando. Si attivano uno alla volta, a 200 ms
   di distanza (`SERVO_STAGGER_MS`), per ridurre il picco di corrente. Monta le squadrette in modo che
   quella posizione sia sicura per il braccio, oppure cambia la posizione HOME dal menu SERVO.
2. **Accendi senza toccare le leve:** nei primi istanti viene misurato il centro di ogni joystick. Se
   una leva è spostata, sotto quel cerchio compare "LASCIA LA LEVA" e quel joystick non comanda nulla
   finché il centro non viene misurato correttamente (nuovo tentativo ogni secondo).
3. **Verifica le direzioni:** muovi ogni leva in SU e controlla che il display mostri "SU" (lo stesso
   per DX). Se no, inverti l'asse dal menu JOY.
4. **Taratura servo 360°:** se a leva rilasciata un servo 360° gira lentamente, regola il suo
   *impulso di fermo* dal menu SERVO finché non si ferma.
5. **Limiti:** dopo il montaggio, dal menu SERVO regola limite minimo e massimo: il servo si sposta
   mentre li cambi, fermati qualche grado prima dei fine corsa meccanici.

## Risoluzione problemi

| Sintomo | Causa probabile |
|---|---|
| **J1**, **J2** o **SRV** rosso | Unit non trovata sul bus. Se manca la 8Servos, il riquadro di errore elenca gli indirizzi I2C trovati sulla Port A. Controlla i cavi Grove e che l'HUB sia sulla Port A (rossa). |
| **J2** rosso con entrambi i joystick collegati | Il joystick 2 ha ancora l'indirizzo di fabbrica `0x63`: segui "Impostare il joystick 2". Finché non lo fai, i due joystick si disturbano a vicenda sul bus. |
| Tra gli indirizzi trovati compare `70` (o 71…77) e non `25`/`63` | L'HUB è un multiplexer I2C attivo (tipo PaHUB), non un semplice sdoppiatore: il codice va adattato per selezionare il canale del multiplexer. |
| La CoreS3 si riavvia quando i servo si muovono | I servo sono alimentati solo dalla Grove: serve l'alimentazione esterna sulla Unit 8Servos. |
| Un servo 360° non si ferma mai | Regola l'impulso di fermo nel menu SERVO (vedi taratura). |
| **IMU** rossa | IMU abilitata ma non trovata a `0x68`: controlla il cavo o disabilitala dal menu IMU. |
| Le impostazioni non restano dopo lo spegnimento | Si salvano solo uscendo dal menu con **ESCI**: se compare "ERRORE: impostazioni non salvate", riprova. |
| Riquadro rosso **CONTROLLO BLOCCATO** sul display | Il ciclo di controllo dei servo non avanza da più di 1 s. Annota cosa stavi facendo e guarda il monitor seriale. |
| Direzione sul display invertita | Menu JOY: inverti X / inverti Y. |
| Il centro di un joystick "deriva" | Tieni premuto sul suo cerchio del display per ricalibrare (leva libera). |

Il monitor seriale (115200) stampa 4 volte al secondo lo stato completo: modalità, posizione e
pulsante di ogni joystick, impulso inviato a ogni canale e corrente.

## Struttura del progetto

```
platformio.ini        configurazione PlatformIO (CoreS3, M5Unified)
include/config.h      nomi dei canali, valori di fabbrica, indirizzi I2C
src/main.cpp          setup() / loop()
src/settings.cpp/.h   impostazioni modificabili, salvataggio nella memoria interna (NVS)
src/arm.cpp/.h        task di controllo a 50 Hz: joystick e IMU -> servo, modalità, HOME, pausa
src/ui.cpp/.h         schermata principale e tasti touch
src/menu.cpp/.h       menu impostazioni
src/ui_style.h        colori e tasti condivisi
src/imu_mpu6886.cpp/.h driver I2C IMU Unit MPU6886 (0x68)
src/joystick2.cpp/.h  driver I2C Joystick2 Unit (0x63 / 0x64, cambio indirizzo)
src/unit_8servos.cpp/.h driver I2C Unit 8Servos (0x25)
```

I driver delle due unit sono scritti direttamente sui registri I2C documentati nelle librerie
ufficiali M5Stack (`M5Unit-8Servo`, `M5Unit-Joystick2`, firmware `M5Unit-Joystick2-Internal-FW`) e usano il bus esterno di M5Unified
(`M5.Ex_I2C`), separato dal bus interno della CoreS3 (touch, PMU, RTC).
Il controllo dei servo gira in un task FreeRTOS dedicato, così il disegno del display non rallenta i movimenti.
