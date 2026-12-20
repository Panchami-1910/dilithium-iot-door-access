# Dilithium IoT Door Access

A secure IoT door access system built on **BL602** Wi-Fi/BLE microcontrollers. It protects every unlock command with **post-quantum digital signatures (CRYSTALS-Dilithium / ML-DSA)**.

An RFID card is scanned at the door. The door node asks a gateway whether access is allowed, and the gateway sends back a decision **signed with Dilithium**. The door verifies that signature with the gateway's public key, and only then drives the servo to unlock. A forged or tampered unlock message is rejected, even by an attacker with a future quantum computer.

---

## Why post-quantum?

Classical signature schemes such as RSA and ECDSA can be broken by a large enough quantum computer using Shor's algorithm. Door locks and other IoT devices often stay in service for 10+ years, so this project uses **Dilithium**, a lattice-based signature scheme standardised by NIST as **ML-DSA (FIPS 204)**, to keep the unlock channel secure in the long term.

---

## System architecture

```
 ┌──────────────┐   card UID (UDP)    ┌──────────────────┐        ┌───────────┐
 │  DOOR NODE   │ ──────────────────▶ │     GATEWAY      │ ◀────▶ │  AWS IoT  │
 │   (BL602)    │                     │     (BL602)      │  MQTT  │  (cloud)  │
 │              │ ◀────────────────── │                  │        └───────────┘
 │ RC522 RFID   │  signed decision    │ Dilithium sign   │
 │ Servo lock   │  (Dilithium sig)    │ (private key)    │
 │ Verify sig   │                     │ Wi-Fi provision  │
 └──────────────┘                     └──────────────────┘
```

### Access flow
1. A user taps an RFID card on the **RC522** reader at the door.
2. The **door node** sends the card UID to the gateway over **UDP**.
3. The **gateway** decides whether access is granted and **signs the decision with its Dilithium private key**.
4. The gateway sends the signed response back. It can also report the event to **AWS IoT**.
5. The door node **verifies the signature** using the gateway's stored public key.
6. If the signature is valid and access is granted, the **servo motor** unlocks the door. Otherwise the door stays locked.
7. The access attempt is recorded by the **door logger**.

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
│       ├── main.c             # Entry point
│       ├── aws_iot_main.c     # AWS IoT (MQTT) connection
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
- **AWS IoT Core** (gateway, optional)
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

- **Wi-Fi:** set via Wi-Fi provisioning (`wifi_prov_api`) or in the config files.
- **Gateway address:** `door/.../gateway_config.h`
- **Public key:** the gateway's Dilithium public key goes in `door/.../gateway_pk.c`.
- **AWS IoT:** endpoint and device certificates are configured in the gateway.

> ⚠️ **Never commit secrets.** The gateway's Dilithium **private key**, AWS IoT certificates and private keys, and Wi-Fi passwords must stay out of this repository.

---

## Security notes

- The door node only holds the **public key**, so a captured door device cannot be used to forge unlock commands.
- Every unlock message must carry a valid Dilithium signature. Modified or fabricated packets are rejected.
- This is a university project and a proof of concept. A production system would also need replay protection (nonces or timestamps), secure key storage, and encrypted transport.

---

## Project context

Developed as a university project in the M.Sc. Applied Computer Science programme at **Hochschule Schmalkalden** (SUASecLab).

## Author

**Panchami Satheesan** · [GitHub](https://github.com/Panchami-1910)

## License

The Dilithium reference implementation keeps its original license (see `dilithium/LICENSE`).
