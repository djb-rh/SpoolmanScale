// NFC on the M5 RFID2 unit: a WS1850S, which behaves as an NXP MFRC522, on
// I2C. The same interface as nfc.cpp (PN532), so nothing above this file knows
// which reader is fitted.
//
// The MFRC522 is a bare ISO 14443A front end: unlike the PN532 it does not
// select cards or run commands by itself, so this file does REQA/WUPA,
// anticollision and select, and frames every card command with its CRC. The
// chip does the MIFARE Classic crypto once MFAuthent has succeeded.
//
// Register access over I2C: one write of the register address, then the data.
// The address is not incremented, so a burst read or write of FIFODataReg
// moves several FIFO bytes, which is how M5's own driver talks to this unit.
#if defined(BOARD_TAB5)

#include "nfc.h"

#include <string.h>

#include "app_config.h"

namespace {

// Registers
constexpr uint8_t CommandReg    = 0x01;
constexpr uint8_t ComIrqReg     = 0x04;
constexpr uint8_t DivIrqReg     = 0x05;
constexpr uint8_t ErrorReg      = 0x06;
constexpr uint8_t Status2Reg    = 0x08;
constexpr uint8_t FIFODataReg   = 0x09;
constexpr uint8_t FIFOLevelReg  = 0x0A;
constexpr uint8_t ControlReg    = 0x0C;
constexpr uint8_t BitFramingReg = 0x0D;
constexpr uint8_t CollReg       = 0x0E;
constexpr uint8_t ModeReg       = 0x11;
constexpr uint8_t TxModeReg     = 0x12;
constexpr uint8_t RxModeReg     = 0x13;
constexpr uint8_t TxControlReg  = 0x14;
constexpr uint8_t TxASKReg      = 0x15;
constexpr uint8_t CRCResultRegH = 0x21;
constexpr uint8_t CRCResultRegL = 0x22;
constexpr uint8_t ModWidthReg   = 0x24;
constexpr uint8_t RFCfgReg      = 0x26;
constexpr uint8_t TModeReg      = 0x2A;
constexpr uint8_t TPrescalerReg = 0x2B;
constexpr uint8_t TReloadRegH   = 0x2C;
constexpr uint8_t TReloadRegL   = 0x2D;
constexpr uint8_t VersionReg    = 0x37;

// Chip commands
constexpr uint8_t CMD_Idle       = 0x00;
constexpr uint8_t CMD_CalcCRC    = 0x03;
constexpr uint8_t CMD_Transceive = 0x0C;
constexpr uint8_t CMD_MFAuthent  = 0x0E;
constexpr uint8_t CMD_SoftReset  = 0x0F;

// Card commands
constexpr uint8_t PICC_REQA      = 0x26;
constexpr uint8_t PICC_WUPA      = 0x52;
constexpr uint8_t PICC_SEL_CL1   = 0x93;
constexpr uint8_t PICC_SEL_CL2   = 0x95;
constexpr uint8_t PICC_SEL_CL3   = 0x97;
constexpr uint8_t PICC_CT        = 0x88;   // cascade tag
constexpr uint8_t PICC_READ      = 0x30;   // MIFARE read 16 bytes, NTAG read 4 pages
constexpr uint8_t PICC_NTAG_WRITE = 0xA2;
constexpr uint8_t PICC_AUTH_A    = 0x60;
constexpr uint8_t PICC_AUTH_B    = 0x61;
constexpr uint8_t PICC_ACK       = 0x0A;   // 4-bit ACK

enum Status : uint8_t { ST_OK, ST_ERR, ST_COLLISION, ST_TIMEOUT, ST_NO_ROOM, ST_CRC_WRONG, ST_NAK };

constexpr uint8_t MIFARE_SECTOR_READ_ATTEMPTS = 3;

TwoWire* wire = nullptr;
uint8_t  chip_version = 0;

void writeReg(uint8_t reg, uint8_t value) {
  wire->beginTransmission(I2C_ADDR_PN532);
  wire->write(reg);
  wire->write(value);
  wire->endTransmission();
}

void writeReg(uint8_t reg, const uint8_t* values, uint8_t count) {
  if (!count) return;
  wire->beginTransmission(I2C_ADDR_PN532);
  wire->write(reg);
  wire->write(values, count);
  wire->endTransmission();
}

uint8_t readReg(uint8_t reg) {
  wire->beginTransmission(I2C_ADDR_PN532);
  wire->write(reg);
  if (wire->endTransmission() != 0) return 0;
  if (wire->requestFrom((uint8_t)I2C_ADDR_PN532, (uint8_t)1) != 1) return 0;
  return wire->read();
}

// rx_align: only bits rx_align..7 of values[0] are taken from the FIFO, the
// rest is kept (anticollision continues a byte the card only partly sent).
bool readReg(uint8_t reg, uint8_t* values, uint8_t count, uint8_t rx_align = 0) {
  if (!count) return true;
  wire->beginTransmission(I2C_ADDR_PN532);
  wire->write(reg);
  if (wire->endTransmission() != 0) return false;
  if (wire->requestFrom((uint8_t)I2C_ADDR_PN532, count) != count) return false;
  for (uint8_t i = 0; i < count; i++) {
    const uint8_t v = wire->read();
    if (i == 0 && rx_align) {
      const uint8_t mask = (uint8_t)(0xFF << rx_align);
      values[0] = (values[0] & ~mask) | (v & mask);
    } else {
      values[i] = v;
    }
  }
  return true;
}

void setBits(uint8_t reg, uint8_t mask)   { writeReg(reg, readReg(reg) | mask); }
void clearBits(uint8_t reg, uint8_t mask) { writeReg(reg, readReg(reg) & (uint8_t)~mask); }

Status calcCRC(const uint8_t* data, uint8_t len, uint8_t out[2]) {
  writeReg(CommandReg, CMD_Idle);
  writeReg(DivIrqReg, 0x04);        // clear CRCIRq
  writeReg(FIFOLevelReg, 0x80);     // flush
  writeReg(FIFODataReg, data, len);
  writeReg(CommandReg, CMD_CalcCRC);
  const uint32_t start = millis();
  while (millis() - start < 30) {
    if (readReg(DivIrqReg) & 0x04) {
      writeReg(CommandReg, CMD_Idle);
      out[0] = readReg(CRCResultRegL);
      out[1] = readReg(CRCResultRegH);
      return ST_OK;
    }
  }
  return ST_TIMEOUT;
}

// Runs one chip command that talks to the card. valid_bits: in, the bits of
// the last byte sent (0 = all 8); out, the bits of the last byte received.
Status communicate(uint8_t command, uint8_t wait_irq,
                   const uint8_t* send, uint8_t send_len,
                   uint8_t* back = nullptr, uint8_t* back_len = nullptr,
                   uint8_t* valid_bits = nullptr, uint8_t rx_align = 0,
                   bool check_crc = false) {
  const uint8_t tx_last_bits = valid_bits ? *valid_bits : 0;
  const uint8_t bit_framing = (uint8_t)((rx_align << 4) | tx_last_bits);

  writeReg(CommandReg, CMD_Idle);
  writeReg(ComIrqReg, 0x7F);        // clear all interrupt request bits
  writeReg(FIFOLevelReg, 0x80);     // flush the FIFO
  writeReg(FIFODataReg, send, send_len);
  writeReg(BitFramingReg, bit_framing);
  writeReg(CommandReg, command);
  if (command == CMD_Transceive) setBits(BitFramingReg, 0x80);   // StartSend

  // The chip's own timer (set up in init, 25 ms) ends a command the card never
  // answers; this deadline only guards against a chip that stops responding.
  const uint32_t start = millis();
  bool done = false;
  while (millis() - start < 40) {
    const uint8_t irq = readReg(ComIrqReg);
    if (irq & wait_irq) { done = true; break; }
    if (irq & 0x01) return ST_TIMEOUT;   // TimerIRq: nothing came back
  }
  if (!done) return ST_TIMEOUT;

  const uint8_t error = readReg(ErrorReg);
  if (error & 0x13) return ST_ERR;       // BufferOvfl, ParityErr, ProtocolErr

  uint8_t rx_valid = 0;
  if (back && back_len) {
    const uint8_t n = readReg(FIFOLevelReg);
    if (n > *back_len) return ST_NO_ROOM;
    *back_len = n;
    if (!readReg(FIFODataReg, back, n, rx_align)) return ST_ERR;
    rx_valid = readReg(ControlReg) & 0x07;
    if (valid_bits) *valid_bits = rx_valid;
  }

  if (error & 0x08) return ST_COLLISION;

  if (back && back_len && check_crc) {
    // A 4-bit answer is an ACK or a NAK, never data with a CRC.
    if (*back_len == 1 && rx_valid == 4) return ST_NAK;
    if (*back_len < 2 || rx_valid != 0) return ST_CRC_WRONG;
    uint8_t crc[2];
    if (calcCRC(back, *back_len - 2, crc) != ST_OK) return ST_TIMEOUT;
    if (back[*back_len - 2] != crc[0] || back[*back_len - 1] != crc[1]) return ST_CRC_WRONG;
  }
  return ST_OK;
}

Status transceive(const uint8_t* send, uint8_t send_len, uint8_t* back, uint8_t* back_len,
                  uint8_t* valid_bits = nullptr, uint8_t rx_align = 0, bool check_crc = false) {
  return communicate(CMD_Transceive, 0x30, send, send_len, back, back_len,
                     valid_bits, rx_align, check_crc);
}

// REQA or WUPA. A card answers with its two ATQA bytes.
Status requestA(uint8_t cmd) {
  clearBits(CollReg, 0x80);         // bits after a collision are cleared
  uint8_t valid_bits = 7;           // short frame
  uint8_t atqa[2];
  uint8_t len = sizeof(atqa);
  const Status s = transceive(&cmd, 1, atqa, &len, &valid_bits);
  if (s != ST_OK) return s;
  if (len != 2 || valid_bits != 0) return ST_ERR;
  return ST_OK;
}

// Anticollision and select over every cascade level. Collisions are resolved
// by taking the branch with a 1, so with two tags in the field one of them is
// selected rather than none. uid gets 4, 7 or 10 bytes.
Status selectCard(uint8_t* uid, uint8_t* uid_len, uint8_t* sak_out) {
  uint8_t uid_index = 0;
  clearBits(CollReg, 0x80);

  for (uint8_t level = 1; level <= 3; level++) {
    const uint8_t sel = level == 1 ? PICC_SEL_CL1 : level == 2 ? PICC_SEL_CL2 : PICC_SEL_CL3;
    // buffer: SEL, NVB, 4 UID bytes (or CT + 3), BCC, CRC x2
    uint8_t buf[9] = {sel, 0, 0, 0, 0, 0, 0, 0, 0};
    uint8_t known_bits = 0;           // UID bits of this level already known
    bool selected = false;

    for (uint8_t round = 0; round < 32 && !selected; round++) {
      if (known_bits >= 32) {
        // Every bit known: SELECT with the full UID, BCC and CRC.
        buf[1] = 0x70;
        buf[6] = buf[2] ^ buf[3] ^ buf[4] ^ buf[5];
        if (calcCRC(buf, 7, &buf[7]) != ST_OK) return ST_TIMEOUT;
        uint8_t sak[3];
        uint8_t sak_len = sizeof(sak);
        uint8_t vb = 0;
        const Status s = transceive(buf, 9, sak, &sak_len, &vb);
        if (s != ST_OK) return s;
        if (sak_len != 3 || vb != 0) return ST_ERR;
        uint8_t crc[2];
        if (calcCRC(sak, 1, crc) != ST_OK) return ST_TIMEOUT;
        if (crc[0] != sak[1] || crc[1] != sak[2]) return ST_CRC_WRONG;

        // CL1 of a 7-byte UID starts with the cascade tag, which is not part
        // of the UID.
        const bool cascade = (sak[0] & 0x04) != 0;
        const uint8_t first = cascade ? 1 : 0;
        if (cascade && buf[2] != PICC_CT) return ST_ERR;
        for (uint8_t i = first; i < 4; i++) {
          if (uid_index >= NFC_UID_MAX) return ST_NO_ROOM;
          uid[uid_index++] = buf[2 + i];
        }
        if (!cascade) {
          *uid_len = uid_index;
          if (sak_out) *sak_out = sak[0];
          return ST_OK;
        }
        selected = true;             // on to the next cascade level
        break;
      }

      // ANTICOLLISION with the bits known so far.
      const uint8_t whole = known_bits / 8;
      const uint8_t extra = known_bits % 8;
      buf[1] = (uint8_t)(((2 + whole) << 4) | extra);
      const uint8_t send_len = 2 + whole + (extra ? 1 : 0);
      uint8_t vb = extra;
      uint8_t back_len = 9 - (2 + whole);
      // The answer lands in buf right after what was sent; rx_align keeps the
      // known bits of a split byte.
      const Status s = transceive(buf, send_len, &buf[2 + whole], &back_len, &vb, extra);
      if (s == ST_COLLISION) {
        const uint8_t coll = readReg(CollReg);
        if (coll & 0x20) return ST_COLLISION;          // position not valid
        uint8_t pos = coll & 0x1F;                  // 1..32, 0 means 32
        if (pos == 0) pos = 32;
        if (pos <= known_bits) return ST_COLLISION;    // no progress
        known_bits = pos;                           // bits up to the collision...
        const uint8_t bit_index = (pos - 1) % 8;
        buf[2 + (pos - 1) / 8] |= (uint8_t)(1 << bit_index);   // ...with a 1 there
      } else if (s == ST_OK) {
        known_bits = 32;                            // all 4 UID bytes + BCC in
      } else {
        return s;
      }
    }
    if (!selected) return ST_ERR;
  }
  return ST_ERR;   // more than three levels does not exist
}

void stopCrypto1() { clearBits(Status2Reg, 0x08); }

bool chipInit() {
  writeReg(CommandReg, CMD_SoftReset);
  delay(50);
  for (int i = 0; i < 20 && (readReg(CommandReg) & 0x10); i++) delay(5);   // PowerDown bit

  writeReg(TxModeReg, 0x00);
  writeReg(RxModeReg, 0x00);
  writeReg(ModWidthReg, 0x26);
  // Timer: 25 ms after the last bit sent ends a command nobody answers.
  writeReg(TModeReg, 0x80);
  writeReg(TPrescalerReg, 0xA9);
  writeReg(TReloadRegH, 0x03);
  writeReg(TReloadRegL, 0xE8);
  writeReg(TxASKReg, 0x40);         // 100 % ASK
  writeReg(ModeReg, 0x3D);          // CRC preset 0x6363 (ISO 14443-3 CRC_A)
  // Receiver gain at its maximum, 48 dB: tags on a spool sit further from the
  // antenna than a card held against it.
  writeReg(RFCfgReg, 0x70);
  // Antenna on.
  const uint8_t tx = readReg(TxControlReg);
  if ((tx & 0x03) != 0x03) writeReg(TxControlReg, tx | 0x03);

  chip_version = readReg(VersionReg);
  return chip_version != 0x00 && chip_version != 0xFF;
}

// Card command with CRC appended and the answer's CRC checked.
Status cardCommand(const uint8_t* cmd, uint8_t cmd_len, uint8_t* back, uint8_t* back_len) {
  uint8_t buf[20];
  if (cmd_len > sizeof(buf) - 2) return ST_NO_ROOM;
  memcpy(buf, cmd, cmd_len);
  if (calcCRC(buf, cmd_len, &buf[cmd_len]) != ST_OK) return ST_TIMEOUT;
  return transceive(buf, cmd_len + 2, back, back_len, nullptr, 0, true);
}

// NTAG write: the card answers with a 4-bit ACK.
Status cardWriteAck(const uint8_t* cmd, uint8_t cmd_len) {
  uint8_t buf[20];
  if (cmd_len > sizeof(buf) - 2) return ST_NO_ROOM;
  memcpy(buf, cmd, cmd_len);
  if (calcCRC(buf, cmd_len, &buf[cmd_len]) != ST_OK) return ST_TIMEOUT;
  uint8_t ack = 0;
  uint8_t ack_len = 1;
  uint8_t vb = 0;
  const Status s = transceive(buf, cmd_len + 2, &ack, &ack_len, &vb);
  if (s != ST_OK) return s;
  if (ack_len != 1 || vb != 4) return ST_ERR;
  return (ack & 0x0F) == PICC_ACK ? ST_OK : ST_NAK;
}

}  // namespace

