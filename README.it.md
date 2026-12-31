# Alde iNet box con ESPHome

*[English version, with all the details](README.md)*

Un ESP32 prende il posto della **Truma iNet box** sul bus LIN di una caldaia **Alde Compact 3020 HE**: da Home Assistant si leggono temperature e stato e si comandano riscaldamento, acqua calda, gas ed elettrico. Qui trovi il componente ESPHome, il circuito stampato, la scatola da stampare in 3D e il protocollo decodificato.

![Scatola aperta](docs/images/box-open.jpg)

## Cosa serve

- Un **pannello Alde iNet-ready**: è lui il master del bus e applica i comandi alla caldaia. Con altri pannelli i comandi non funzionano e la lettura non è stata provata.
- La [scheda Ver 1.2](hardware/README.md), oppure un ESP32 con un transceiver LIN TJA1021 configurato come slave.
- 12 V dal veicolo: la presa TIN della caldaia non li fornisce.

## Installazione

1. Copia i file YAML e la cartella `components` nella cartella di ESPHome (`/config/esphome`).
2. Aggiungi al tuo `secrets.yaml` le voci di [`secrets.yaml.example`](secrets.yaml.example).
3. Collega la scheda alla presa nera **X8A TIN** della caldaia con un cavo RJ12 **diritto**.
4. Prima prova con `emulate_inetbox: false`: l'ESP32 ascolta soltanto. Controlla che i valori corrispondano al pannello.
5. **Stacca la iNet box originale**, poi imposta `emulate_inetbox: true` e ricarica il firmware.

## Attenzione

- L'impianto è a gas: lascia sempre montato e funzionante il pannello originale. Usi questo progetto a tuo rischio.
- **Non collegare mai insieme la iNet box originale e quella emulata.**
- Il filo giallo della presa PANEL porta 12 V: non collegarlo mai a massa.
- Non cambiare impostazioni in Home Assistant prima che l'ESP32 abbia ricevuto i dati dal pannello: il comando partirebbe da valori predefiniti (20 °C, gas, elettrico e acqua calda spenti). Per cancellarlo riavvia l'ESP32.

## Licenza

[GPL-3.0](LICENSE). Progetto non affiliato ad Alde o Truma.
