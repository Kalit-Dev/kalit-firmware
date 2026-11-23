// Kalit v1 — ESP32-S3-MINI-1 + USB-C + LiPo (MCP73831) + 0.96" SSD1306 OLED (FPC, I2C) + 2 tugma.
// Pin xaritasi va tushuntirish: hardware/README.md. Hamma ESP32 pinlari datasheet v1.7 Table 3-1 bilan solishtirilgan.
import { ESP32_S3_MINI_1_N8 } from "./imports/ESP32_S3_MINI_1_N8"
import { TYPE_C_16PIN_2MD_073_ } from "./imports/TYPE_C_16PIN_2MD_073_"
import { AP2112K_3_3TRG1 } from "./imports/AP2112K_3_3TRG1"
import { USBLC6_2SC6 } from "./imports/USBLC6_2SC6"
import { MCP73831T_2ATI_OT } from "./imports/MCP73831T_2ATI_OT"
import { AO3401A } from "./imports/AO3401A"
import { SS14 } from "./imports/SS14"
import { S2B_PH_SM4_TB_LF__SN_ } from "./imports/S2B_PH_SM4_TB_LF__SN_"
import { TS_1187A_B_A_B } from "./imports/TS_1187A_B_A_B"
import { FPC_05F_30PH20 } from "./imports/FPC_05F_30PH20"


// Joylashtirish (mm): [x, y, burilish]. Board markazi (0,0), +Y = antenna tomoni.
const P: Record<string, [number, number, number?]> = {
  U1: [0, 13.9],
  J3: [0, 0.7],
  C40: [-14, -5.2], C41: [-11, -5.2], C42: [-8, -5.2], C43: [-5, -5.2], C44: [-2, -5.2],
  C45: [1, -5.2], R40: [4, -5.2], R41: [7, -5.2], R42: [10, -5.2], R43: [13, -5.2],
  C11: [-14.5, 5.1], C12: [-11.5, 5.1], R10: [-8.5, 5.1], C10: [-14.5, 3.4], R11: [11, 5.1],
  SW2: [-11.5, -10.2], SW1: [11.5, -10.2],
  U2: [-2.4, -9.5], C30: [-6.1, -9.5], C31: [0, -13], R12: [4.5, -9.9], D3: [4.5, -12.5],
  TP1: [16, -6], TP2: [16, -8.5],
  R30: [3.7, -7.6], R31: [6.0, -7.6], C32: [1.2, -7.6],
  U3: [0, -16], R1: [-3.9, -17.4], R2: [3.9, -17.4],
  J1: [0, -21.5],
  J2: [-11.5, -22.2, 90],
  D1: [-13.5, -15], Q1: [-8, -15.5], R22: [-4, -13.4],
  U4: [10.5, -15.8], C20: [14.5, -15.8], C21: [14.5, -22], R20: [8, -22], R21: [7, -15.8], D2: [11, -19.8],
}
const at = (n: string) => {
  const [x, y, r] = P[n]
  return { pcbX: `${x}mm`, pcbY: `${y}mm`, ...(r ? { pcbRotation: `${r}deg` } : {}) }
}

const GND_PINS = [
  "GND1", "GND2", "GND3", "GND4", "GND5", "GND6", "GND7", "GND8", "GND9", "GND10",
  "GND11", "GND12", "GND13", "GND14", "GND15", "GND16", "GND17", "GND18", "GND19", "GND20",
]

