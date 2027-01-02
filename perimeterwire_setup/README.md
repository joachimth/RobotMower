# Perimeterkabel

Kablet består af to dele:

1. **Sender** (`perimeterwire_sender/`): en separat ESP32, der sender et kodet signal ud i kablet.
2. **Modtager** (på robotten): en spole foran, der mærker hvilken side af kablet den er på.

Alt er testet i simulering (`test/host/perimeter.cpp`), men endnu ikke på en rigtig robot.

## Kom i gang

1. Flyt ledningerne på robotten som vist øverst i [PINOUT.md](../PINOUT.md), med spændingsdeleren på LM386.
2. Upload ny firmware **og** filsystem til robotten, og ny firmware til senderen. De skal passe sammen.
3. Skru DC/DC converteren på senderen helt ned. Tænd, og skru op, mens du måler strømmen. Den må højst være 1 A.
   Signalet starter selv. Tidligere versioner sendte kun med halv styrke, så en gammel indstilling giver mere strøm nu.
4. Stil robotten **inden for** kablet med fronten 1 meter fra det, og tryk **Kalibrér kabel** i web interfacet.
5. Løft robotten over på den anden side af kablet, og se at web interfacet skifter til "UDEN FOR kablet".
   Prøv derefter at klippe med kniven låst.

Kalibreringen gemmes. Gør det igen, hvis spolen, kablets ender eller senderens strøm ændres.

## Sådan opfører robotten sig

- **Kablet krydses:** kniven stopper, og robotten kører tilbage, til fronten er 30 cm inde igen. Derefter skifter den række.
  Det gælder også under vendinger og når den undviger.
- **Signalet forsvinder** (kabelbrud eller slukket sender): robotten og kniven stopper inden for ca. 1 sekund.
  Kommer signalet igen inden for 10 sekunder, fortsætter den. Ellers går den i fejl.
- **Startes den uden for kablet**, kører den ikke.
- **Hjem:** robotten kører til kablet og følger det med uret. Den kan ikke kende en ladestation endnu,
  så den stopper med en fejl efter cirka to omgange. Det gør den også, hvis den ikke finder kablet, hvis noget spærrer vejen
  i 5 minutter, eller hvis turen tager over 40 minutter.
- **Før kalibrering**, eller når kablet er slået fra i web interfacet, ignoreres kablet helt.

## Hardware

### Sender
- ESP32 (DevKit eller lignende)
- H-bro: MC33926 (anbefalet) eller L298N. IN1 = GPIO 25, IN2 = GPIO 26, EN = GPIO 27.
  På MC33926 skal D1 være lav og D2 høj, normalt med jumperne på printet.
- Justerbar DC/DC converter (6,5-12 V)
- Strømsensor (valgfri) på GPIO 34: ACS712-5A genkendes selv. Til MC33926's FB ben sættes `CURRENT_SENSE_FB` til `true`.
  Uden sensor kan senderen ikke selv slukke ved for høj strøm.
- Kabel i en lukket sløjfe

### Modtager
- Spole (100-150 mH), opret og foran på robotten
- LM386 modul med kondensator C3 kortsluttet, og spændingsdeler til GPIO 35 (se PINOUT.md)

## Signal

Mønsteret ligger i `src/config/PerimeterSignal.h` og bruges af begge programmer. Det er 24 bit, hvor hver bit er en
positiv og en negativ halvperiode på 208 us (1) eller 416 us (0). Hele mønsteret tager 15,4 ms.
Det er **ikke** det samme signal som Ardumower bruger, så dele fra de to systemer kan ikke blandes.

## API

Sender (`http://perimeter-sender.local`): `GET /api/status`, `POST /api/start`, `/api/stop`, `/api/reset`.

Robot (`http://robot-mower.local`):
- `GET /api/perimeter/status`: modtager og sender
- `POST /api/perimeter/calibrate`: start kalibrering. Resultatet står i `receiver.calibration`
- `POST /api/perimeter/enable` og `/disable`: slå kablet til og fra
- `POST /api/perimeter/start` og `/stop`: tænd og sluk senderen
- `POST /api/return-to-base`: kør til kablet og følg det

Robotten finder senderen som `perimeter-sender.local`. Virker det ikke på dit netværk, så skriv dens IP adresse i
`PERIMETER_SENDER_IP` i `src/config/Config.h`.

## Byg senderen

```bash
cd perimeterwire_sender
cp src/config/Credentials.h.example src/config/Credentials.h   # udfyld WiFi
pio run -t upload
```