bool nfcHardwareBegin(TwoWire* w, int8_t /*reset_pin*/, int8_t /*irq_pin*/,
                      uint32_t* firmware_version) {
  wire = w;
  const bool ok = chipInit();
  // Reported in the PN532's layout (IC, version, revision), so the boot line
  // "FW x.y" shows the chip version: 0x15 for the WS1850S, 0x91/0x92 for an
  // MFRC522.
  if (firmware_version) *firmware_version = ok ? ((uint32_t)chip_version << 16) : 0;
  return ok;
}

bool nfcHardwarePing() {
  if (!wire) return false;
  const uint8_t v = readReg(VersionReg);
  return v != 0x00 && v != 0xFF && v == chip_version;
}

bool nfcHardwareReinit(uint32_t* firmware_version) {
  if (!wire) return false;
  const bool ok = chipInit();
  if (firmware_version) *firmware_version = ok ? ((uint32_t)chip_version << 16) : 0;
  return ok;
}

bool nfcReadPassiveTarget(uint8_t* uid, uint8_t* uid_len, uint16_t timeout_ms) {
  if (!wire) return false;
  const uint32_t start = millis();
  do {
    stopCrypto1();
    // WUPA, not REQA: it also wakes a card left halted by a failed
    // authentication. A card still selected from the last read ignores the
    // first request and drops back to IDLE, so a second one is sent.
    if (requestA(PICC_WUPA) == ST_OK || requestA(PICC_WUPA) == ST_OK) {
      uint8_t sak = 0;
      if (selectCard(uid, uid_len, &sak) == ST_OK) return true;
    }
    if (timeout_ms == 0) break;
    delay(5);
  } while (millis() - start < timeout_ms);
  return false;
}

