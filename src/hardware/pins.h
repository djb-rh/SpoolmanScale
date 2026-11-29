#pragma once

#include <stdint.h>

namespace hw_pins {

#if defined(BOARD_TAB5)
// M5Stack Tab5 (ESP32-P4). The two units hang off Port A, the Grove socket on
// the side: an M5 RFID2 (WS1850S, an MFRC522 work-alike) and a Weight I2C
// (HX711 behind an STM32). Its 5 V is switched by the IO expander, see
// display_tab5.cpp. Display, touch and backlight belong to M5GFX, which knows
// the board, so none of their pins appear here. The SD slot is SDMMC rather
// than SPI and is not used yet: SD_CS < 0 tells initSD() to leave it alone.
constexpr int8_t I2C_EXT_SDA = 53;   // Port A, yellow
constexpr int8_t I2C_EXT_SCL = 54;   // Port A, white
// The built scale has no cable in the side: the units are wired to the 30-pin
// M5-Bus socket on the back instead, on two GPIOs nothing else uses (17/18 on
// that socket are the tablet's own bus, with the touch screen on it, and stay
// untouched). app_boot.cpp looks here first and falls back to Port A, so one
// build serves both. The bus's 5 V pin is the same switched rail as Port A's.
constexpr int8_t I2C_BUS_SDA = 48;   // M5-Bus pin 22, yellow
constexpr int8_t I2C_BUS_SCL = 4;    // M5-Bus pin 20, white
constexpr int8_t PN532_RESET_WIRE = -1;   // no PN532 on this board
constexpr int8_t PN532_RESET_SAFE = -1;
constexpr int8_t PN532_IRQ_UNUSED = -1;
constexpr int8_t SD_CS = -1;
constexpr int8_t SD_SCK = -1;
constexpr int8_t SD_MOSI = -1;
constexpr int8_t SD_MISO = -1;
#else

constexpr int8_t I2C_EXT_SDA = 10;   // PN532 + NAU7802 bus
constexpr int8_t I2C_EXT_SCL = 11;   // PN532 + NAU7802 bus

// The PN532's reset line exists in two places, and which one is used is a
// property of the device rather than of the firmware.
//
// Every SpoolmanScale built before September 2026 has the orange RST wire on
// the header opposite the labelled one, where the module brings out an output
// rather than its RSTPD_N input. Measured on the bench: with the wire there,
// holding any connector GPIO low leaves the reader answering
// GetFirmwareVersion with a healthy 0x32010607 - the reset simply never
// reached the chip, on any unit, since May 2026.
//
// Moving the wire to RSTPDN makes it work; verified on 2026-08-29, where the
// same probe returned SILENT while held and the reader came back after. But
// that is a soldering job, most of the fleet will never do it, and driving
// PN532_RESET_WIRE on a device that still has the old wiring puts the ESP32's
// output against the module's. So the pin is only handed to the library after
// a measurement on this very device says the wire was moved - see
// services/nfc_reset.h.
constexpr int8_t PN532_RESET_WIRE = 14;   // EXT_IO5, connector pin 7, brown
constexpr int8_t PN532_RESET_SAFE = 12;   // EXT_IO3, pin 5, no build ever wired it

// The PN532's IRQ line is not wired, and in I2C mode the library never reads
// it: isready() answers from the bus, and the branch that would call
// digitalRead(_irq) sits behind that check and is unreachable. Its constructor
// still calls pinMode() on whatever pin number it is handed though, and -1
// arrives there as 255, which logs "Invalid pin selected" on every single boot.
// That line reads like a fault and is not one, so the constructor gets a pin
// that exists and costs nothing: EXT_IO4 on the extension connector, unused by
// this firmware and an input after reset anyway.
constexpr int8_t PN532_IRQ_UNUSED = 13;

constexpr int8_t TOUCH_SDA = 6;      // FT6336U internal board bus
constexpr int8_t TOUCH_SCL = 5;      // FT6336U internal board bus
constexpr int8_t TOUCH_INT = 7;      // FT6336U INT for wake-up

constexpr int8_t LCD_BACKLIGHT = 45;
// Resets the ST7796 panel and, on this board, the FT6336U touch chip as well.
constexpr int8_t LCD_RESET = 4;

constexpr int8_t SD_CS = 41;
constexpr int8_t SD_SCK = 39;
constexpr int8_t SD_MOSI = 40;
constexpr int8_t SD_MISO = 38;

#endif  // BOARD_TAB5

}
