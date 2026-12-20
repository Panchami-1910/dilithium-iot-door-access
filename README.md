# Dilithium IoT Door Access

A secure IoT door access system built on **BL602** Wi-Fi/BLE microcontrollers. It protects every unlock command with **post-quantum digital signatures (CRYSTALS-Dilithium / ML-DSA)**.

An RFID card is scanned at the door. The door node asks a gateway whether access is allowed, and the gateway sends back a decision **signed with Dilithium**. The door verifies that signature with the gateway's public key, and only then drives the servo to unlock. A forged or tampered unlock message is rejected, even by an attacker with a future quantum computer. Every access event is also sent to a laptop/Raspberry Pi logger over UDP.

---

## Why post-quantum?

Classical signature schemes such as RSA and ECDSA can be broken by a large enough quantum computer using Shor's algorithm. Door locks and other IoT devices often stay in service for 10+ years, so this project uses **Dilithium**, a lattice-based signature scheme standardised by NIST as **ML-DSA (FIPS 204)**, to keep the unlock channel secure in the long term.

---

## System architecture

```
 ┌──────────────┐  GETPK / UID=XXXX   ┌──────────────────┐  UDP log  ┌──────────────────┐
 │  DOOR NODE   │ ──────────────────▶ │     GATEWAY      │ ────────▶ │ Laptop / RPi     │
 │   (BL602)    │                     │     (BL602)      │  :9000    │ logger (→ cloud) │
 │              │ ◀────────────────── │                  │           └──────────────────┘
 │ RC522 RFID   │  decision + CTR +   │ ML-DSA-44 keygen │
 │ Servo lock   │  Dilithium sig      │ Allow-list check │
 │ Verify sig   │  (chunked UDP)      │ SHA-256 + sign   │
 └──────────────┘                     └──────────────────┘
```

### Access flow
1. At boot, the **gateway** generates an **ML-DSA-44 (Dilithium2)** key pair and listens on UDP port `12345`.
2. The **door node** can request the gateway's public key with `GETPK` (reply: `PK` + public key bytes).
3. A user taps an RFID card on the **RC522** reader. The door sends `UID=XXXXXXXX` to the gateway.
4. The gateway checks the UID against its **allow list**, builds the message `ALLOW|UID=…|CTR=…` (or `DENY`), hashes it with **SHA-256**, and **signs the hash with Dilithium**.
5. The decision, a **monotonic counter (CTR)**, the UID and the ~2.4 KB signature are sent back in **chunked UDP packets** (17-byte header + up to 900 bytes per chunk).
6. The door reassembles the signature and **verifies it** with the gateway's public key.
7. Only if the signature is valid and the decision is `ALLOW` does the **servo** unlock the door.
8. The gateway sends an event line (`EVENT|UID=…|GW_NAME=…|DEC=…|CTR=…|TIME_MS=…`) to a **laptop/RPi logger** over UDP port `9000`. The logger can forward events to a cloud database. (Direct HTTPS/TLS from the BL602 to Firebase was rejected by the server, so a bridge is used.)

---

## Repository structure

```
dilithium-iot-door-access/
├── door/                      # Door node firmware (BL602)
│   └── suas_app_DOOR/
│       ├── main.c             # Entry point, task startup
│       ├── door_app.c/.h      # Main door logic (card → request → verify → unlock)
│       ├── rc522.c/.h         # MFRC522 RFID reader driver (SPI)
│       ├── servo.c/.h         # Servo control (PWM) for the lock
│       ├── door_udp.c/.h      # UDP communication with the gateway
│       ├── udp_common.h       # Shared message format
│       ├── verify.c/.h        # Dilithium signature verification
│       ├── gateway_pk.c       # Gateway's Dilithium public key
│       ├── gateway_config.h   # Gateway address / network settings
│       ├── door_logger.c/.h   # Access event logging
│       ├── wifi_prov_api.c/.h # Wi-Fi provisioning
│       └── dilithium/         # Dilithium reference implementation
│
├── gateway/                   # Gateway firmware (BL602)
│   └── suas_app_GATEWAY/
│       ├── main.c             # Keygen, allow list, signing, chunked UDP replies, logger
│       ├── aws_iot_main.c     # SDK AWS IoT demo (not used; credentials removed)
│       ├── wifi_prov_api.c/.h # Wi-Fi provisioning
│       └── dilithium/         # Dilithium reference implementation (signing)
│
└── README.md
```

---

## Hardware

| Component | Purpose |
|---|---|
| 2 × BL602 boards (e.g. PineCone / DT-BL10) | One door node, one gateway |
| MFRC522 (RC522) RFID reader + cards/tags | Card identification at the door |
| Servo motor (e.g. SG90) | Lock / unlock mechanism |
| Wi-Fi network | Door ↔ gateway communication, gateway ↔ cloud |

---

## Software and tools

- **Bouffalo Lab `bl602_iot_sdk`** (FreeRTOS based)
- RISC-V GCC toolchain (included with the SDK)
- **CRYSTALS-Dilithium** reference implementation (see `dilithium/LICENSE`)
- **mbedTLS** SHA-256 (from the SDK)
- PQClean **ML-DSA-44** implementation
- C, Make

---

## Build and flash

1. Clone the Bouffalo Lab SDK:
   ```bash
   git clone https://github.com/bouffalolab/bl_iot_sdk.git bl602_iot_sdk
   ```
2. Copy the apps into the SDK's `customer_app` folder:
   ```bash
   cp -r door/suas_app_DOOR       bl602_iot_sdk/customer_app/
   cp -r gateway/suas_app_GATEWAY bl602_iot_sdk/customer_app/
   ```
3. Build each app:
   ```bash
   cd bl602_iot_sdk/customer_app/suas_app_DOOR
   make CONFIG_CHIP_NAME=BL602 -j
   ```
   Do the same in `suas_app_GATEWAY`.
4. Flash the resulting `build_out/*.bin` to each board using **BLDevCube** or `blflash`.

---

## Configuration

- **Wi-Fi:** credentials are **not** in the code. Store them in flash on each board from the serial console:
  ```
  psm_set conf_ap_ssid YOUR_WIFI_SSID
  psm_set conf_ap_psk  YOUR_WIFI_PASSWORD
  ```
  then reboot.
- **Gateway address:** `door/.../gateway_config.h`
- **Allowed card:** set `ALLOWED_UID` / `ALLOWED_NAME` in `gateway/.../main.c` (the door prints the UID when a card is scanned).
- **Logger IP:** set `LOGGER_IP` in both `main.c` files to your laptop/RPi IP.

> ⚠️ **Never commit secrets** (Wi-Fi passwords, cloud keys or certificates).

---

## Security notes

- The door node only holds the **public key**, so a captured door device cannot be used to forge unlock commands.
- Every unlock message must carry a valid Dilithium signature. Modified or fabricated packets are rejected.
- The signed message includes a **counter (CTR)**, so the door can detect replayed responses.
- This is a university project and a proof of concept. A production system would also need persistent key storage (the gateway currently generates a new key pair at every boot), a challenge/nonce from the door, a managed allow list, and encrypted transport.

---

## Project context

Developed as a university project in the M.Sc. Applied Computer Science programme at **Hochschule Schmalkalden** (SUASecLab).

## Author

**Panchami Satheesan** · [GitHub](https://github.com/Panchami-1910)

## License

The Dilithium reference implementation keeps its original license (see `dilithium/LICENSE`).