static bool reselectMifareUid(const uint8_t expected_uid[4], uint16_t timeout_ms) {
  uint8_t uid[NFC_UID_MAX] = {0};
  uint8_t uid_len = 0;
  return nfcReadPassiveTarget(uid, &uid_len, timeout_ms) &&
         uid_len == 4 &&
         memcmp(uid, expected_uid, 4) == 0;
}

static bool authenticate(uint8_t block, const uint8_t key[6], const uint8_t uid[4], uint8_t key_type) {
  uint8_t buf[12];
  buf[0] = key_type == NFC_KEY_A ? PICC_AUTH_A : PICC_AUTH_B;
  buf[1] = block;
  memcpy(&buf[2], key, 6);
  memcpy(&buf[8], uid, 4);
  const Status s = communicate(CMD_MFAuthent, 0x10, buf, sizeof(buf));
  return s == ST_OK && (readReg(Status2Reg) & 0x08);   // MFCrypto1On
}

static bool readBlock16(uint8_t block, uint8_t data[16]) {
  const uint8_t cmd[2] = {PICC_READ, block};
  uint8_t back[18];
  uint8_t back_len = sizeof(back);
  if (cardCommand(cmd, 2, back, &back_len) != ST_OK || back_len != 18) return false;
  memcpy(data, back, 16);
  return true;
}

