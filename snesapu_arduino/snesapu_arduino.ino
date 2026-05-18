// Pin config
#define D0 (2)
#define D7 (9)

#define PA0 (10)
#define PA1 (11)
#define WR (12)
#define RD (13)
#define RESET (14)

volatile String command = "";
volatile boolean commandAvailable = false;

// Set data bus I/O mode
void dataBusMode(uint8_t mode)
{
  int i;

  for (i = D0; i <= D7; i++) {
    pinMode(i, mode);
  }
}

// Init SHVC-SOUND
void initAPU(void)
{
  // Serial.println("initAPU start");

  pinMode(RESET, OUTPUT);
  digitalWrite(RESET, LOW);

  // Clear PORT bits first so data bus drives $00 (not stale value from last run)
  PORTD &= ~0xFC;
  PORTB &= ~0x03;
  dataBusMode(OUTPUT);

  pinMode(PA0, OUTPUT);
  digitalWrite(PA0, LOW);
  pinMode(PA1, OUTPUT);
  digitalWrite(PA1, LOW);

  pinMode(WR, OUTPUT);
  digitalWrite(WR, HIGH);

  pinMode(RD, OUTPUT);
  digitalWrite(RD, HIGH);

  delay(10);

  digitalWrite(RESET, HIGH);

  // Release data bus so SHVC-SOUND can drive DOUT freely after reset
  DDRD &= ~0xFC;
  DDRB &= ~0x03;
}

void setup(void)
{
  Serial.begin(115200);

  // ソフトウェアシリアルも開始
  // mySerial.begin(9600); // ソフトウェアシリアルは速度が違ってもOK

  initAPU();
}

void loop(void)
{
  if (!commandAvailable) {
    return;
  }

  // ソフトウェアシリアルでのデバッグ
  // mySerial.println("Processing command...");

  switch (command[0]) {
    case 'I': // Init SHVC-SOUND
      initAPU();
      break;
    case 'R': // Read from SHVC-SOUND
      {
        if (command.length() != 2) {
          break;
        }

        uint8_t reg = command[1] - '0';

        // Switch to INPUT via direct DDR manipulation instead of dataBusMode(INPUT).
        // Arduino's pinMode(INPUT) clears PORT bits to 0; a later dataBusMode(OUTPUT)
        // would then drive $00 on all data lines, capacitively coupling into /WR and
        // causing a spurious DIN latch ($00 = execute command on SPC700 IPL ROM).
        // Direct DDR access leaves PORT unchanged so OUTPUT restore drives the
        // previous data value — not $00.
        // D0-D5 = pins 2-7 = PD2-PD7 (mask 0xFC); D6-D7 = pins 8-9 = PB0-PB1 (mask 0x03)
        DDRD &= ~0xFC;  // PD2-PD7 → input, PORT bits preserved
        DDRB &= ~0x03;  // PB0-PB1 → input, PORT bits preserved

        // Set address ($2140 - $2143)
        digitalWrite(PA0, (reg & 1) ? HIGH : LOW);
        digitalWrite(PA1, (reg & 2) ? HIGH : LOW);

        // Set RD
        digitalWrite(RD, LOW);

        // Wait for data bus to settle (SHVC-SOUND tri-states until /RD, needs >125ns)
        delayMicroseconds(2);

        // Read data bus
        int i;
        uint8_t result = 0;

        for (i = D7; i >= D0; i--) {
          result <<= 1;
          result |= digitalRead(i);
        }

        // Clear RD before responding
        digitalWrite(RD, HIGH);

        // Restore OUTPUT; PORT still holds the previous driven value, so no $00 glitch.
        DDRD |= 0xFC;   // PD2-PD7 → output
        DDRB |= 0x03;   // PB0-PB1 → output

        // Print read data
        char output[4];
        sprintf(output, "R%02X", result);
        Serial.println(output);

        break;
      }
    case 'W': // Write to SHVC-SOUND
      {
        if (command.length() != 4) {
          break;
        }

        uint8_t reg = command[1] - '0';

        dataBusMode(OUTPUT);

        // Set address ($2140 - $2143)
        digitalWrite(PA0, (reg & 1) ? HIGH : LOW);
        digitalWrite(PA1, (reg & 2) ? HIGH : LOW);

        // Address setup time
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");

        uint8_t data = (uint8_t)strtol(command.substring(2).c_str(), NULL, 16);

        // Write data bus
        int i;
        uint8_t tmp = data;

        for (i = D0; i <= D7; i++) {
          digitalWrite(i, (tmp & 1) ? HIGH : LOW);
          tmp >>= 1;
        }

        // WR pulse: 100μs (1.25μs was too short; 1ms caused serial buffer backup)
        digitalWrite(WR, LOW);
        delayMicroseconds(100);
        digitalWrite(WR, HIGH);

        break;
      }
    case 'T': // Self-test: write $CD ($CC+1) to DIN0 internally, wait 1s, read DOUT0
      {
        // DIN0 = port 0: PA0=LOW, PA1=LOW
        dataBusMode(OUTPUT);
        digitalWrite(PA0, LOW);
        digitalWrite(PA1, LOW);

        // Address setup time
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");

        // Write $CE ($CC|$02): D7/D6/D3/D2 are HIGH like $CC, only D1 is added.
        // If WR works and the bus can drive D1 HIGH, SPC700 echoes $CE (≠$CC).
        // If $CE→$CC: WR is broken (or D1 stuck LOW).
        {
          uint8_t tmp = 0xCE;
          int i;
          for (i = D0; i <= D7; i++) {
            digitalWrite(i, (tmp & 1) ? HIGH : LOW);
            tmp >>= 1;
          }
        }

        // WR pulse: 1ms for diagnosis
        digitalWrite(WR, LOW);
        delay(1);
        digitalWrite(WR, HIGH);

        // Wait 1s for SPC700 to process and echo
        delay(1000);

        // Read DOUT0 (PA0=PA1=LOW already set above)
        DDRD &= ~0xFC;
        DDRB &= ~0x03;
        digitalWrite(RD, LOW);
        __asm__ __volatile__ ("nop");
        __asm__ __volatile__ ("nop");
        {
          uint8_t result = 0;
          int i;
          for (i = D7; i >= D0; i--) {
            result <<= 1;
            result |= digitalRead(i);
          }
          digitalWrite(RD, HIGH);
          DDRD |= 0xFC;
          DDRB |= 0x03;

          char output[4];
          sprintf(output, "T%02X", result);
          Serial.println(output);
        }
        break;
      }
  }

  command = "";
  commandAvailable = false;
}

// Serial I/O processing
void serialEvent(void)
{
  while (Serial.available() && !commandAvailable) {
    char c = (char)Serial.read();

    if (c == '\n') {
      commandAvailable = true;
    } else {
      command += c;
    }
  }
}

