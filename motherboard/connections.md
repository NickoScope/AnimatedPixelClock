# NickoScope-Matrix-Motherboard: таблица соединений (черновик 0.1, 2026-12-31)

Сгенерировано из `netlist.json`. **Владельцем не подтверждено: с этого начинаем.**

## По цепям

| Цепь | Выводы |
|---|---|
| `GND` | U1.GND, C1.2, C2.2, C3.2, SW1.C, SW1.S2, SW1.MP, R2.2, Q1.E, U2.3, C4.2, C5.-, C6.2, J1.2, J2.2, J3.3, J4.4, J5.4, J6.4, J7.4, J8.3 |
| `VIN_5V` | D1.A, R3.1, C5.+, C6.1, J1.1, J2.1, J4.3, J5.3, J6.3, J7.5, J8.1 |
| `I2C_SCL` | U1.D5, R6.2, J4.2, J5.2, J6.2 |
| `I2C_SDA` | U1.D4, R5.2, J4.1, J5.1, J6.1 |
| `3V3_XIAO` | U1.3V3, C3.1, R5.1, R6.1 |
| `XIAO_5V` | U1.5V, D1.K, C1.1, C2.1 |
| `IR_BASE` | R1.2, R2.1, Q1.B |
| `IR_VCC` | U2.2, R4.2, C4.1 |
| `3V3_PANEL` | R4.1, J3.4 |
| `ENC_A` | U1.D0, SW1.A |
| `ENC_B` | U1.D1, SW1.B |
| `ENC_SW` | U1.D3, SW1.S1 |
| `IR_A` | R3.2, D2.A |
| `IR_K` | Q1.C, D2.K |
| `IR_RX` | U2.1, J3.5 |
| `IR_TX` | U1.D2, R1.1 |
| `LED_DATA` | U1.D10, R7.1 |
| `LED_DOUT` | R7.2, J8.2 |
| `LINK_RX` | U1.D7, J3.2 |
| `LINK_TX` | U1.D6, J3.1 |
| `RADAR_RX` | U1.D9, J7.2 |
| `RADAR_TX` | U1.D8, J7.1 |
| `RADAR_OUT_NC` | J7.3 |

## По деталям

| Поз. | Деталь | Назначение | LCSC | Вывод → цепь |
|---|---|---|---|---|
| U1 | XIAO ESP32S3 Sense | module, soldered | — | D0 → `ENC_A`, D1 → `ENC_B`, D2 → `IR_TX`, D3 → `ENC_SW`, D4 → `I2C_SDA`, D5 → `I2C_SCL`, D6 → `LINK_TX`, D7 → `LINK_RX`, D8 → `RADAR_TX`, D9 → `RADAR_RX`, D10 → `LED_DATA`, 3V3 → `3V3_XIAO`, GND → `GND`, 5V → `XIAO_5V` |
| D1 | SS34 | Schottky in the XIAO 5 V feed | C8678 | A → `VIN_5V`, K → `XIAO_5V` |
| C1 | 10uF | XIAO 5 V bulk | C15850 | 1 → `XIAO_5V`, 2 → `GND` |
| C2 | 100nF | XIAO 5 V decoupling | C1525 | 1 → `XIAO_5V`, 2 → `GND` |
| C3 | 100nF | 3V3 decoupling | C1525 | 1 → `3V3_XIAO`, 2 → `GND` |
| SW1 | EC11 with switch | knob | TBD (shaft length) | A → `ENC_A`, B → `ENC_B`, C → `GND`, S1 → `ENC_SW`, S2 → `GND`, MP → `GND` |
| R1 | 1k | Q1 base | C11702 | 1 → `IR_TX`, 2 → `IR_BASE` |
| R2 | 10k | Q1 base pull-down | C25744 | 1 → `IR_BASE`, 2 → `GND` |
| Q1 | S8050 | IR LED driver | C2146 | B → `IR_BASE`, C → `IR_K`, E → `GND` |
| R3 | 33R 1206 | IR LED current, about 100 mA peak | TBD | 1 → `VIN_5V`, 2 → `IR_A` |
| D2 | TSAL6200 | IR emitter 940 nm | C55528 | A → `IR_A`, K → `IR_K` |
| U2 | TSOP2138 | IR receiver 38 kHz | C7128385 | 1 → `IR_RX`, 2 → `IR_VCC`, 3 → `GND` |
| R4 | 100R | IR receiver supply filter | C25076 | 1 → `3V3_PANEL`, 2 → `IR_VCC` |
| C4 | 4.7uF | IR receiver supply filter | C23733 | 1 → `IR_VCC`, 2 → `GND` |
| R5 | 4.7k | I2C pull-up | C25900 | 1 → `3V3_XIAO`, 2 → `I2C_SDA` |
| R6 | 4.7k | I2C pull-up | C25900 | 1 → `3V3_XIAO`, 2 → `I2C_SCL` |
| R7 | 330R | LED strip data series | C25104 | 1 → `LED_DATA`, 2 → `LED_DOUT` |
| C5 | 1000uF 16V | LED strip reservoir | C106707 | + → `VIN_5V`, - → `GND` |
| C6 | 10uF | radar supply | C15850 | 1 → `VIN_5V`, 2 → `GND` |
| J1 | POWER IN, TBD | 5 V from the supply | TBD | 1 → `VIN_5V`, 2 → `GND` |
| J2 | POWER OUT, TBD | 5 V on to the panel controller | TBD | 1 → `VIN_5V`, 2 → `GND` |
| J3 | PANEL, JST XH 5 | harness to the panel controller | C157991 | 1 → `LINK_TX`, 2 → `LINK_RX`, 3 → `GND`, 4 → `3V3_PANEL`, 5 → `IR_RX` |
| J4 | AIR, Grove HY2.0-4P | M5Stack Unit ENV Pro | C7429580 | 1 → `I2C_SDA`, 2 → `I2C_SCL`, 3 → `VIN_5V`, 4 → `GND` |
| J5 | I2C-1, Grove HY2.0-4P | spare I2C | C7429580 | 1 → `I2C_SDA`, 2 → `I2C_SCL`, 3 → `VIN_5V`, 4 → `GND` |
| J6 | I2C-2, Grove HY2.0-4P | spare I2C | C7429580 | 1 → `I2C_SDA`, 2 → `I2C_SCL`, 3 → `VIN_5V`, 4 → `GND` |
| J7 | RADAR LD2410, 1x5, pitch TBD | presence radar | TBD | 1 → `RADAR_TX`, 2 → `RADAR_RX`, 3 → `RADAR_OUT_NC`, 4 → `GND`, 5 → `VIN_5V` |
| J8 | LED STRIP, JST XH 3 | SK6812 strip | C144394 | 1 → `VIN_5V`, 2 → `LED_DOUT`, 3 → `GND` |