bool nfcReadMifareSector(int sector, uint8_t key[6], uint8_t uid[4], uint8_t blocks[4][16],
                         uint8_t key_type) {
  if (!wire) return false;
  const uint8_t trailer_block = (uint8_t)(sector * 4 + 3);

  for (uint8_t attempt = 0; attempt < MIFARE_SECTOR_READ_ATTEMPTS; attempt++) {
    // The card is selected by the caller's nfcReadPassiveTarget() for the
    // first attempt; after a failure it has halted and must be woken again.
    if (attempt > 0) {
      delay(20);
      if (!reselectMifareUid(uid, 120)) continue;
    }
    if (!authenticate(trailer_block, key, uid, key_type)) continue;

    bool ok = true;
    for (int b = 0; b < 3; b++) {
      if (!readBlock16((uint8_t)(sector * 4 + b), blocks[b])) {
        memset(blocks[b], 0, 16);
        ok = false;
        break;
      }
    }
    if (ok) return true;
  }
  memset(blocks, 0, 4 * 16);
  return false;
}

bool nfcReadMifareBlock(uint8_t block, uint8_t data[16]) {
  return wire && readBlock16(block, data);
}

bool nfcReadNtagPage(uint8_t page, uint8_t* data) {
  if (!wire) return false;
  for (int retry = 0; retry < 3; retry++) {
    uint8_t block[16];
    // READ returns four pages; the caller wants the first.
    if (readBlock16(page, block)) {
      memcpy(data, block, 4);
      return true;
    }
    delay(2);
  }
  return false;
}

bool nfcWriteNtagPage(uint8_t page, uint8_t* data) {
  if (!wire) return false;
  const uint8_t cmd[6] = {PICC_NTAG_WRITE, page, data[0], data[1], data[2], data[3]};
  return cardWriteAck(cmd, sizeof(cmd)) == ST_OK;
}

#endif  // BOARD_TAB5