export default () => (
  <board width="34mm" height="54mm" layers={4} borderRadius="1.5mm">
    {/* ===================== MCU ===================== */}
    {/* Antenna yuqoriga (+Y) qaragan; modul plata chetiga yaqin, antenna ostida va yonida mis yo'q (keepout). */}
    <ESP32_S3_MINI_1_N8 name="U1" {...at("U1")} />
    {/* Antenna zonasi: modul antennasi yonida (x = +-8..17, y > 17) mis/komponent yo'q */}
    <keepout shape="rect" width="8.5mm" height="11mm" pcbX="-12.75mm" pcbY="21.5mm" />
    <keepout shape="rect" width="8.5mm" height="11mm" pcbX="12.75mm" pcbY="21.5mm" />

    {GND_PINS.map((p) => (
      <trace key={p} from={`.U1 > .${p}`} to="net.GND" />
    ))}
    <trace from=".U1 > .3V3" to="net.V3V3" />

    {/* EN: RC kechikish (10k + 1u) + RESET tugma */}
    <resistor name="R10" resistance="10k" footprint="0402" {...at("R10")} />
    <capacitor name="C10" capacitance="1uF" footprint="0402" {...at("C10")} />
    <trace from=".R10 > .pin1" to="net.V3V3" />
    <trace from=".R10 > .pin2" to=".U1 > .EN" />
    <trace from=".C10 > .pin1" to=".U1 > .EN" />
    <trace from=".C10 > .pin2" to="net.GND" />
    <TS_1187A_B_A_B name="SW2" {...at("SW2")} />
    <trace from=".SW2 > .pin1" to=".U1 > .EN" />
    <trace from=".SW2 > .pin4" to="net.GND" />

    {/* IO0: BOOT/tasdiq tugmasi (aktiv LOW) + tashqi pull-up */}
    <resistor name="R11" resistance="10k" footprint="0402" {...at("R11")} />
    <TS_1187A_B_A_B name="SW1" {...at("SW1")} />
    <trace from=".R11 > .pin1" to="net.V3V3" />
    <trace from=".R11 > .pin2" to=".U1 > .IO0" />
    <trace from=".SW1 > .pin1" to=".U1 > .IO0" />
    <trace from=".SW1 > .pin4" to="net.GND" />

    {/* USB (native): D- = IO19, D+ = IO20 */}
    <trace from=".U1 > .IO19" to="net.USB_DN" />
    <trace from=".U1 > .IO20" to="net.USB_DP" />

    {/* Dekapling: modulga yaqin */}
    <capacitor name="C11" capacitance="0.1uF" footprint="0402" {...at("C11")} />
    <capacitor name="C12" capacitance="10uF" footprint="0603" {...at("C12")} />
    <trace from=".C11 > .pin1" to="net.V3V3" />
    <trace from=".C11 > .pin2" to="net.GND" />
    <trace from=".C12 > .pin1" to="net.V3V3" />
    <trace from=".C12 > .pin2" to="net.GND" />

    {/* Status LED (IO2) — firmware kPinLed bilan mos */}
    <resistor name="R12" resistance="1k" footprint="0402" {...at("R12")} />
    <led name="D3" color="green" footprint="0603" supplierPartNumbers={{ jlcpcb: ["C2297"] }} {...at("D3")} />
    <trace from=".U1 > .IO2" to=".R12 > .pin1" />
    <trace from=".R12 > .pin2" to=".D3 > .anode" />
    <trace from=".D3 > .cathode" to="net.GND" />

    {/* UART0 debug (TX/RX) test pad'lari */}
    <testpoint name="TP1" footprintVariant="pad" padDiameter="1.2mm" {...at("TP1")} />
    <testpoint name="TP2" footprintVariant="pad" padDiameter="1.2mm" {...at("TP2")} />
    <trace from=".TP1 > .pin1" to=".U1 > .TXD0" />
    <trace from=".TP2 > .pin1" to=".U1 > .RXD0" />

    {/* ===================== USB-C ===================== */}
    <TYPE_C_16PIN_2MD_073_ name="J1" {...at("J1")} />
    <trace from=".J1 > .pin15" to="net.GND" />
    <trace from=".J1 > .pin26" to="net.GND" />
    <trace from=".J1 > .pin13" to="net.GND" />
    <trace from=".J1 > .pin14" to="net.GND" />
    <trace from=".J1 > .pin16" to="net.VBUS" />
    <trace from=".J1 > .pin25" to="net.VBUS" />
    <trace from=".J1 > .pin20" to="net.USB_DP" />
    <trace from=".J1 > .pin22" to="net.USB_DP" />
    <trace from=".J1 > .pin21" to="net.USB_DN" />
    <trace from=".J1 > .pin19" to="net.USB_DN" />
    {/* CC1/CC2: 5.1k -> GND (UFP) */}
    <resistor name="R1" resistance="5.1k" footprint="0402" {...at("R1")} />
    <resistor name="R2" resistance="5.1k" footprint="0402" {...at("R2")} />
    <trace from=".J1 > .pin18" to=".R1 > .pin1" />
    <trace from=".R1 > .pin2" to="net.GND" />
    <trace from=".J1 > .pin24" to=".R2 > .pin1" />
    <trace from=".R2 > .pin2" to="net.GND" />

    {/* USB ESD himoya */}
    <USBLC6_2SC6 name="U3" {...at("U3")} />
    <trace from=".U3 > .pin1" to="net.USB_DP" />
    <trace from=".U3 > .pin6" to="net.USB_DP" />
    <trace from=".U3 > .pin3" to="net.USB_DN" />
    <trace from=".U3 > .pin4" to="net.USB_DN" />
    <trace from=".U3 > .pin2" to="net.GND" />
    <trace from=".U3 > .pin5" to="net.VBUS" />

    {/* ===================== Quvvat ===================== */}
    {/* Zaryad: MCP73831 (4.2 V), PROG 5k = 200 mA (batareya >= 400 mAh uchun) */}
    <MCP73831T_2ATI_OT name="U4" {...at("U4")} />
    <capacitor name="C20" capacitance="4.7uF" footprint="0603" {...at("C20")} />
    <capacitor name="C21" capacitance="4.7uF" footprint="0603" {...at("C21")} />
    <resistor name="R20" resistance="5k" footprint="0402" {...at("R20")} />
    <resistor name="R21" resistance="1k" footprint="0402" {...at("R21")} />
    <led name="D2" color="red" footprint="0603" supplierPartNumbers={{ jlcpcb: ["C2286"] }} {...at("D2")} />
    <trace from=".U4 > .VDD" to="net.VBUS" />
    <trace from=".C20 > .pin1" to="net.VBUS" />
    <trace from=".C20 > .pin2" to="net.GND" />
    <trace from=".U4 > .VSS" to="net.GND" />
    <trace from=".U4 > .VBAT" to="net.VBAT" />
    <trace from=".C21 > .pin1" to="net.VBAT" />
    <trace from=".C21 > .pin2" to="net.GND" />
    <trace from=".U4 > .PROG" to=".R20 > .pin1" />
    <trace from=".R20 > .pin2" to="net.GND" />
    <trace from=".R21 > .pin1" to="net.VBUS" />
    <trace from=".R21 > .pin2" to=".D2 > .anode" />
    <trace from=".D2 > .cathode" to=".U4 > .STAT" />

    {/* Batareya (JST-PH 2 pin SMD): pin1 = BAT+, pin2 = BAT- (batareya sim polaritesini tekshiring!) */}
    <S2B_PH_SM4_TB_LF__SN_ name="J2" {...at("J2")} />
    <trace from=".J2 > .pin1" to="net.VBAT" />
    <trace from=".J2 > .pin2" to="net.GND" />

    {/* Load sharing: USB bor -> VSYS = VBUS (Schottky), yo'q -> VSYS = VBAT (PMOS) */}
    <SS14 name="D1" {...at("D1")} />
    <trace from=".D1 > .anode" to="net.VBUS" />
    <trace from=".D1 > .cathode" to="net.VSYS" />
    <AO3401A name="Q1" {...at("Q1")} />
    <trace from=".Q1 > .G" to="net.VBUS" />
    <trace from=".Q1 > .S" to="net.VSYS" />
    <trace from=".Q1 > .D" to="net.VBAT" />
    <resistor name="R22" resistance="100k" footprint="0402" {...at("R22")} />
    <trace from=".R22 > .pin1" to="net.VBUS" />
    <trace from=".R22 > .pin2" to="net.GND" />

    {/* 3.3 V LDO: AP2112K-3.3 (600 mA) */}
    <AP2112K_3_3TRG1 name="U2" {...at("U2")} />
    <capacitor name="C30" capacitance="10uF" footprint="0603" {...at("C30")} />
    <capacitor name="C31" capacitance="22uF" footprint="0805" {...at("C31")} />
    <trace from=".U2 > .VIN" to="net.VSYS" />
    <trace from=".U2 > .EN" to="net.VSYS" />
    <trace from=".U2 > .GND" to="net.GND" />
    <trace from=".U2 > .VOUT" to="net.V3V3" />
    <trace from=".C30 > .pin1" to="net.VSYS" />
    <trace from=".C30 > .pin2" to="net.GND" />
    <trace from=".C31 > .pin1" to="net.V3V3" />
    <trace from=".C31 > .pin2" to="net.GND" />

    {/* Batareya kuchlanishi: 100k/100k bo'luvchi -> IO1 (ADC1_CH0) */}
    <resistor name="R30" resistance="100k" footprint="0402" {...at("R30")} />
    <resistor name="R31" resistance="100k" footprint="0402" {...at("R31")} />
    <capacitor name="C32" capacitance="0.1uF" footprint="0402" {...at("C32")} />
    <trace from=".R30 > .pin1" to="net.VBAT" />
    <trace from=".R30 > .pin2" to="net.VBAT_SENSE" />
    <trace from=".R31 > .pin1" to="net.VBAT_SENSE" />
    <trace from=".R31 > .pin2" to="net.GND" />
    <trace from=".C32 > .pin1" to="net.VBAT_SENSE" />
    <trace from=".C32 > .pin2" to="net.GND" />
    <trace from=".U1 > .IO1" to="net.VBAT_SENSE" />

    {/* ===================== OLED (FPC, I2C, 0x3C) ===================== */}
    {/* DIQQAT: FPC pin tartibi UG-2864HSWEG01 sinfidagi 30 pinli SSD1306 panel uchun taxmin;
        zakazdan oldin O'ZINGIZ tanlagan panel datasheet'i bilan solishtiring (hardware/README.md). */}
    <FPC_05F_30PH20 name="J3" {...at("J3")} />
    <trace from=".J3 > .pin2" to="net.OLED_C2P" />
    <trace from=".J3 > .pin3" to="net.OLED_C2N" />
    <trace from=".J3 > .pin4" to="net.OLED_C1P" />
    <trace from=".J3 > .pin5" to="net.OLED_C1N" />
    <trace from=".J3 > .pin6" to="net.V3V3" />
    <trace from=".J3 > .pin8" to="net.GND" />
    <trace from=".J3 > .pin9" to="net.V3V3" />
    <trace from=".J3 > .pin10" to="net.GND" />
    <trace from=".J3 > .pin11" to="net.V3V3" />
    <trace from=".J3 > .pin12" to="net.GND" />
    <trace from=".J3 > .pin13" to="net.GND" />
    <trace from=".J3 > .pin14" to="net.OLED_RES" />
    <trace from=".J3 > .pin15" to="net.GND" />
    <trace from=".J3 > .pin16" to="net.GND" />
    <trace from=".J3 > .pin17" to="net.GND" />
    <trace from=".J3 > .pin18" to="net.I2C_SCL" />
    <trace from=".J3 > .pin19" to="net.I2C_SDA" />
    <trace from=".J3 > .pin20" to="net.I2C_SDA" />
    <trace from=".J3 > .pin21" to="net.GND" />
    <trace from=".J3 > .pin22" to="net.GND" />
    <trace from=".J3 > .pin23" to="net.GND" />
    <trace from=".J3 > .pin24" to="net.GND" />
    <trace from=".J3 > .pin25" to="net.GND" />
    <trace from=".J3 > .pin26" to="net.OLED_IREF" />
    <trace from=".J3 > .pin27" to="net.OLED_VCOMH" />
    <trace from=".J3 > .pin28" to="net.OLED_VCC" />
    <trace from=".J3 > .pin29" to="net.GND" />

    <capacitor name="C40" capacitance="1uF" footprint="0402" {...at("C40")} />
    <capacitor name="C41" capacitance="1uF" footprint="0402" {...at("C41")} />
    <capacitor name="C42" capacitance="1uF" footprint="0402" {...at("C42")} />
    <capacitor name="C43" capacitance="1uF" footprint="0402" {...at("C43")} />
    <capacitor name="C44" capacitance="4.7uF" footprint="0603" {...at("C44")} />
    <capacitor name="C45" capacitance="4.7uF" footprint="0603" {...at("C45")} />
    <resistor name="R40" resistance="390k" footprint="0402" {...at("R40")} />
    <trace from=".C40 > .pin1" to="net.OLED_C1P" />
    <trace from=".C40 > .pin2" to="net.OLED_C1N" />
    <trace from=".C41 > .pin1" to="net.OLED_C2P" />
    <trace from=".C41 > .pin2" to="net.OLED_C2N" />
    <trace from=".C42 > .pin1" to="net.V3V3" />
    <trace from=".C42 > .pin2" to="net.GND" />
    <trace from=".C43 > .pin1" to="net.V3V3" />
    <trace from=".C43 > .pin2" to="net.GND" />
    <trace from=".C44 > .pin1" to="net.OLED_VCOMH" />
    <trace from=".C44 > .pin2" to="net.GND" />
    <trace from=".C45 > .pin1" to="net.OLED_VCC" />
    <trace from=".C45 > .pin2" to="net.GND" />
    <trace from=".R40 > .pin1" to="net.OLED_IREF" />
    <trace from=".R40 > .pin2" to="net.GND" />

    {/* I2C pull-up'lar + OLED RES# pull-up */}
    <resistor name="R41" resistance="4.7k" footprint="0402" {...at("R41")} />
    <resistor name="R42" resistance="4.7k" footprint="0402" {...at("R42")} />
    <resistor name="R43" resistance="10k" footprint="0402" {...at("R43")} />
    <trace from=".R41 > .pin1" to="net.V3V3" />
    <trace from=".R41 > .pin2" to="net.I2C_SDA" />
    <trace from=".R42 > .pin1" to="net.V3V3" />
    <trace from=".R42 > .pin2" to="net.I2C_SCL" />
    <trace from=".R43 > .pin1" to="net.V3V3" />
    <trace from=".R43 > .pin2" to="net.OLED_RES" />
    <trace from=".U1 > .IO8" to="net.I2C_SDA" />
    <trace from=".U1 > .IO9" to="net.I2C_SCL" />
    <trace from=".U1 > .IO10" to="net.OLED_RES" />
    {/* GND tekisliklari: inner1 (to'liq) va bottom. Antenna ostida (U1 yuqori qismi) mis bo'lmasligi KiCad'da qo'lda tekshiriladi. */}
    <copperpour connectsTo="net.GND" layer="inner1" />
    <copperpour connectsTo="net.GND" layer="bottom" />
  </board>
)
