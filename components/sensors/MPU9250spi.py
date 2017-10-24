import spidev

class MPU9250spi:
    power_mgmt_1 = 0x6b
    power_mgmt_2 = 0x6c
    usr_ctrl = 0x6a
    fifo_en = 0x23
    fifo_read = 0x74
    fifo_count = 0x72

    def __init__(self, spiBus=[0,0], maxSpeedHz=2500000, mode=0b11):
        self.spiBus = spiBus
        self.spiMaxSpeedHz = maxSpeedHz
        self.spi = spidev.SpiDev()
        self.spimode = mode


    def open(self):
        self.spi.open(self.spiBus[0], self.spiBus[0])
        self.spi.mode = self.spimode
        self.spi.max_speed_hz = self.spiMaxSpeedHz

    def close(self):
        self.spi.close()

    def configure(self):
        self.write_bytes(self.power_mgmt_1, [0b10]) #prevent sleep and cycle modes
        self.write_bytes(self.usr_ctrl, [0b1000000]) #enable fifo buffer
        self.write_bytes(self.fifo_en, [0b1000]) #enable accel to write in fifo buffer
        self.write_bytes(self.power_mgmt_2, [0b111]) #enable accel to write in fifo buffer
        # self.write_bytes(self.power_mgmt_2, [0b0]) #enable accel to write in fifo buffer
        # self.write_bytes(self.power_mgmt_2, [0b111]) #disable gyro axies

    def write_bytes(self, addr, values):
        values.insert(0, addr)
        bytesArr = self.spi.xfer2(values)
        bytesArr.pop(0)
        return bytesArr

    def read_bytes(self, addr, amount=1):
        addr += 0b10000000
        dataRange = [0] * (amount + 1)
        dataRange[0] = addr
        bytesArr = self.spi.xfer2(dataRange)
        bytesArr.pop(0)
        return bytesArr

    def read_words(self, addr, amount=1):
        words = []
        bytesArr = self.read_bytes(addr, amount*2)
        for byteNumber in range(0, len(bytesArr) / 2):
            word = (bytesArr[byteNumber] << 8) + bytesArr[byteNumber + 1]
            words.append(word)

        return words

    def read_words_2c(self, addr, amount=1):
        words2c = []
        words = self.read_words(addr, amount=amount)
        for word in words:
            if (word >= 0x8000):
                word2c = -((65535 - word) + 1)
                words2c.append(word2c)
            else:
                word2c = word
                words2c.append(word2c)
        return words2c

    def fifo_reset(self):
        self.write_bytes(self.usr_ctrl, [4])
